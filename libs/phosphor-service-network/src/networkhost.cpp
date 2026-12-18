// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/NetworkHost.h>

#include "networkinternal_p.h"

#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/NetworkConnection.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkStore.h>

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QHash>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QPointer>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>
#include <mutex>
#include <unordered_map>
#include <vector>

// NetworkManager's connection-settings type a{sa{sv}} for AddAndActivateConnection.
using NMConnectionSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(NMConnectionSettings)

Q_LOGGING_CATEGORY(lcNetworkHost, "phosphor.service.network.host")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kPath = "/org/freedesktop/NetworkManager";
constexpr auto kManagerIface = "org.freedesktop.NetworkManager";
constexpr auto kDeviceIface = "org.freedesktop.NetworkManager.Device";
constexpr auto kWirelessIface = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr auto kIp4ConfigIface = "org.freedesktop.NetworkManager.IP4Config";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";

void ensureConnectionSettingsRegistered()
{
    static std::once_flag once;
    std::call_once(once, [] {
        qDBusRegisterMetaType<QMap<QString, QVariantMap>>();
    });
}
} // namespace

namespace PhosphorServiceNetwork {

class NetworkHost::Private
{
public:
    struct FacadeSlot
    {
        uint32_t generation = 0;
        NetworkDevice* device = nullptr;
    };

    NetworkHost* owner = nullptr;
    QDBusConnection bus;
    NetworkStore store;

    quint64 generation = 0;
    quint64 propertyRevision = 0;
    quint64 deviceRevision = 0;
    QHash<QString, quint64> activationGenerations;
    std::unordered_map<uint32_t, quint64> deviceIpGenerations;
    std::unordered_map<uint32_t, FacadeSlot> deviceFacades;
    std::vector<QPointer<NetworkDeviceModel>> deviceModels;
    RemovingDeviceEntry* removingHead = nullptr;

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    [[nodiscard]] PhosphorDBus::Client manager() const
    {
        return PhosphorDBus::Client(bus, QLatin1String(kService), QLatin1String(kPath), &lcNetworkHost());
    }

    template<typename Fn>
    void dispatchDeviceModels(Fn&& fn)
    {
        if (deviceModels.empty()) {
            return;
        }
        const QPointer<NetworkHost> hostGuard(owner);
        std::array<std::byte, 512> stackBuf;
        std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
        std::pmr::vector<QPointer<NetworkDeviceModel>> snapshot(&arena);
        snapshot.reserve(deviceModels.size());
        for (const QPointer<NetworkDeviceModel>& m : deviceModels) {
            if (m) {
                snapshot.push_back(m);
            }
        }
        for (const QPointer<NetworkDeviceModel>& ptr : snapshot) {
            if (!hostGuard) {
                return;
            }
            if (!ptr.isNull() && ptr->host() == owner) {
                fn(ptr.data());
            }
        }
    }

    void emitManagerChanges(ManagerChangeMask mask)
    {
        if (!owner || !mask.any()) {
            return;
        }
        const QPointer<NetworkHost> guard(owner);
        if (mask.has(ManagerChangeMask::Available)) {
            Q_EMIT owner->availableChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::Wwan)) {
            Q_EMIT owner->wwanChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::WirelessHardwareEnabled)) {
            Q_EMIT owner->wirelessHardwareEnabledChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::ConnectivityCheckUri)) {
            Q_EMIT owner->connectivityCheckUriChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::NetworkingEnabled)) {
            Q_EMIT owner->networkingEnabledChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::WirelessEnabled)) {
            Q_EMIT owner->wirelessEnabledChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::Connectivity)) {
            Q_EMIT owner->connectivityChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(ManagerChangeMask::PrimaryConnectionType)) {
            Q_EMIT owner->primaryConnectionTypeChanged();
        }
    }

    NetworkDevice* findDeviceFacade(NetworkDeviceHandle handle) const
    {
        const auto it = deviceFacades.find(handle.index);
        if (it == deviceFacades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        return it->second.device;
    }

    NetworkDevice* ensureDeviceFacade(NetworkDeviceHandle handle)
    {
        if (!store.isValidDevice(handle)) {
            return nullptr;
        }
        if (NetworkDevice* existing = findDeviceFacade(handle)) {
            return existing;
        }
        NetworkDevice* dev = Detail::DeviceFacadeAccess::createHostBacked(owner, handle, bus, owner);
        deviceFacades[handle.index] = FacadeSlot{handle.generation, dev};
        return dev;
    }

    NetworkDevice* takeDeviceFacade(NetworkDeviceHandle handle)
    {
        const auto it = deviceFacades.find(handle.index);
        if (it == deviceFacades.end() || it->second.generation != handle.generation) {
            return nullptr;
        }
        NetworkDevice* dev = it->second.device;
        deviceFacades.erase(it);
        return dev;
    }

    void notifyDeviceUpdated(NetworkDeviceHandle handle, DeviceChangeMask mask)
    {
        if (!mask.anyObservable()) {
            return;
        }
        const QPointer<NetworkHost> hostGuard(owner);
        dispatchDeviceModels([this, handle, mask](NetworkDeviceModel* model) {
            Detail::DeviceModelObserverAccess::onDeviceChanged(model, owner, handle, mask);
        });
        if (!hostGuard) {
            return;
        }
        if (NetworkDevice* facade = findDeviceFacade(handle)) {
            Detail::DeviceFacadeAccess::notifyChanges(facade, mask);
        }
    }

    void requestDeviceAll(NetworkDeviceHandle handle)
    {
        if (!bus.isConnected() || !store.isValidDevice(handle)) {
            return;
        }
        const QString path = store.deviceCold(handle)->dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkHost());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kDeviceIface)}),
            owner);
        QObject::connect(
            watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                if (!store.isValidDevice(handle)) {
                    return;
                }
                const QDBusPendingReply<QVariantMap> reply = *call;
                if (reply.isError()) {
                    qCDebug(lcNetworkHost) << "Device GetAll failed for" << store.deviceCold(handle)->dbusPath << ":"
                                           << reply.error().message();
                    return;
                }
                applyDeviceProps(handle, reply.value());
            });
    }

    void fetchDeviceWireless(NetworkDeviceHandle handle)
    {
        if (!bus.isConnected() || !store.isValidDevice(handle)) {
            return;
        }
        const QString path = store.deviceCold(handle)->dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcNetworkHost());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kWirelessIface)}),
            owner);
        QObject::connect(
            watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                if (!store.isValidDevice(handle)) {
                    return;
                }
                const QDBusPendingReply<QVariantMap> reply = *call;
                if (reply.isError()) {
                    qCDebug(lcNetworkHost) << "Wireless GetAll failed for" << store.deviceCold(handle)->dbusPath << ":"
                                           << reply.error().message();
                    return;
                }
                const DeviceChangeMask mask = store.applyWirelessProperties(handle, reply.value());
                notifyDeviceUpdated(handle, mask);
            });
    }

    void fetchDeviceAddress(NetworkDeviceHandle handle)
    {
        if (!store.isValidDevice(handle)) {
            return;
        }
        const quint64 ipGen = ++deviceIpGenerations[handle.index];
        const QString ipPath = store.deviceCold(handle)->ipConfigPath;
        if (ipPath.isEmpty() || ipPath == QLatin1String("/")) {
            if (store.setDeviceIpAddress(handle, {})) {
                notifyDeviceUpdated(handle, {DeviceChangeMask::Details});
            }
            return;
        }
        if (!bus.isConnected()) {
            return;
        }
        auto* watcher = new QDBusPendingCallWatcher(
            PhosphorDBus::Client(bus, QLatin1String(kService), ipPath, &lcNetworkHost())
                .asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kIp4ConfigIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, handle, ipGen](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (!store.isValidDevice(handle)) {
                                 return;
                             }
                             const auto it = deviceIpGenerations.find(handle.index);
                             if (it == deviceIpGenerations.end() || it->second != ipGen) {
                                 return;
                             }
                             const QDBusPendingReply<QVariantMap> reply = *call;
                             if (reply.isError()) {
                                 return;
                             }
                             const QString address = parseIp4AddressFromProps(reply.value());
                             if (store.setDeviceIpAddress(handle, address)) {
                                 notifyDeviceUpdated(handle, {DeviceChangeMask::Details});
                             }
                         });
    }

    void applyDeviceProps(NetworkDeviceHandle handle, const QVariantMap& props)
    {
        DeviceChangeMask mask = store.applyDeviceProperties(handle, props);
        if (mask.has(DeviceChangeMask::BecameWifi) && store.markDeviceWirelessWatched(handle)) {
            fetchDeviceWireless(handle);
        }
        if (mask.has(DeviceChangeMask::IpConfigPathPresent)) {
            const QString ipPath = store.deviceCold(handle)->ipConfigPath;
            if (ipPath.isEmpty() || ipPath == QLatin1String("/")) {
                ++deviceIpGenerations[handle.index];
                if (store.setDeviceIpAddress(handle, {})) {
                    mask.bits |= DeviceChangeMask::Details;
                }
            } else {
                fetchDeviceAddress(handle);
            }
        }
        notifyDeviceUpdated(handle, mask);
    }

    void operation(const QString& path, const QString& iface, const QString& method, const QVariantList& arguments,
                   const QString& operationName, const QString& activationDevice = {})
    {
        if (!bus.isConnected()) {
            Q_EMIT owner->operationFinished(operationName, path,
                                            QStringLiteral("org.freedesktop.DBus.Error.Disconnected"));
            return;
        }
        const auto activation = activationGenerations.value(activationDevice);
        auto* watcher =
            new QDBusPendingCallWatcher(PhosphorDBus::Client(bus, QLatin1String(kService), path, &lcNetworkHost())
                                            .asyncCall(iface, method, arguments),
                                        owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, path, operationName, activationDevice, activation](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<> reply = *call;
                             if (!activationDevice.isEmpty() && !reply.isError()
                                 && activation != activationGenerations.value(activationDevice)) {
                                 const auto replyArgs = reply.reply().arguments();
                                 if (!replyArgs.isEmpty()) {
                                     const auto activePath = qvariant_cast<QDBusObjectPath>(replyArgs.constLast());
                                     if (!activePath.path().isEmpty() && activePath.path() != QLatin1String("/")) {
                                         operation(QLatin1String(kPath), QLatin1String(kManagerIface),
                                                   QStringLiteral("DeactivateConnection"),
                                                   {QVariant::fromValue(activePath)}, QStringLiteral("disconnect"));
                                     }
                                 }
                             }
                             Q_EMIT owner->operationFinished(operationName, path,
                                                             reply.isError() ? reply.error().name() : QString{});
                         });
    }

    void updateAndActivateWifiProfile(NetworkDevice* device, NetworkConnection* existing, const QString& passphrase,
                                      bool autoConnect, bool hidden, const QString& operationName)
    {
        const QString profilePath = existing->dbusPath();
        const QString devicePath = device->dbusPath();
        const auto activation = activationGenerations.value(devicePath);
        const QPointer<NetworkDevice> guardedDevice(device);
        const QPointer<NetworkConnection> guardedProfile(existing);
        auto* get = new QDBusPendingCallWatcher(
            PhosphorDBus::Client(bus, QLatin1String(kService), profilePath, &lcNetworkHost())
                .asyncCall(QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection"),
                           QStringLiteral("GetSettings")),
            owner);
        QObject::connect(
            get, &QDBusPendingCallWatcher::finished, owner,
            [this, profilePath, devicePath, activation, guardedDevice, guardedProfile, passphrase, autoConnect, hidden,
             operationName](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                const QDBusPendingReply<NMConnectionSettings> reply = *call;
                if (!guardedDevice || !guardedProfile || activation != activationGenerations.value(devicePath)
                    || reply.isError()) {
                    Q_EMIT owner->operationFinished(operationName, profilePath,
                                                    reply.isError() ? reply.error().name()
                                                                    : QStringLiteral("DeviceRemoved"));
                    return;
                }
                auto settings = reply.value();
                const QString existingKeyMgmt = settings.value(QStringLiteral("802-11-wireless-security"))
                                                    .value(QStringLiteral("key-mgmt"))
                                                    .toString();
                if (!existingKeyMgmt.isEmpty() && existingKeyMgmt != QLatin1String("wpa-psk")
                    && existingKeyMgmt != QLatin1String("sae")) {
                    Q_EMIT owner->operationFinished(operationName, profilePath, QStringLiteral("UnsupportedNetwork"));
                    return;
                }
                settings[QStringLiteral("connection")][QStringLiteral("autoconnect")] = autoConnect;
                if (hidden) {
                    settings[QStringLiteral("802-11-wireless")][QStringLiteral("hidden")] = true;
                }
                if (!passphrase.isEmpty()) {
                    auto& sec = settings[QStringLiteral("802-11-wireless-security")];
                    if (!sec.contains(QStringLiteral("key-mgmt"))) {
                        sec.insert(QStringLiteral("key-mgmt"), QStringLiteral("wpa-psk"));
                    }
                    sec.insert(QStringLiteral("psk"), passphrase);
                } else {
                    settings.remove(QStringLiteral("802-11-wireless-security"));
                }
                auto* update = new QDBusPendingCallWatcher(
                    PhosphorDBus::Client(bus, QLatin1String(kService), profilePath, &lcNetworkHost())
                        .asyncCall(QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection"),
                                   QStringLiteral("Update"), {QVariant::fromValue(settings)}),
                    owner);
                QObject::connect(update, &QDBusPendingCallWatcher::finished, owner,
                                 [this, profilePath, devicePath, activation, guardedDevice, guardedProfile,
                                  operationName](QDBusPendingCallWatcher* updated) {
                                     updated->deleteLater();
                                     const QDBusPendingReply<> result = *updated;
                                     if (!guardedDevice || !guardedProfile
                                         || activation != activationGenerations.value(devicePath) || result.isError()) {
                                         Q_EMIT owner->operationFinished(operationName, profilePath,
                                                                         result.isError()
                                                                             ? result.error().name()
                                                                             : QStringLiteral("DeviceRemoved"));
                                         return;
                                     }
                                     owner->activateConnection(guardedProfile, guardedDevice);
                                 });
            });
    }

    void addDevice(const QString& path)
    {
        if (!NetworkStore::isValidDevicePath(path)) {
            qCDebug(lcNetworkHost) << "Ignoring add for non-device path:" << path;
            return;
        }
        bool created = false;
        const NetworkDeviceHandle handle = store.ensureDevice(path, &created);
        if (!created) {
            qCDebug(lcNetworkHost) << "Device already known, ignoring duplicate add:" << path;
            return;
        }
        qCDebug(lcNetworkHost) << "Device added:" << path;

        const QPointer<NetworkHost> hostGuard(owner);
        dispatchDeviceModels([this, handle](NetworkDeviceModel* model) {
            Detail::DeviceModelObserverAccess::onDeviceAdded(model, owner, handle);
        });
        if (!hostGuard || !store.isValidDevice(handle)) {
            return;
        }
        static const QMetaMethod addedSignal = QMetaMethod::fromSignal(&NetworkHost::deviceAdded);
        if (owner->isSignalConnected(addedSignal)) {
            if (NetworkDevice* facade = ensureDeviceFacade(handle)) {
                Q_EMIT owner->deviceAdded(facade);
                if (!hostGuard) {
                    return;
                }
            }
        }
        Q_EMIT owner->deviceCountChanged();
        if (!hostGuard || !store.isValidDevice(handle)) {
            return;
        }
        requestDeviceAll(handle);
    }

    void removeDevice(const QString& path)
    {
        const NetworkDeviceHandle handle = store.findDeviceByPath(path);
        if (!handle.isValid()) {
            return;
        }
        qCDebug(lcNetworkHost) << "Device removed:" << path;

        RemovingDeviceEntry entry;
        entry.handle = handle;
        entry.hot = *store.deviceHot(handle);
        entry.cold = *store.deviceCold(handle);
        entry.facade = takeDeviceFacade(handle);
        if (entry.facade) {
            Detail::DeviceFacadeAccess::detachWithSnapshot(entry.facade, entry.hot, entry.cold);
        }
        deviceIpGenerations.erase(handle.index);

        const QPointer<NetworkHost> hostGuard(owner);
        entry.next = removingHead;
        removingHead = &entry;
        store.removeDevice(handle);

        dispatchDeviceModels([this, handle](NetworkDeviceModel* model) {
            Detail::DeviceModelObserverAccess::onDeviceRemoved(model, owner, handle);
        });

        if (hostGuard) {
            removingHead = entry.next;
        }
        if (!hostGuard) {
            return;
        }

        static const QMetaMethod removedSignal = QMetaMethod::fromSignal(&NetworkHost::deviceRemoved);
        if (entry.facade || owner->isSignalConnected(removedSignal)) {
            if (!entry.facade) {
                entry.facade = Detail::DeviceFacadeAccess::createDetached(entry.hot, entry.cold, bus, owner);
            }
            Q_EMIT owner->deviceRemoved(entry.facade);
            if (!hostGuard) {
                return;
            }
        }
        Q_EMIT owner->deviceCountChanged();
        if (!hostGuard) {
            return;
        }
        if (entry.facade) {
            entry.facade->deleteLater();
        }
    }
};

NetworkHost::NetworkHost(QObject* parent)
    : NetworkHost(QDBusConnection::systemBus(), parent)
{
}

NetworkHost::NetworkHost(QDBusConnection connection, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection)))
{
    d->owner = this;

    if (!d->bus.isConnected()) {
        qCWarning(lcNetworkHost) << "system bus unavailable: NetworkManager not accessible";
        return;
    }

    // One service-scoped PropertiesChanged subscription routes manager,
    // device, wireless, and IP4Config property changes by object path.
    const bool propsOk = d->bus.connect(QLatin1String(kService), QString(), QLatin1String(kPropsIface),
                                        QStringLiteral("PropertiesChanged"), this,
                                        SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
    const bool addedOk = d->bus.connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kManagerIface),
                                        QStringLiteral("DeviceAdded"), this, SLOT(_q_onDeviceAdded(QDBusObjectPath)));
    const bool removedOk =
        d->bus.connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kManagerIface),
                       QStringLiteral("DeviceRemoved"), this, SLOT(_q_onDeviceRemoved(QDBusObjectPath)));
    if (!propsOk || !addedOk || !removedOk) {
        qCWarning(lcNetworkHost) << "subscription failed: props=" << propsOk << " added=" << addedOk
                                 << " removed=" << removedOk;
    }

    auto* serviceWatcher =
        new QDBusServiceWatcher(QLatin1String(kService), d->bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& newOwner) {
                ++d->generation;
                const QPointer<NetworkHost> hostGuard(this);
                d->emitManagerChanges(d->store.resetManagerState());
                if (!hostGuard) {
                    return;
                }
                while (d->store.deviceCount() > 0) {
                    const NetworkDeviceHandle h = d->store.deviceHandles().front();
                    const QString devPath = d->store.deviceCold(h)->dbusPath;
                    d->removeDevice(devPath);
                    if (!hostGuard) {
                        return;
                    }
                }
                if (!newOwner.isEmpty()) {
                    refresh();
                }
            });
    refresh();
}

NetworkHost::~NetworkHost()
{
    // Notify bound device models before children and store tear down so
    // models detach cleanly while NetworkHost::Private is still alive.
    auto models = std::move(d->deviceModels);
    d->deviceModels.clear();
    for (const QPointer<NetworkDeviceModel>& ptr : models) {
        if (!ptr.isNull() && ptr->host() == this) {
            Detail::DeviceModelObserverAccess::onHostDestroyed(ptr.data(), this);
        }
    }
    auto facades = std::move(d->deviceFacades);
    d->deviceFacades.clear();
    for (const auto& [slotIdx, slot] : facades) {
        if (slot.device) {
            const NetworkDeviceHandle h{slotIdx, slot.generation};
            const DeviceHot hot = d->store.isValidDevice(h) ? *d->store.deviceHot(h) : DeviceHot{};
            const DeviceCold cold = d->store.isValidDevice(h) ? *d->store.deviceCold(h) : DeviceCold{};
            Detail::DeviceFacadeAccess::detachWithSnapshot(slot.device, hot, cold);
        }
    }
}

void NetworkHost::refresh()
{
    const auto generation = ++d->generation;
    const auto revision = d->propertyRevision;
    const auto deviceRevision = d->deviceRevision;

    // Manager scalar properties.
    {
        auto* watcher =
            new QDBusPendingCallWatcher(d->manager().asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"),
                                                               {QLatin1String(kManagerIface)}),
                                        this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, generation, revision](QDBusPendingCallWatcher* call) {
                    call->deleteLater();
                    if (generation != d->generation) {
                        return;
                    }
                    const QDBusPendingReply<QVariantMap> reply = *call;
                    if (reply.isError()) {
                        d->emitManagerChanges(d->store.setAvailable(false));
                        qCWarning(lcNetworkHost) << "manager GetAll failed:" << reply.error().message();
                        return;
                    }
                    if (revision != d->propertyRevision) {
                        refresh();
                        return;
                    }
                    const QPointer<NetworkHost> hostGuard(this);
                    d->emitManagerChanges(d->store.applyManagerProperties(reply.value()));
                    if (!hostGuard) {
                        return;
                    }
                    d->emitManagerChanges(d->store.setAvailable(true));
                });
    }

    // Device list.
    {
        auto* watcher = new QDBusPendingCallWatcher(
            d->manager().asyncCall(QLatin1String(kManagerIface), QStringLiteral("GetDevices")), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, generation, deviceRevision](QDBusPendingCallWatcher* call) {
                    call->deleteLater();
                    if (generation != d->generation) {
                        return;
                    }
                    const QDBusPendingReply<QList<QDBusObjectPath>> reply = *call;
                    if (reply.isError()) {
                        qCWarning(lcNetworkHost) << "GetDevices failed:" << reply.error().message();
                        return;
                    }
                    if (deviceRevision != d->deviceRevision) {
                        refresh();
                        return;
                    }
                    const QPointer<NetworkHost> hostGuard(this);
                    const auto paths = reply.value();
                    std::array<std::byte, 2048> scratchBuf;
                    std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
                    std::pmr::vector<QString> stalePaths(&arena);
                    for (const NetworkDeviceHandle h : d->store.deviceHandles()) {
                        const QString& devPath = d->store.deviceCold(h)->dbusPath;
                        if (!paths.contains(QDBusObjectPath(devPath))) {
                            stalePaths.push_back(devPath);
                        }
                    }
                    for (const QString& stale : stalePaths) {
                        d->removeDevice(stale);
                        if (!hostGuard) {
                            return;
                        }
                    }
                    d->store.reserveDevices(static_cast<std::size_t>(paths.size()));
                    for (const QDBusObjectPath& p : paths) {
                        d->addDevice(p.path());
                        if (!hostGuard) {
                            return;
                        }
                    }
                });
    }
}

bool NetworkHost::available() const
{
    return d->store.manager().available;
}
bool NetworkHost::wirelessHardwareEnabled() const
{
    return d->store.manager().wirelessHardwareEnabled;
}
bool NetworkHost::wwanSupported() const
{
    return d->store.manager().wwanSupported;
}
bool NetworkHost::wwanEnabled() const
{
    return d->store.manager().wwanEnabled;
}
bool NetworkHost::wwanHardwareEnabled() const
{
    return d->store.manager().wwanHardwareEnabled;
}
void NetworkHost::setWwanEnabled(bool enabled)
{
    d->operation(
        QLatin1String(kPath), QLatin1String(kPropsIface), QStringLiteral("Set"),
        {QLatin1String(kManagerIface), QStringLiteral("WwanEnabled"), QVariant::fromValue(QDBusVariant(enabled))},
        QStringLiteral("setWwanEnabled"));
}
QString NetworkHost::connectivityCheckUri() const
{
    return d->store.manager().connectivityCheckUri;
}

void NetworkHost::disconnectDevice(NetworkDevice* device)
{
    if (!device) {
        return;
    }
    const QString path = device->dbusPath();
    ++d->activationGenerations[path];
    d->operation(path, QLatin1String(kDeviceIface), QStringLiteral("Disconnect"), {}, QStringLiteral("disconnect"));
}

bool NetworkHost::networkingEnabled() const
{
    return d->store.manager().networkingEnabled;
}
bool NetworkHost::wirelessEnabled() const
{
    return d->store.manager().wirelessEnabled;
}

void NetworkHost::setWirelessEnabled(bool enabled)
{
    if (!d->bus.isConnected()) {
        return;
    }
    d->operation(
        QLatin1String(kPath), QLatin1String(kPropsIface), QStringLiteral("Set"),
        {QLatin1String(kManagerIface), QStringLiteral("WirelessEnabled"), QVariant::fromValue(QDBusVariant(enabled))},
        QStringLiteral("setWirelessEnabled"));
}

NetworkHost::Connectivity NetworkHost::connectivity() const
{
    return d->store.manager().connectivity;
}
QString NetworkHost::primaryConnectionType() const
{
    return d->store.manager().primaryConnectionType;
}
int NetworkHost::deviceCount() const
{
    return static_cast<int>(d->store.deviceCount());
}
const NetworkStore& NetworkHost::store() const
{
    return d->store;
}
QList<NetworkDevice*> NetworkHost::devices() const
{
    const auto handles = d->store.deviceHandles();
    QList<NetworkDevice*> out;
    out.reserve(static_cast<qsizetype>(handles.size()));
    for (const NetworkDeviceHandle h : handles) {
        if (NetworkDevice* dev = d->ensureDeviceFacade(h)) {
            out.append(dev);
        }
    }
    return out;
}

NetworkDevice* NetworkHost::deviceAt(int index) const
{
    const auto handles = d->store.deviceHandles();
    if (index < 0 || static_cast<std::size_t>(index) >= handles.size()) {
        return nullptr;
    }
    return d->ensureDeviceFacade(handles[static_cast<std::size_t>(index)]);
}

void NetworkHost::scanWifi()
{
    if (!d->bus.isConnected()) {
        return;
    }
    for (const NetworkDeviceHandle h : d->store.deviceHandles()) {
        const DeviceHot* hot = d->store.deviceHot(h);
        if (!hot || hot->deviceType != NetworkDevice::Wifi) {
            continue;
        }
        const QString path = d->store.deviceCold(h)->dbusPath;
        d->operation(path, QLatin1String(kWirelessIface), QStringLiteral("RequestScan"),
                     {QVariant::fromValue(QVariantMap{})}, QStringLiteral("RequestScan"));
    }
}

void NetworkHost::activateConnection(NetworkConnection* connection, NetworkDevice* device)
{
    if (!connection || !device || !d->bus.isConnected()) {
        return;
    }
    d->operation(QLatin1String(kPath), QLatin1String(kManagerIface), QStringLiteral("ActivateConnection"),
                 {QVariant::fromValue(QDBusObjectPath(connection->dbusPath())),
                  QVariant::fromValue(QDBusObjectPath(device->dbusPath())),
                  QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
                 QStringLiteral("activateConnection"), device->dbusPath());
}

namespace {

QMap<QString, QVariantMap> buildWifiSettings(const QString& ssid, const QString& passphrase, bool autoConnect,
                                             const QString& keyMgmt, bool hidden)
{
    QMap<QString, QVariantMap> settings;
    settings.insert(QStringLiteral("connection"),
                    QVariantMap{{QStringLiteral("id"), ssid},
                                {QStringLiteral("type"), QStringLiteral("802-11-wireless")},
                                {QStringLiteral("autoconnect"), autoConnect}});
    QVariantMap wireless{{QStringLiteral("ssid"), ssid.toUtf8()},
                         {QStringLiteral("mode"), QStringLiteral("infrastructure")}};
    if (hidden) {
        wireless.insert(QStringLiteral("hidden"), true);
    }
    settings.insert(QStringLiteral("802-11-wireless"), wireless);
    if (!passphrase.isEmpty()) {
        settings.insert(QStringLiteral("802-11-wireless-security"),
                        QVariantMap{{QStringLiteral("key-mgmt"), keyMgmt}, {QStringLiteral("psk"), passphrase}});
    }
    return settings;
}

} // namespace

void NetworkHost::connectToAccessPoint(NetworkDevice* device, AccessPoint* accessPoint, const QString& passphrase,
                                       bool autoConnect, NetworkConnection* existing)
{
    if (!device || !accessPoint || !d->bus.isConnected()) {
        return;
    }
    if (accessPoint->ssid().isEmpty() || accessPoint->dbusPath().isEmpty()) {
        Q_EMIT operationFinished(QStringLiteral("connectToAccessPoint"), device->dbusPath(),
                                 QStringLiteral("UnsupportedNetwork"));
        return;
    }
    if (!passphrase.isEmpty() && !NetworkStore::isValidWpaPassphrase(passphrase)) {
        Q_EMIT operationFinished(QStringLiteral("connectToAccessPoint"), device->dbusPath(),
                                 QStringLiteral("InvalidPassphrase"));
        return;
    }
    if (accessPoint->secured()
        && (accessPoint->security() == QLatin1String("802.1X") || accessPoint->security() == QLatin1String("WEP")
            || passphrase.isEmpty())) {
        Q_EMIT operationFinished(QStringLiteral("connectToAccessPoint"), device->dbusPath(),
                                 QStringLiteral("UnsupportedNetwork"));
        return;
    }
    ensureConnectionSettingsRegistered();

    if (existing) {
        if (existing->ssid() != accessPoint->ssid() || existing->connectionType() != QLatin1String("802-11-wireless")) {
            Q_EMIT operationFinished(QStringLiteral("connectToAccessPoint"), device->dbusPath(),
                                     QStringLiteral("UnsupportedNetwork"));
            return;
        }
        d->updateAndActivateWifiProfile(device, existing, passphrase, autoConnect, false,
                                        QStringLiteral("connectToAccessPoint"));
        return;
    }

    const QString keyMgmt =
        accessPoint->security() == QLatin1String("WPA3") ? QStringLiteral("sae") : QStringLiteral("wpa-psk");
    const auto settings = buildWifiSettings(accessPoint->ssid(), passphrase, autoConnect, keyMgmt, false);

    d->operation(QLatin1String(kPath), QLatin1String(kManagerIface), QStringLiteral("AddAndActivateConnection"),
                 {QVariant::fromValue(settings), QVariant::fromValue(QDBusObjectPath(device->dbusPath())),
                  QVariant::fromValue(QDBusObjectPath(accessPoint->dbusPath()))},
                 QStringLiteral("connectToAccessPoint"), device->dbusPath());
}

void NetworkHost::connectToHiddenNetwork(NetworkDevice* device, const QString& ssid, const QString& passphrase,
                                         bool autoConnect, NetworkConnection* existing)
{
    if (!device || !d->bus.isConnected()) {
        return;
    }
    if (!NetworkStore::isValidDevicePath(device->dbusPath())) {
        Q_EMIT operationFinished(QStringLiteral("connectToHiddenNetwork"), device->dbusPath(),
                                 QStringLiteral("UnsupportedNetwork"));
        return;
    }
    const QByteArray ssidBytes = ssid.toUtf8();
    if (ssidBytes.isEmpty() || ssidBytes.size() > 32 || ssidBytes.contains('\0')) {
        Q_EMIT operationFinished(QStringLiteral("connectToHiddenNetwork"), device->dbusPath(),
                                 QStringLiteral("InvalidSsid"));
        return;
    }
    if (!passphrase.isEmpty() && !NetworkStore::isValidWpaPassphrase(passphrase)) {
        Q_EMIT operationFinished(QStringLiteral("connectToHiddenNetwork"), device->dbusPath(),
                                 QStringLiteral("InvalidPassphrase"));
        return;
    }
    ensureConnectionSettingsRegistered();

    if (existing) {
        if (existing->ssid() != ssid || existing->connectionType() != QLatin1String("802-11-wireless")) {
            Q_EMIT operationFinished(QStringLiteral("connectToHiddenNetwork"), device->dbusPath(),
                                     QStringLiteral("UnsupportedNetwork"));
            return;
        }
        d->updateAndActivateWifiProfile(device, existing, passphrase, autoConnect, true,
                                        QStringLiteral("connectToHiddenNetwork"));
        return;
    }

    const auto settings = buildWifiSettings(ssid, passphrase, autoConnect, QStringLiteral("wpa-psk"), true);

    d->operation(QLatin1String(kPath), QLatin1String(kManagerIface), QStringLiteral("AddAndActivateConnection"),
                 {QVariant::fromValue(settings), QVariant::fromValue(QDBusObjectPath(device->dbusPath())),
                  QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
                 QStringLiteral("connectToHiddenNetwork"), device->dbusPath());
}

void NetworkHost::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                         const QStringList& invalidated, const QDBusMessage& message)
{
    const QString path = message.path();
    if (iface == QLatin1String(kManagerIface) && path == QLatin1String(kPath)) {
        ++d->propertyRevision;
        const QPointer<NetworkHost> hostGuard(this);
        d->emitManagerChanges(d->store.applyManagerProperties(changed));
        if (!hostGuard) {
            return;
        }
        if (!invalidated.isEmpty()) {
            refresh();
        }
        return;
    }

    if (iface == QLatin1String(kDeviceIface)) {
        const NetworkDeviceHandle handle = d->store.findDeviceByPath(path);
        if (!handle.isValid()) {
            return;
        }
        const QPointer<NetworkHost> hostGuard(this);
        d->applyDeviceProps(handle, changed);
        if (!hostGuard) {
            return;
        }
        if (!invalidated.isEmpty()) {
            d->requestDeviceAll(handle);
        }
        return;
    }

    if (iface == QLatin1String(kWirelessIface)) {
        const NetworkDeviceHandle handle = d->store.findDeviceByPath(path);
        if (!handle.isValid()) {
            return;
        }
        const QPointer<NetworkHost> hostGuard(this);
        const DeviceChangeMask mask = d->store.applyWirelessProperties(handle, changed);
        d->notifyDeviceUpdated(handle, mask);
        if (!hostGuard) {
            return;
        }
        if (!invalidated.isEmpty()) {
            d->fetchDeviceWireless(handle);
        }
        return;
    }

    if (iface == QLatin1String(kIp4ConfigIface)) {
        if (path.isEmpty() || path == QLatin1String("/")) {
            return;
        }
        const QPointer<NetworkHost> hostGuard(this);
        std::array<std::byte, 512> scratchBuf;
        std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
        std::pmr::vector<NetworkDeviceHandle> matching(&arena);
        for (const NetworkDeviceHandle h : d->store.deviceHandles()) {
            if (d->store.deviceCold(h)->ipConfigPath == path) {
                matching.push_back(h);
            }
        }
        for (const NetworkDeviceHandle h : matching) {
            if (!hostGuard) {
                return;
            }
            d->fetchDeviceAddress(h);
        }
    }
}

void NetworkHost::_q_onDeviceAdded(const QDBusObjectPath& path)
{
    ++d->deviceRevision;
    d->addDevice(path.path());
}

void NetworkHost::_q_onDeviceRemoved(const QDBusObjectPath& path)
{
    ++d->deviceRevision;
    d->removeDevice(path.path());
}

namespace Detail {

const NetworkStore& HostAccess::store(const NetworkHost* host)
{
    return host->d->store;
}

void HostAccess::registerDeviceModel(NetworkHost* host, NetworkDeviceModel* model)
{
    if (!host || !model) {
        return;
    }
    auto& models = host->d->deviceModels;
    std::erase_if(models, [](const QPointer<NetworkDeviceModel>& ptr) {
        return ptr.isNull();
    });
    const bool already = std::any_of(models.cbegin(), models.cend(), [model](const QPointer<NetworkDeviceModel>& ptr) {
        return ptr.data() == model;
    });
    if (!already) {
        models.emplace_back(model);
    }
}

void HostAccess::unregisterDeviceModel(NetworkHost* host, NetworkDeviceModel* model)
{
    if (!host || !model) {
        return;
    }
    std::erase_if(host->d->deviceModels, [model](const QPointer<NetworkDeviceModel>& ptr) {
        return ptr.isNull() || ptr.data() == model;
    });
}

NetworkDevice* HostAccess::ensureDeviceFacade(NetworkHost* host, NetworkDeviceHandle handle)
{
    return host ? host->d->ensureDeviceFacade(handle) : nullptr;
}

const RemovingDeviceEntry* HostAccess::findRemovingDevice(const NetworkHost* host, NetworkDeviceHandle handle)
{
    if (!host) {
        return nullptr;
    }
    for (const RemovingDeviceEntry* e = host->d->removingHead; e != nullptr; e = e->next) {
        if (e->handle == handle) {
            return e;
        }
    }
    return nullptr;
}

NetworkDevice* HostAccess::ensureRemovingDeviceFacade(NetworkHost* host, RemovingDeviceEntry* entry)
{
    if (!host || !entry) {
        return nullptr;
    }
    if (!entry->facade) {
        entry->facade = DeviceFacadeAccess::createDetached(entry->hot, entry->cold, host->d->bus, host);
    }
    return entry->facade;
}

void HostAccess::onDeviceFacadeDestroyed(NetworkHost* host, NetworkDeviceHandle handle, NetworkDevice* device)
{
    if (!host || !host->d) {
        return;
    }
    const auto it = host->d->deviceFacades.find(handle.index);
    if (it != host->d->deviceFacades.end() && it->second.generation == handle.generation
        && it->second.device == device) {
        host->d->deviceFacades.erase(it);
    }
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
