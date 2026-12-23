#pragma once
#include <QQuickPaintedItem>
#include <QCache>
#include <QImage>
#include <QSqlDatabase>
#include <QThreadPool>
#include <QMutex>
#include <QSet>
#include <QVariantMap>

class MapCanvas : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY configurationChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
public:
    explicit MapCanvas(QQuickItem *parent = nullptr);
    ~MapCanvas() override;
    void paint(QPainter *painter) override;
    bool configured() const { return m_configured; }
    double zoom() const { return m_zoom; }
    void setTiles(const QString &directory, bool tms);
    bool setMbtiles(const QString &file, QString *error);
    Q_INVOKABLE void pan(double dx, double dy);
    Q_INVOKABLE void zoomAt(double x, double y, double delta);
    Q_INVOKABLE void resetView();
    Q_INVOKABLE QVariantMap coordinateAt(double x, double y) const;
    Q_INVOKABLE QVariantMap featureAt(double x, double y) const;
    void setLocation(double latitude, double longitude, const QString &label, double zoom = 16);
signals:
    void configurationChanged();
    void viewChanged();
private slots:
    void acceptVectorTile(QString key, QImage image, int generation);
private:
    QString m_directory;
    bool m_tms = false;
    bool m_configured = false;
    bool m_vector = false;
    int m_minVectorZoom = 0;
    int m_maxVectorZoom = 15;
    QPointF m_center = QPointF(0.5, 0.5);
    QPointF m_initialCenter = QPointF(0.5, 0.5);
    QPointF m_location;
    QString m_locationLabel;
    bool m_hasLocation = false;
    double m_zoom = 1;
    double m_initialZoom = 1;
    QCache<QString, QImage> m_cache;
    QCache<QString, QImage> m_vectorCache;
    QThreadPool m_workers;
    QMutex m_vectorMutex;
    QSet<QString> m_pending;
    int m_generation = 0;
    double worldSize() const;
    void constrain();
    const QImage *tile(int z, int x, int y);
    QImage vectorTile(int z, int x, int y, bool request);
    void clearVectorCache();
    void paintLocation(QPainter *p) const;
};
