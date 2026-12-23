#pragma once
#include <QObject>
#include <QTimer>

#ifdef Q_OS_WIN
struct ILocation;
class LocationEvents;
#endif

class WindowsLocation : public QObject
{
    Q_OBJECT
public:
    explicit WindowsLocation(QObject *parent = nullptr);
    ~WindowsLocation() override;
    void request(QWidget *parent);
    bool active() const { return m_active; }
    void deliver(double latitude, double longitude, double accuracy);
    void fail(const QString &message);
signals:
    void position(double latitude, double longitude, double accuracy);
    void unavailable(QString message);
private:
    void stop();
    QTimer m_timeout;
    bool m_active = false;
#ifdef Q_OS_WIN
    ILocation *m_location = nullptr;
    LocationEvents *m_events = nullptr;
    bool m_comInitialized = false;
#endif
};
