#include "windowslocation.h"
#include <QWidget>
#include <QPointer>
#include <QMetaObject>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <locationapi.h>

class LocationEvents final : public ILocationEvents
{
public:
    explicit LocationEvents(WindowsLocation *owner) : m_owner(owner) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(ILocationEvents))) {
            *out = static_cast<ILocationEvents *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG refs = InterlockedDecrement(&m_refs);
        if (!refs) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE OnLocationChanged(REFIID iid, ILocationReport *report) override {
        if (!report || !IsEqualIID(iid, __uuidof(ILatLongReport))) return S_OK;
        ILatLongReport *latLong = nullptr;
        if (FAILED(report->QueryInterface(__uuidof(ILatLongReport), reinterpret_cast<void **>(&latLong))))
            return S_OK;
        double lat = 0, lon = 0, accuracy = 0;
        const bool valid = SUCCEEDED(latLong->GetLatitude(&lat)) && SUCCEEDED(latLong->GetLongitude(&lon));
        latLong->GetErrorRadius(&accuracy);
        latLong->Release();
        const QPointer<WindowsLocation> owner = m_owner;
        if (valid && owner) QMetaObject::invokeMethod(owner.data(), [owner, lat, lon, accuracy]() {
            if (owner) owner->deliver(lat, lon, accuracy);
        }, Qt::QueuedConnection);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnStatusChanged(REFIID, LOCATION_REPORT_STATUS status) override {
        const QPointer<WindowsLocation> owner = m_owner;
        if (status == REPORT_ACCESS_DENIED && owner)
            QMetaObject::invokeMethod(owner.data(), [owner]() {
                if (owner && owner->active())
                    owner->fail(QStringLiteral("Windows location access was denied. Check Location privacy settings."));
            }, Qt::QueuedConnection);
        return S_OK;
    }
private:
    LONG m_refs = 1;
    QPointer<WindowsLocation> m_owner;
};
#endif

WindowsLocation::WindowsLocation(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        fail(QStringLiteral("No location fix was available. Check Windows Location settings and your GPS device."));
    });
}

WindowsLocation::~WindowsLocation() { stop(); }

void WindowsLocation::request(QWidget *parent)
{
    stop();
#ifdef Q_OS_WIN
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    m_comInitialized = SUCCEEDED(init);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
        emit unavailable(QStringLiteral("Windows location could not be initialized."));
        return;
    }
    HRESULT hr = CoCreateInstance(__uuidof(Location), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(ILocation), reinterpret_cast<void **>(&m_location));
    if (FAILED(hr) || !m_location) {
        fail(QStringLiteral("The Windows location service is unavailable."));
        return;
    }
    IID reportType = __uuidof(ILatLongReport);
    hr = m_location->RequestPermissions(parent ? reinterpret_cast<HWND>(parent->winId()) : nullptr,
                                        &reportType, 1, TRUE);
    if (FAILED(hr)) {
        fail(QStringLiteral("Windows location permission was not granted."));
        return;
    }
    m_events = new LocationEvents(this);
    m_active = true;
    hr = m_location->RegisterForReport(m_events, reportType, 0);
    if (FAILED(hr)) {
        fail(QStringLiteral("Windows could not start location updates."));
        return;
    }
    m_timeout.start(20000);
#else
    Q_UNUSED(parent);
    emit unavailable(QStringLiteral("Live location is available on Windows in this build."));
#endif
}

void WindowsLocation::stop()
{
    m_active = false;
    m_timeout.stop();
#ifdef Q_OS_WIN
    if (m_location) {
        if (m_events) m_location->UnregisterForReport(__uuidof(ILatLongReport));
        m_location->Release();
        m_location = nullptr;
    }
    if (m_events) { m_events->Release(); m_events = nullptr; }
    if (m_comInitialized) { CoUninitialize(); m_comInitialized = false; }
#endif
}

void WindowsLocation::deliver(double latitude, double longitude, double accuracy)
{
    if (!m_active || !std::isfinite(latitude) || !std::isfinite(longitude)
        || latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180) return;
    stop();
    emit position(latitude, longitude, accuracy);
}

void WindowsLocation::fail(const QString &message)
{
    stop();
    emit unavailable(message);
}
