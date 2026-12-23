#include "mapcanvas.h"
#include "vectorrenderer.h"
#include <QDir>
#include <QPainter>
#include <QtMath>
#include <QSqlQuery>
#include <QSqlError>
#include <QThread>
#include <QMutexLocker>
#include <QRunnable>
#include <functional>
#include <cmath>

namespace {
struct ReadDatabase {
    QString name;
    QSqlDatabase db;
    ReadDatabase(const QString &file, const void *owner) {
        name = QStringLiteral("tiles-%1-%2").arg(quintptr(owner), 0, 16)
            .arg(quintptr(QThread::currentThreadId()), 0, 16);
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(file);
        db.open();
    }
    ~ReadDatabase() {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
};
class TileTask : public QRunnable {
public:
    explicit TileTask(std::function<void()> work) : m_work(std::move(work)) {}
    void run() override { m_work(); }
private:
    std::function<void()> m_work;
};

QImage readVectorTile(const QString &file, const void *owner, int z, int x, int y,
                      int minZoom, int maxZoom)
{
    ReadDatabase connection(file, owner);
    if (!connection.db.isOpen()) return {};
    QSqlQuery query(connection.db);
    if (!query.prepare(QStringLiteral("SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?")))
        return {};
    for (int level = qMin(z, maxZoom); level >= minZoom; --level) {
        const int depth = z - level;
        query.bindValue(0, level);
        query.bindValue(1, x >> depth);
        query.bindValue(2, (1 << level) - 1 - (y >> depth));
        if (query.exec() && query.next()) {
            const int mask = (1 << depth) - 1;
            return renderVectorTile(query.value(0).toByteArray(), depth, x & mask, y & mask, z);
        }
        query.finish();
    }
    return {};
}
}

MapCanvas::MapCanvas(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_cache(128 * 1024), m_vectorCache(192 * 1024)
{
    setAntialiasing(false);
    m_workers.setMaxThreadCount(qBound(2, QThread::idealThreadCount() - 1, 4));
}

MapCanvas::~MapCanvas()
{
    m_workers.clear();
    m_workers.waitForDone();
}

void MapCanvas::clearVectorCache()
{
    QMutexLocker lock(&m_vectorMutex);
    ++m_generation;
    m_workers.clear();
    m_pending.clear();
    m_vectorCache.clear();
}

void MapCanvas::setTiles(const QString &directory, bool tms)
{
    m_directory = QDir(directory).absolutePath();
    m_tms = tms;
    m_vector = false;
    clearVectorCache();
    m_cache.clear();
    m_configured = false;
    m_initialCenter = QPointF(0.5, 0.5);
    m_initialZoom = 1;
    if (!directory.isEmpty()) {
        const QDir base(directory);
        const QStringList levels = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        int best = 23;
        for (const QString &level : levels) {
            bool ok = false;
            const int z = level.toInt(&ok);
            if (!ok || z < 0 || z > 22 || z >= best) continue;
            const QDir zoomDir(base.filePath(level));
            const QStringList columns = zoomDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString &column : columns) {
                const int x = column.toInt(&ok);
                if (!ok || x < 0 || x >= (1 << z)) continue;
                const QStringList files = QDir(zoomDir.filePath(column)).entryList(QStringList() << "*.png", QDir::Files);
                for (const QString &file : files) {
                    const int row = file.left(file.size() - 4).toInt(&ok);
                    if (!ok || row < 0 || row >= (1 << z)) continue;
                    const int y = tms ? (1 << z) - 1 - row : row;
                    best = z;
                    m_initialCenter = QPointF((x + 0.5) / (1 << z), (y + 0.5) / (1 << z));
                    m_initialZoom = z;
                    m_configured = true;
                    break;
                }
                if (m_configured && best == z) break;
            }
        }
    }
    resetView();
    emit configurationChanged();
}

bool MapCanvas::setMbtiles(const QString &file, QString *error)
{
    ReadDatabase connection(file, this);
    if (!connection.db.isOpen()) {
        if (error) *error = connection.db.lastError().text();
        return false;
    }
    QSqlQuery query(connection.db);
    if (!query.exec(QStringLiteral("SELECT MIN(zoom_level), MAX(zoom_level) FROM tiles"))
        || !query.next() || query.value(0).isNull()) {
        if (error) *error = QStringLiteral("The file has no readable tiles table.");
        return false;
    }
    const int minZoom = query.value(0).toInt();
    const int maxZoom = query.value(1).toInt();
    if (minZoom < 0 || maxZoom > 22 || minZoom > maxZoom) {
        if (error) *error = QStringLiteral("Unsupported tile zoom range.");
        return false;
    }
    QHash<QString, QString> metadata;
    if (query.exec(QStringLiteral("SELECT name, value FROM metadata")))
        while (query.next()) metadata.insert(query.value(0).toString(), query.value(1).toString());
    const QString format = metadata.value(QStringLiteral("format")).toLower();
    if (!format.isEmpty() && format != "pbf" && format != "mvt") {
        if (error) *error = QStringLiteral("This option expects vector PBF/MVT tiles.");
        return false;
    }
    m_directory = file;
    m_vector = true;
    clearVectorCache();
    m_minVectorZoom = minZoom;
    m_maxVectorZoom = maxZoom;
    m_cache.clear();
    m_configured = true;
    m_initialCenter = QPointF(0.5, 0.5);
    m_initialZoom = qMax(0, minZoom);
    const QStringList center = metadata.value(QStringLiteral("center")).split(',');
    if (center.size() >= 2) {
        const double lon = center[0].toDouble();
        const double lat = qBound(-85.05112878, center[1].toDouble(), 85.05112878);
        m_initialCenter = QPointF((lon + 180) / 360,
            0.5 - qLn(qTan(3.14159265358979323846 / 4 + qDegreesToRadians(lat) / 2))
                / (2 * 3.14159265358979323846));
        if (center.size() >= 3) m_initialZoom = qBound(double(minZoom), center[2].toDouble(), double(maxZoom));
    }
    resetView();
    emit configurationChanged();
    return true;
}

double MapCanvas::worldSize() const { return 256.0 * qPow(2.0, m_zoom); }

QVariantMap MapCanvas::coordinateAt(double x, double y) const
{
    const QPointF world = m_center + QPointF(x - width() / 2, y - height() / 2) / worldSize();
    const double nx = world.x() - qFloor(world.x());
    const double ny = qBound(0.0, world.y(), 1.0);
    const double lat = qRadiansToDegrees(qAtan(std::sinh(3.14159265358979323846 * (1 - 2 * ny))));
    QVariantMap result;
    result.insert(QStringLiteral("latitude"), lat);
    result.insert(QStringLiteral("longitude"), nx * 360 - 180);
    return result;
}

QVariantMap MapCanvas::featureAt(double x, double y) const
{
    if (!m_vector || !m_configured) return {};
    const QPointF world = m_center + QPointF(x - width() / 2, y - height() / 2) / worldSize();
    const double nx = world.x() - qFloor(world.x());
    if (world.y() < 0 || world.y() >= 1) return {};
    ReadDatabase connection(m_directory, this);
    if (!connection.db.isOpen()) return {};
    QSqlQuery query(connection.db);
    query.prepare(QStringLiteral("SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?"));
    for (int z = qMin(qFloor(m_zoom), m_maxVectorZoom); z >= m_minVectorZoom; --z) {
        const int count = 1 << z;
        const double tx = nx * count, ty = world.y() * count;
        const int column = qFloor(tx), row = qFloor(ty);
        query.bindValue(0, z);
        query.bindValue(1, column);
        query.bindValue(2, count - 1 - row);
        if (query.exec() && query.next())
            return inspectVectorTile(query.value(0).toByteArray(), tx - column, ty - row, 8.0 * count / worldSize());
        query.finish();
    }
    return {};
}

void MapCanvas::setLocation(double latitude, double longitude, const QString &label, double zoom)
{
    if (!qIsFinite(latitude) || !qIsFinite(longitude) || latitude < -90 || latitude > 90
        || longitude < -180 || longitude > 180) return;
    latitude = qBound(-85.05112878, latitude, 85.05112878);
    const double s = qSin(qDegreesToRadians(latitude));
    m_location = QPointF((longitude + 180) / 360,
        0.5 - qLn((1 + s) / (1 - s)) / (4 * 3.14159265358979323846));
    m_locationLabel = label;
    m_hasLocation = true;
    m_initialCenter = m_location;
    m_initialZoom = qBound(0.0, zoom, 22.0);
    resetView();
}

void MapCanvas::paintLocation(QPainter *p) const
{
    if (!m_hasLocation) return;
    double dx = m_location.x() - m_center.x();
    dx -= qRound(dx);
    const QPointF pos(width() / 2 + dx * worldSize(),
                      height() / 2 + (m_location.y() - m_center.y()) * worldSize());
    if (!boundingRect().adjusted(-100, -30, 100, 30).contains(pos)) return;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(QColor("#1769aa"), 2));
    p->setBrush(QColor(38, 126, 220, 65));
    p->drawEllipse(pos, 12, 12);
    p->setPen(QPen(Qt::white, 2));
    p->setBrush(QColor("#1769aa"));
    p->drawEllipse(pos, 6, 6);
    p->setPen(QColor("#17324a"));
    const QRectF textRect = p->fontMetrics().boundingRect(m_locationLabel);
    const QRectF box = textRect.translated(pos + QPointF(15, -8)).adjusted(-5, -3, 5, 3);
    p->setBrush(QColor(255, 255, 255, 230));
    p->drawRoundedRect(box, 3, 3);
    p->drawText(pos + QPointF(15, -8), m_locationLabel);
    p->restore();
}

void MapCanvas::constrain()
{
    m_center.setX(m_center.x() - qFloor(m_center.x()));
    m_center.setY(qBound(0.0, m_center.y(), 1.0));
    update();
    emit viewChanged();
}

void MapCanvas::pan(double dx, double dy)
{
    m_center -= QPointF(dx, dy) / worldSize();
    constrain();
}

void MapCanvas::zoomAt(double x, double y, double delta)
{
    const QPointF offset(x - width() / 2, y - height() / 2);
    const QPointF anchor = m_center + offset / worldSize();
    m_zoom = qBound(0.0, m_zoom + delta, 22.0);
    m_center = anchor - offset / worldSize();
    constrain();
}

void MapCanvas::resetView()
{
    m_center = m_initialCenter;
    m_zoom = m_initialZoom;
    constrain();
}

const QImage *MapCanvas::tile(int z, int x, int y)
{
    const int count = 1 << z;
    const int row = m_tms ? count - 1 - y : y;
    const QString key = QStringLiteral("%1/%2/%3.png").arg(z).arg(x).arg(row);
    if (!m_cache.contains(key)) {
        QImage *image = new QImage(QDir(m_directory).filePath(key));
        const int cost = qMax(1, int(image->sizeInBytes() / 1024));
        m_cache.insert(key, image, cost);
    }
    return m_cache.object(key);
}

QImage MapCanvas::vectorTile(int z, int x, int y, bool request)
{
    const QString key = QStringLiteral("vector/%1/%2/%3").arg(z).arg(x).arg(y);
    QMutexLocker lock(&m_vectorMutex);
    if (QImage *cached = m_vectorCache.object(key)) return *cached;
    if (request && !m_pending.contains(key) && m_pending.size() < 160) {
        m_pending.insert(key);
        const QString file = m_directory;
        const int minZoom = m_minVectorZoom, maxZoom = m_maxVectorZoom;
        const int generation = m_generation;
        m_workers.start(new TileTask([this, key, file, minZoom, maxZoom, generation, z, x, y]() {
            const QImage image = readVectorTile(file, this, z, x, y, minZoom, maxZoom);
            QMetaObject::invokeMethod(this, "acceptVectorTile", Qt::QueuedConnection,
                Q_ARG(QString, key), Q_ARG(QImage, image), Q_ARG(int, generation));
        }));
    }
    return {};
}

void MapCanvas::acceptVectorTile(QString key, QImage image, int generation)
{
    {
        QMutexLocker lock(&m_vectorMutex);
        if (generation != m_generation) return;
        m_pending.remove(key);
        m_vectorCache.insert(key, new QImage(image), qMax(1, int(image.sizeInBytes() / 1024)));
    }
    update();
}

void MapCanvas::paint(QPainter *p)
{
    p->fillRect(boundingRect(), QColor("#dce3e7"));
    if (!m_configured) return;
    const int z = qFloor(m_zoom);
    const int count = 1 << z;
    const double tileSize = worldSize() / count;
    const double left = width() / 2 - m_center.x() * worldSize();
    const double top = height() / 2 - m_center.y() * worldSize();
    const int x0 = qFloor(-left / tileSize);
    const int x1 = qFloor((width() - left) / tileSize);
    const int y0 = qMax(0, qFloor(-top / tileSize));
    const int y1 = qMin(count - 1, qFloor((height() - top) / tileSize));
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    bool drawn = false;
    if (m_vector) {
        for (int x = x0; x <= x1; ++x) {
            const int wrappedX = ((x % count) + count) % count;
            for (int y = y0; y <= y1; ++y) {
                QImage image = vectorTile(z, wrappedX, y, true);
                QRectF source(0, 0, 256, 256);
                if (image.isNull()) {
                    // Keep a lower-resolution view visible while the requested tile is rendered.
                    for (int depth = 1; depth <= 3 && depth <= z; ++depth) {
                        const int divisor = 1 << depth;
                        QImage parent = vectorTile(z - depth, wrappedX >> depth, y >> depth, depth == 2);
                        if (parent.isNull()) continue;
                        const double side = 256.0 / divisor;
                        source = QRectF((wrappedX % divisor) * side, (y % divisor) * side, side, side);
                        image = parent;
                        break;
                    }
                }
                if (image.isNull()) continue;
                p->drawImage(QRectF(left + x * tileSize, top + y * tileSize, tileSize, tileSize), image, source);
                drawn = true;
            }
        }
        if (!drawn) {
            p->setPen(QColor("#45545e"));
            p->drawText(boundingRect(), Qt::AlignCenter, QStringLiteral("Loading offline tiles…"));
        }
        paintLocation(p);
        return;
    }
    for (int x = x0; x <= x1; ++x) {
        const int wrappedX = ((x % count) + count) % count;
        for (int y = y0; y <= y1; ++y) {
            const QRectF dest(left + x * tileSize, top + y * tileSize, tileSize, tileSize);
            // Use an available parent tile when a higher zoom tile is missing.
            for (int level = z; level >= 0; --level) {
                const int shift = z - level;
                const QImage *image = tile(level, wrappedX >> shift, y >> shift);
                if (!image || image->isNull()) continue;
                const int subdivisions = 1 << shift;
                const double sw = double(image->width()) / subdivisions;
                const double sh = double(image->height()) / subdivisions;
                const QRectF src((wrappedX % subdivisions) * sw, (y % subdivisions) * sh, sw, sh);
                p->drawImage(dest, *image, src);
                drawn = true;
                break;
            }
        }
    }
    if (!drawn) {
        p->setPen(QColor("#45545e"));
        p->drawText(boundingRect(), Qt::AlignCenter, QStringLiteral("No offline tiles at this location"));
    }
    paintLocation(p);
}
