// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkDevice.h>

#include "networkinternal_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QPointer>

Q_LOGGING_CATEGORY(lcNetworkDevice, "phosphor.service.network.device")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kDeviceIface = "org.freedesktop.NetworkManager.Device";
constexpr auto kWirelessIface = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr auto kIp4ConfigIface = "org.freedesktop.NetworkManager.IP4Config";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
} // namespace

namespace PhosphorServiceNetwork {

class NetworkDevice::Private
{
public:
    NetworkDevice* owner = nullptr;
    QDBusConnection bus;

    // Host-backed mode: host is non-null and handle is valid in host->store().
    QPointer<NetworkHost> host;
    NetworkDeviceHandle handle;

    // Standalone mode: owns a single-entry NetworkStore and D-Bus subscriptions.
    std::unique_ptr<NetworkStore> standaloneStore;
    quint64 ipGeneration = 0;
    QString watchedIpConfigPath;

    // Detached snapshot fallback (used once removed from host or detached).
    DeviceHot snapshotHot;
    DeviceCold snapshotCold;

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    [[nodiscard]] const DeviceHot& currentHot() const noexcept
    {
        if (host && handle.isValid()) {
            if (const DeviceHot* h = Detail::HostAccess::store(host).deviceHot(handle)) {
                return *h;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const DeviceHot* h = standaloneStore->deviceHot(handle)) {
                return *h;
            }
        }
        return snapshotHot;
    }

    [[nodiscard]] const DeviceCold& currentCold() const noexcept
    {
        if (host && handle.isValid()) {
            if (const DeviceCold* c = Detail::HostAccess::store(host).deviceCold(handle)) {
                return *c;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const DeviceCold* c = standaloneStore->deviceCold(handle)) {
                return *c;
            }
        }
        return snapshotCold;
    }

    void emitChanges(DeviceChangeMask mask)
    {
        if (!owner || !mask.anyObservable()) {
            return;
        }
        const QPointer<NetworkDevice> guard(owner);
        if (mask.has(DeviceChangeMask::InterfaceName)) {
            Q_EMIT owner->interfaceNameChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(DeviceChangeMask::DeviceType)) {
            Q_EMIT owner->deviceTypeChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(DeviceChangeMask::State)) {
            Q_EMIT owner->stateChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(DeviceChangeMask::Managed)) {
            Q_EMIT owner->managedChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(DeviceChangeMask::ActiveAccessPointPath)) {
            Q_EMIT owner->activeAccessPointPathChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(DeviceChangeMask::Details)) {
            Q_EMIT owner->detailsChanged();
        }
    }

    void requestAllStandalone()
    {
        if (!standaloneStore || !bus.isConnected()) {
            return;
        }
        const QString path = currentCold().dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkDevice());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kDeviceIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcNetworkDevice) << "GetAll failed for" << currentCold().dbusPath << ":"
                                         << reply.error().message();
                return;
            }
            applyDevicePropsStandalone(reply.value());
        });
    }

    void fetchWirelessStandalone()
    {
        if (!standaloneStore || !bus.isConnected()) {
            return;
        }
        const QString path = currentCold().dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkDevice());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kWirelessIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcNetworkDevice) << "Wireless GetAll failed for" << currentCold().dbusPath << ":"
                                         << reply.error().message();
                return;
            }
            const DeviceChangeMask mask = standaloneStore->applyWirelessProperties(handle, reply.value());
            emitChanges(mask);
        });
    }

    void fetchAddressStandalone()
    {
        if (!standaloneStore) {
            return;
        }
        const quint64 generation = ++ipGeneration;
        const QString ipPath = currentCold().ipConfigPath;
        if (ipPath.isEmpty() || ipPath == QLatin1String("/")) {
            if (standaloneStore->setDeviceIpAddress(handle, {})) {
                Q_EMIT owner->detailsChanged();
            }
            return;
        }
        if (!bus.isConnected()) {
            return;
        }
        auto* watcher = new QDBusPendingCallWatcher(
            PhosphorDBus::Client(bus, QLatin1String(kService), ipPath, &lcNetworkDevice())
                .asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kIp4ConfigIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, generation](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<QVariantMap> reply = *call;
                             if (generation != ipGeneration || reply.isError()) {
                                 return;
                             }
                             const QString address = parseIp4AddressFromProps(reply.value());
                             if (standaloneStore->setDeviceIpAddress(handle, address)) {
                                 Q_EMIT owner->detailsChanged();
                             }
                         });
    }

    void applyDevicePropsStandalone(const QVariantMap& props)
    {
        if (!standaloneStore) {
            return;
        }
        DeviceChangeMask mask = standaloneStore->applyDeviceProperties(handle, props);
        if (mask.has(DeviceChangeMask::BecameWifi) && standaloneStore->markDeviceWirelessWatched(handle)) {
            fetchWirelessStandalone();
        }
        if (mask.has(DeviceChangeMask::IpConfigPathChanged)) {
            const QString nextPath = currentCold().ipConfigPath;
            if (!watchedIpConfigPath.isEmpty() && watchedIpConfigPath != QLatin1String("/")) {
                bus.disconnect(QLatin1String(kService), watchedIpConfigPath, QLatin1String(kPropsIface),
                               QStringLiteral("PropertiesChanged"), owner,
                               SLOT(_q_onIpChanged(QString, QVariantMap, QStringList)));
            }
            watchedIpConfigPath = nextPath;
            if (!watchedIpConfigPath.isEmpty() && watchedIpConfigPath != QLatin1String("/")) {
                bus.connect(QLatin1String(kService), watchedIpConfigPath, QLatin1String(kPropsIface),
                            QStringLiteral("PropertiesChanged"), owner,
                            SLOT(_q_onIpChanged(QString, QVariantMap, QStringList)));
            }
        }
        if (mask.has(DeviceChangeMask::IpConfigPathPresent)) {
            const QString ipPath = currentCold().ipConfigPath;
            if (ipPath.isEmpty() || ipPath == QLatin1String("/")) {
                ++ipGeneration;
                if (standaloneStore->setDeviceIpAddress(handle, {})) {
                    mask.bits |= DeviceChangeMask::Details;
                }
            } else {
                fetchAddressStandalone();
            }
        }
        emitChanges(mask);
    }
};

NetworkDevice::NetworkDevice(const QString& dbusPath, QObject* parent)
    : NetworkDevice(QDBusConnection::systemBus(), dbusPath, parent)
{
}

NetworkDevice::NetworkDevice(QDBusConnection connection, const QString& dbusPath, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection)))
{
    d->owner = this;
    d->standaloneStore = std::make_unique<NetworkStore>();
    d->handle = d->standaloneStore->ensureDevice(dbusPath);
    d->snapshotCold.dbusPath = dbusPath;

    if (!d->bus.isConnected()) {
        qCWarning(lcNetworkDevice) << "system bus unavailable; device inert:" << dbusPath;
        return;
    }
    const bool ok = d->bus.connect(QLatin1String(kService), dbusPath, QLatin1String(kPropsIface),
                                   QStringLiteral("PropertiesChanged"), this,
                                   SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (!ok) {
        qCWarning(lcNetworkDevice) << "PropertiesChanged subscription failed for" << dbusPath;
    }
    d->requestAllStandalone();
}

NetworkDevice::NetworkDevice(std::unique_ptr<Private> priv, QObject* parent)
    : QObject(parent)
    , d(std::move(priv))
{
    d->owner = this;
}

NetworkDevice::~NetworkDevice()
{
    if (d && d->host && d->handle.isValid()) {
        Detail::HostAccess::onDeviceFacadeDestroyed(d->host, d->handle, this);
    }
}

QString NetworkDevice::dbusPath() const
{
    return d->currentCold().dbusPath;
}
QString NetworkDevice::interfaceName() const
{
    return d->currentCold().interfaceName;
}
NetworkDevice::DeviceType NetworkDevice::deviceType() const
{
    return d->currentHot().deviceType;
}
NetworkDevice::DeviceState NetworkDevice::state() const
{
    return d->currentHot().state;
}
bool NetworkDevice::managed() const
{
    return d->currentHot().managed;
}
QString NetworkDevice::activeAccessPointPath() const
{
    return d->currentCold().activeAccessPointPath;
}
uint NetworkDevice::stateReason() const
{
    return d->currentHot().stateReason;
}
uint NetworkDevice::bitrate() const
{
    return d->currentHot().bitrate;
}
QString NetworkDevice::ipAddress() const
{
    return d->currentCold().ipAddress;
}
qint64 NetworkDevice::lastScan() const
{
    return d->currentHot().lastScan;
}

void NetworkDevice::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                           const QStringList& invalidated)
{
    if (!d->standaloneStore) {
        return;
    }
    const QPointer<NetworkDevice> guard(this);
    if (iface == QLatin1String(kWirelessIface)) {
        const DeviceChangeMask mask = d->standaloneStore->applyWirelessProperties(d->handle, changed);
        d->emitChanges(mask);
        if (!guard) {
            return;
        }
        if (!invalidated.isEmpty()) {
            d->fetchWirelessStandalone();
        }
        return;
    }
    if (iface != QLatin1String(kDeviceIface)) {
        return;
    }
    d->applyDevicePropsStandalone(changed);
    if (!guard) {
        return;
    }
    if (!invalidated.isEmpty()) {
        d->requestAllStandalone();
    }
}

void NetworkDevice::_q_onIpChanged(const QString& iface, const QVariantMap&, const QStringList&)
{
    if (!d->standaloneStore) {
        return;
    }
    if (iface == QLatin1String(kIp4ConfigIface)) {
        d->fetchAddressStandalone();
    }
}

namespace Detail {

NetworkDevice* DeviceFacadeAccess::createHostBacked(NetworkHost* host, NetworkDeviceHandle handle, QDBusConnection bus,
                                                    QObject* parent)
{
    auto priv = std::make_unique<NetworkDevice::Private>(std::move(bus));
    priv->host = host;
    priv->handle = handle;
    if (const DeviceHot* hot = HostAccess::store(host).deviceHot(handle)) {
        priv->snapshotHot = *hot;
    }
    if (const DeviceCold* cold = HostAccess::store(host).deviceCold(handle)) {
        priv->snapshotCold = *cold;
    }
    return new NetworkDevice(std::move(priv), parent);
}

NetworkDevice* DeviceFacadeAccess::createDetached(const DeviceHot& hot, const DeviceCold& cold, QDBusConnection bus,
                                                  QObject* parent)
{
    auto priv = std::make_unique<NetworkDevice::Private>(std::move(bus));
    priv->snapshotHot = hot;
    priv->snapshotCold = cold;
    return new NetworkDevice(std::move(priv), parent);
}

void DeviceFacadeAccess::notifyChanges(NetworkDevice* device, DeviceChangeMask mask)
{
    if (device && device->d) {
        device->d->emitChanges(mask);
    }
}

void DeviceFacadeAccess::detachWithSnapshot(NetworkDevice* device, const DeviceHot& hot, const DeviceCold& cold)
{
    if (!device || !device->d) {
        return;
    }
    device->d->snapshotHot = hot;
    device->d->snapshotCold = cold;
    device->d->host = nullptr;
    device->d->handle = {};
}

QDBusConnection DeviceFacadeAccess::busOf(const NetworkDevice* device)
{
    return (device && device->d) ? device->d->bus : QDBusConnection::systemBus();
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
