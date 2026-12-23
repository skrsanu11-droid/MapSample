#include "vectorrenderer.h"
#include <QPainter>
#include <QHash>
#include <QVector>
#include <QLineF>
#include <QPainterPathStroker>
#include <algorithm>
#include <zlib.h>

namespace {
struct Reader {
    const uchar *p;
    const uchar *end;
    explicit Reader(const QByteArray &b)
        : p(reinterpret_cast<const uchar *>(b.constData())), end(p + b.size()) {}
    quint64 varint() {
        quint64 v = 0;
        for (int s = 0; s < 64 && p < end; s += 7) {
            const uchar b = *p++;
            v |= quint64(b & 127) << s;
            if (!(b & 128)) break;
        }
        return v;
    }
    QByteArray bytes() {
        const quint64 n = varint();
        if (n > quint64(end - p)) { p = end; return {}; }
        QByteArray b(reinterpret_cast<const char *>(p), int(n));
        p += n;
        return b;
    }
    void skip(int wire) {
        if (wire == 0) { varint(); return; }
        if (wire == 2) { bytes(); return; }
        const int n = wire == 1 ? 8 : wire == 5 ? 4 : 0;
        if (!n || end - p < n) p = end;
        else p += n;
    }
    bool more() const { return p < end; }
};

QByteArray unpack(const QByteArray &input)
{
    if (input.size() < 2 || (uchar(input[0]) != 0x1f && uchar(input[0]) != 0x78))
        return input;
    z_stream s = {};
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    s.avail_in = uInt(input.size());
    if (inflateInit2(&s, 15 + 32) != Z_OK) return {};
    QByteArray result;
    char buffer[16384];
    int code;
    do {
        s.next_out = reinterpret_cast<Bytef *>(buffer);
        s.avail_out = sizeof(buffer);
        code = inflate(&s, Z_NO_FLUSH);
        result.append(buffer, int(sizeof(buffer) - s.avail_out));
    } while (code == Z_OK && result.size() < 32 * 1024 * 1024);
    inflateEnd(&s);
    return code == Z_STREAM_END ? result : QByteArray();
}

QString valueString(const QByteArray &bytes)
{
    Reader r(bytes);
    while (r.more()) {
        const int tag = int(r.varint());
        if ((tag >> 3) == 1 && (tag & 7) == 2) return QString::fromUtf8(r.bytes());
        if ((tag & 7) == 0) return QString::number(r.varint());
        r.skip(tag & 7);
    }
    return {};
}

struct Feature {
    int type = 0;
    QByteArray tags, geometry;
};
struct Layer {
    QString name;
    int extent = 4096;
    QVector<QString> keys, values;
    QVector<Feature> features;
};
Feature feature(const QByteArray &bytes)
{
    Feature f;
    Reader r(bytes);
    while (r.more()) {
        const int tag = int(r.varint());
        if (tag == 24) f.type = int(r.varint());
        else if (tag == 18) f.tags = r.bytes();
        else if (tag == 34) f.geometry = r.bytes();
        else r.skip(tag & 7);
    }
    return f;
}
Layer layer(const QByteArray &bytes)
{
    Layer l;
    Reader r(bytes);
    while (r.more()) {
        const int tag = int(r.varint());
        if (tag == 10) l.name = QString::fromUtf8(r.bytes());
        else if (tag == 18) l.features.append(feature(r.bytes()));
        else if (tag == 26) l.keys.append(QString::fromUtf8(r.bytes()));
        else if (tag == 34) l.values.append(valueString(r.bytes()));
        else if (tag == 40) l.extent = qBound(1, int(r.varint()), 1 << 20);
        else r.skip(tag & 7);
    }
    return l;
}
QHash<QString, QString> properties(const Feature &f, const Layer &l)
{
    QHash<QString, QString> out;
    Reader r(f.tags);
    while (r.more()) {
        const quint64 k = r.varint();
        if (!r.more()) break;
        const quint64 v = r.varint();
        if (k < quint64(l.keys.size()) && v < quint64(l.values.size()))
            out.insert(l.keys[int(k)], l.values[int(v)]);
    }
    return out;
}
qint64 zigzag(quint64 n) { return qint64(n >> 1) ^ -qint64(n & 1); }
QPainterPath geometry(const Feature &f, QPointF &first)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    Reader r(f.geometry);
    qint64 x = 0, y = 0;
    bool haveFirst = false;
    while (r.more()) {
        const quint64 command = r.varint();
        const int op = int(command & 7);
        quint64 count = command >> 3;
        if (!count) break;
        if (op == 7) { path.closeSubpath(); continue; }
        if (op != 1 && op != 2) break;
        while (count-- && r.more()) {
            x += zigzag(r.varint());
            y += zigzag(r.varint());
            const QPointF pt(x, y);
            if (!haveFirst) { first = pt; haveFirst = true; }
            if (op == 1) path.moveTo(pt); else path.lineTo(pt);
        }
    }
    return path;
}
int order(const QString &name)
{
    if (name == "earth" || name == "land" || name == "landcover") return 0;
    if (name == "landuse" || name == "land_use" || name == "park") return 1;
    if (name == "water" || name == "ocean") return 2;
    if (name == "waterways" || name == "waterway") return 3;
    if (name == "buildings" || name == "building") return 4;
    if (name == "boundaries" || name == "boundary") return 5;
    if (name == "roads" || name == "transportation" || name == "road") return 6;
    return 7;
}
QString displayName(const QHash<QString, QString> &props)
{
    return props.value("name:en", props.value("name"));
}

QColor landColor(const QString &kind)
{
    if (kind == "forest" || kind == "wood") return QColor("#b8d6a5");
    if (kind == "park" || kind == "garden" || kind == "nature_reserve"
        || kind == "national_park" || kind == "recreation_ground") return QColor("#c9e5b5");
    if (kind == "grass" || kind == "meadow" || kind == "pitch" || kind == "playground")
        return QColor("#d8eac6");
    if (kind == "farmland" || kind == "orchard" || kind == "farmyard") return QColor("#e9e4c7");
    if (kind == "wetland") return QColor("#c8dfd3");
    if (kind == "industrial" || kind == "commercial") return QColor("#e6dce0");
    if (kind == "school" || kind == "college" || kind == "university") return QColor("#f1e7cf");
    if (kind == "hospital" || kind == "clinic") return QColor("#f1d8d8");
    if (kind == "residential") return QColor("#eae5dd");
    if (kind == "sand" || kind == "beach") return QColor("#f4e5ba");
    if (kind == "aerodrome" || kind == "runway" || kind == "taxiway" || kind == "railway")
        return QColor("#e0dce1");
    return QColor("#e9e3d5");
}

struct RoadStyle { QColor fill, edge; double width; int priority; bool dashed; };
RoadStyle roadStyle(const QHash<QString, QString> &props, int zoom)
{
    const QString kind = props.value("kind", props.value("class"));
    const QString detail = props.value("kind_detail", props.value("subclass", kind));
    const double factor = zoom >= 17 ? 1.35 : zoom >= 14 ? 1.0 : zoom >= 11 ? 0.75 : 0.5;
    if (kind == "rail" || detail == "rail" || detail == "tram" || detail == "subway"
        || detail == "light_rail")
        return {QColor("#f7f5ef"), QColor("#77716b"), 2.0 * factor, 2, true};
    if (detail == "motorway" || detail == "motorway_link" || kind == "highway")
        return {QColor("#f7a965"), QColor("#cd854e"), 5.0 * factor, 6, false};
    if (detail == "trunk" || detail == "trunk_link")
        return {QColor("#f8c478"), QColor("#ca9a58"), 4.5 * factor, 5, false};
    if (detail == "primary" || detail == "primary_link" || kind == "major_road")
        return {QColor("#fbd78b"), QColor("#c9aa6c"), 4.0 * factor, 4, false};
    if (detail == "secondary" || detail == "secondary_link" || detail == "tertiary"
        || detail == "tertiary_link")
        return {QColor("#fff0b5"), QColor("#c9b98c"), 3.5 * factor, 3, false};
    if (kind == "path" || detail == "path" || detail == "footway" || detail == "cycleway"
        || detail == "steps" || detail == "track" || detail == "sidewalk")
        return {QColor("#fffaf1"), QColor("#b99b83"), 1.6 * factor, 1, true};
    return {QColor("#ffffff"), QColor("#c8c0b4"), 3.0 * factor, 2, false};
}

QColor poiColor(const QString &kind)
{
    if (kind.contains("hospital") || kind == "clinic" || kind == "doctors" || kind == "pharmacy")
        return QColor("#c94c4c");
    if (kind.contains("school") || kind == "college" || kind == "university" || kind == "library")
        return QColor("#6579ad");
    if (kind.contains("station") || kind.contains("stop") || kind == "airport" || kind == "parking")
        return QColor("#397bb5");
    if (kind == "park" || kind == "garden" || kind == "playground") return QColor("#4f8655");
    if (kind == "restaurant" || kind == "cafe" || kind == "fast_food" || kind == "hotel")
        return QColor("#a36535");
    return QColor("#75638c");
}

QString poiSymbol(const QString &kind)
{
    if (kind == "hospital" || kind == "clinic" || kind == "doctors" || kind == "pharmacy") return "+";
    if (kind == "parking") return "P";
    if (kind.contains("station") || kind.contains("stop") || kind == "airport") return "T";
    if (kind.contains("school") || kind == "college" || kind == "university") return "S";
    if (kind == "restaurant" || kind == "cafe" || kind == "fast_food") return "F";
    return {};
}

struct Label {
    QPointF point;
    QString text;
    int size;
    int priority;
    double angle;
    QColor color;
    bool poi;
    QString symbol;
};

QPen linePen(const QColor &color, double width, bool dashed)
{
    QPen pen(color);
    pen.setCosmetic(true);
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    if (dashed) pen.setStyle(Qt::DashLine);
    return pen;
}
}

QImage renderVectorTile(const QByteArray &data, int depth, int childX, int childY, int zoom)
{
    const QByteArray raw = unpack(data);
    QVector<Layer> layers;
    Reader reader(raw);
    while (reader.more()) {
        const int tag = int(reader.varint());
        if (tag == 26) layers.append(layer(reader.bytes()));
        else reader.skip(tag & 7);
    }
    std::stable_sort(layers.begin(), layers.end(),
        [](const Layer &a, const Layer &b) { return order(a.name) < order(b.name); });
    QImage image(256, 256, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor("#f1eee6"));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QVector<Label> labels;
    const double subdivisions = double(1 << depth);
    for (const Layer &l : layers) {
        const double scale = 256.0 * subdivisions / l.extent;
        p.save();
        p.scale(scale, scale);
        p.translate(-childX * l.extent / subdivisions, -childY * l.extent / subdivisions);
        const int rank = order(l.name);
        if (rank == 7 && l.name != "water_name" && l.name != "transportation_name"
            && l.name != "places" && l.name != "place" && l.name != "pois" && l.name != "poi")
            continue;
        // Draw road casings first, then road surfaces.
        if (rank == 6) {
            p.setBrush(Qt::NoBrush);
            for (const Feature &f : l.features) {
                if (f.type != 2) continue;
                const RoadStyle style = roadStyle(properties(f, l), zoom);
                QPointF first;
                const QPainterPath path = geometry(f, first);
                p.setPen(linePen(style.edge, style.width + 1.6, style.dashed));
                p.drawPath(path);
            }
        }
        for (const Feature &f : l.features) {
            QPointF first;
            const QPainterPath path = geometry(f, first);
            const auto props = properties(f, l);
            const QString cls = props.value("kind", props.value("class"));
            if (f.type == 3) {
                QColor fill("#f1eee6");
                if (rank == 1) fill = landColor(cls);
                if (rank == 2) fill = QColor("#a9d5e5");
                if (rank == 4) fill = QColor("#d7c5b5");
                p.setPen(rank == 4 && zoom >= 15 ? linePen(QColor("#b6a390"), 0.8, false) : QPen(Qt::NoPen));
                p.setBrush(fill);
                p.drawPath(path);
            } else if (f.type == 2) {
                QColor color("#b0a59a");
                double width = 1;
                bool dashed = false;
                if (rank == 3) { color = QColor("#83c6dc"); width = 1.5; }
                if (rank == 5) { color = QColor("#aa91a6"); width = 1.2; dashed = true; }
                if (rank == 6) {
                    const RoadStyle style = roadStyle(props, zoom);
                    color = style.fill; width = style.width; dashed = style.dashed;
                }
                p.setPen(linePen(color, width, dashed));
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
            }
            const bool place = l.name == "places" || l.name == "place";
            const bool poi = l.name == "pois" || l.name == "poi";
            const bool road = rank == 6 || l.name == "transportation_name";
            const bool address = rank == 4 && cls == "address";
            QString name = displayName(props);
            int priority = 0, fontSize = 10;
            QColor color("#464039");
            double angle = 0;
            if (place && !name.isEmpty()) {
                const QString detail = props.value("kind_detail");
                priority = detail == "city" || cls == "country" || cls == "region" ? 100 : 85;
                fontSize = priority == 100 ? 15 : 12;
            } else if (poi && zoom >= 14) {
                priority = 65;
                fontSize = 10;
                color = poiColor(cls);
            } else if (road && f.type == 2 && zoom >= 12 && !name.isEmpty()) {
                priority = 45 + roadStyle(props, zoom).priority * 3;
                fontSize = 10;
            } else if (address && zoom >= 17) {
                name = props.value("addr_housenumber");
                priority = 15;
                fontSize = 9;
                color = QColor("#70675d");
            } else if (rank == 4 && f.type == 3 && zoom >= 16 && !name.isEmpty()) {
                priority = 55;
                fontSize = 10;
            } else if ((l.name == "water" || l.name == "water_name") && f.type != 3 && !name.isEmpty()) {
                priority = 35;
                color = QColor("#35789a");
            }
            if (!priority) continue;
            if (name.isEmpty() && !poi) continue;
            QPointF anchor = first;
            if (f.type == 2 && !path.isEmpty()) {
                double percent = 0.5;
                double bestDistance = 1e30;
                // A parent tile can cover many overzoomed tiles. Pick a point on
                // the visible part of the line for the current child tile.
                for (int step = 1; step < 20; ++step) {
                    const double t = step / 20.0;
                    const QPointF candidate = path.pointAtPercent(t);
                    const QPointF screen = p.worldTransform().map(candidate);
                    const double distance = QLineF(screen, QPointF(128, 128)).length();
                    if (distance < bestDistance) {
                        bestDistance = distance;
                        percent = t;
                        anchor = candidate;
                    }
                }
                if (road) {
                    angle = -path.angleAtPercent(percent);
                    if (angle > 90) angle -= 180;
                    if (angle < -90) angle += 180;
                }
            } else if (f.type == 3 && !path.isEmpty()) {
                anchor = path.boundingRect().center();
            }
            const QPointF pos = p.worldTransform().map(anchor);
            if (QRectF(2, 2, 252, 252).contains(pos))
                labels.append({pos, name, fontSize, priority, angle, color, poi, poi ? poiSymbol(cls) : QString()});
        }
        p.restore();
    }
    std::stable_sort(labels.begin(), labels.end(),
        [](const Label &a, const Label &b) { return a.priority > b.priority; });
    QVector<QRectF> occupied;
    for (const Label &label : labels) {
        QFont font = p.font();
        font.setPixelSize(label.size);
        font.setBold(label.priority >= 85);
        p.setFont(font);
        const double textWidth = p.fontMetrics().horizontalAdvance(label.text);
        if (textWidth > 230) continue;
        const double icon = label.poi ? 12 : 0;
        const double h = qMax(12, p.fontMetrics().height());
        QTransform transform;
        transform.translate(label.point.x(), label.point.y());
        transform.rotate(label.angle);
        const QRectF local(-textWidth / 2 - icon / 2, -h / 2, textWidth + icon, h);
        const QRectF box = transform.mapRect(local).adjusted(-2, -2, 2, 2);
        if (!QRectF(0, 0, 256, 256).contains(box)) continue;
        bool overlaps = false;
        for (const QRectF &other : occupied) if (other.intersects(box)) { overlaps = true; break; }
        if (overlaps) continue;
        occupied.append(box);
        p.save();
        p.setWorldTransform(transform);
        if (label.poi) {
            p.setPen(QPen(Qt::white, 1));
            p.setBrush(label.color);
            p.drawEllipse(QPointF(local.left() + 5, 0), 4.5, 4.5);
            if (!label.symbol.isEmpty()) {
                QFont symbolFont = font;
                symbolFont.setPixelSize(7);
                symbolFont.setBold(true);
                p.setFont(symbolFont);
                p.setPen(Qt::white);
                p.drawText(QRectF(local.left(), -5, 10, 10), Qt::AlignCenter, label.symbol);
                p.setFont(font);
            }
        }
        const QPointF baseline(local.left() + icon, (p.fontMetrics().ascent() - p.fontMetrics().descent()) / 2.0);
        QPainterPath glyphs;
        glyphs.addText(baseline, font, label.text);
        p.strokePath(glyphs, QPen(QColor(255, 255, 255, 235), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(glyphs, label.color);
        p.restore();
    }
    return image;
}

QVariantMap inspectVectorTile(const QByteArray &data, double x, double y, double tolerance)
{
    const QByteArray raw = unpack(data);
    Reader reader(raw);
    QVariantMap result;
    int best = -1;
    while (reader.more()) {
        const int tag = int(reader.varint());
        if (tag != 26) { reader.skip(tag & 7); continue; }
        const Layer l = layer(reader.bytes());
        if (l.name == "earth" || l.name == "land" || l.name == "landcover") continue;
        const QPointF target(x * l.extent, y * l.extent);
        const double radius = tolerance * l.extent;
        for (const Feature &f : l.features) {
            QPointF first;
            const QPainterPath path = geometry(f, first);
            bool hit = false;
            if (f.type == 1) hit = QLineF(first, target).length() <= radius;
            else if (f.type == 2) {
                if (!path.boundingRect().adjusted(-radius, -radius, radius, radius).contains(target)) continue;
                QPainterPathStroker stroker;
                stroker.setWidth(2 * radius);
                hit = stroker.createStroke(path).contains(target);
            } else if (f.type == 3) hit = path.contains(target);
            if (!hit) continue;
            const auto props = properties(f, l);
            const QString name = displayName(props);
            const QString kind = props.value("kind_detail", props.value("kind", props.value("class")));
            const QString number = props.value("addr_housenumber");
            const QString ref = props.value("ref");
            if (name.isEmpty() && number.isEmpty() && ref.isEmpty()) continue;
            const int priority = (l.name == "pois" || l.name == "poi") ? 5
                : l.name == "places" || l.name == "place" ? 4
                : l.name == "buildings" || l.name == "building" ? 3
                : l.name == "roads" || l.name == "transportation" ? 2 : 1;
            if (priority <= best) continue;
            best = priority;
            result.clear();
            result.insert("name", name.isEmpty() ? ref : name);
            result.insert("type", kind);
            result.insert("layer", l.name);
            if (!number.isEmpty()) result.insert("number", number);
            if (!ref.isEmpty()) result.insert("ref", ref);
        }
    }
    return result;
}
