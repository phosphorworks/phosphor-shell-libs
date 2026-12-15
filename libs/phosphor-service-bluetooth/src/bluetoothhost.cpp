// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "bluetoothhost_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QMetaMethod>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>

Q_LOGGING_CATEGORY(lcBluetoothHost, "phosphor.service.bluetooth.host")

namespace PhosphorServiceBluetooth {

namespace {

template<typename ModelType, typename Fn>
void dispatchModelsImpl(const BluetoothHost* owner, const std::vector<QPointer<ModelType>>& models, Fn&& fn)
{
    if (!owner || models.empty())
        return;
    const QPointer<const BluetoothHost> hostGuard(owner);
    alignas(QPointer<ModelType>) std::array<std::byte, 32 * sizeof(QPointer<ModelType>)> stackBuf{};
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<QPointer<ModelType>> snapshot(&arena);
    snapshot.reserve(models.size());
    for (const auto& ptr : models) {
        if (!ptr.isNull() && ptr->host() == owner)
            snapshot.push_back(ptr);
    }
    for (const auto& ptr : snapshot) {
        if (!hostGuard)
            return;
        if (!ptr.isNull() && ptr->host() == owner)
            fn(ptr.data());
    }
}

} // namespace

BluetoothAdapter* BluetoothHost::Private::adapterFacadeFor(BluetoothAdapterHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= adapterFacades.size() || !store.isAlive(handle))
        return nullptr;
    return adapterFacades[handle.index];
}

BluetoothAdapter* BluetoothHost::Private::ensureAdapterFacade(BluetoothAdapterHandle handle)
{
    const BluetoothAdapterCold* cold = store.adapterCold(handle);
    if (!cold)
        return nullptr;
    if (handle.index >= adapterFacades.size())
        adapterFacades.resize(handle.index + 1, nullptr);
    if (!adapterFacades[handle.index])
        adapterFacades[handle.index] = new BluetoothAdapter(owner, handle, cold->dbusPath, owner);
    return adapterFacades[handle.index];
}

BluetoothHost::Private::RemovingAdapterEntry*
BluetoothHost::Private::findRemovingAdapter(BluetoothAdapterHandle handle) const noexcept
{
    for (RemovingAdapterEntry* cur = removingAdapterHead; cur != nullptr; cur = cur->prev) {
        if (cur->handle == handle)
            return cur;
    }
    return nullptr;
}

BluetoothAdapter* BluetoothHost::Private::ensureRemovingAdapterFacade(RemovingAdapterEntry* entry)
{
    if (!entry)
        return nullptr;
    if (!entry->facade) {
        auto* detached = new BluetoothAdapter(nullptr, {}, entry->cold.dbusPath, owner);
        detached->attachDetachedSnapshot(entry->cold, entry->flags);
        entry->facade = detached;
    }
    return entry->facade.data();
}

void BluetoothHost::Private::clearAdapterFacadeSlot(BluetoothAdapterHandle handle,
                                                    const BluetoothAdapter* expected) noexcept
{
    if (handle.index < adapterFacades.size() && adapterFacades[handle.index] == expected)
        adapterFacades[handle.index] = nullptr;
}

BluetoothDevice* BluetoothHost::Private::deviceFacadeFor(BluetoothDeviceHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= deviceFacades.size() || !store.isAlive(handle))
        return nullptr;
    return deviceFacades[handle.index];
}

BluetoothDevice* BluetoothHost::Private::ensureDeviceFacade(BluetoothDeviceHandle handle)
{
    const BluetoothDeviceCold* cold = store.deviceCold(handle);
    if (!cold)
        return nullptr;
    if (handle.index >= deviceFacades.size())
        deviceFacades.resize(handle.index + 1, nullptr);
    if (!deviceFacades[handle.index])
        deviceFacades[handle.index] = new BluetoothDevice(owner, handle, cold->dbusPath, owner);
    return deviceFacades[handle.index];
}

BluetoothHost::Private::RemovingDeviceEntry*
BluetoothHost::Private::findRemovingDevice(BluetoothDeviceHandle handle) const noexcept
{
    for (RemovingDeviceEntry* cur = removingDeviceHead; cur != nullptr; cur = cur->prev) {
        if (cur->handle == handle)
            return cur;
    }
    return nullptr;
}

BluetoothDevice* BluetoothHost::Private::ensureRemovingDeviceFacade(RemovingDeviceEntry* entry)
{
    if (!entry)
        return nullptr;
    if (!entry->facade) {
        auto* detached = new BluetoothDevice(nullptr, {}, entry->cold.dbusPath, owner);
        detached->attachDetachedSnapshot(entry->cold, entry->flags, entry->rssi, entry->batteryPercentage);
        entry->facade = detached;
    }
    return entry->facade.data();
}

void BluetoothHost::Private::clearDeviceFacadeSlot(BluetoothDeviceHandle handle,
                                                   const BluetoothDevice* expected) noexcept
{
    if (handle.index < deviceFacades.size() && deviceFacades[handle.index] == expected)
        deviceFacades[handle.index] = nullptr;
}

void BluetoothHost::Private::addAdapterModel(BluetoothAdapterModel* model)
{
    if (!model)
        return;
    for (const auto& ptr : adapterModels) {
        if (ptr.data() == model)
            return;
    }
    adapterModels.emplace_back(model);
}

void BluetoothHost::Private::removeAdapterModel(BluetoothAdapterModel* model) noexcept
{
    std::erase_if(adapterModels, [model](const QPointer<BluetoothAdapterModel>& ptr) {
        return ptr.isNull() || ptr.data() == model;
    });
}

void BluetoothHost::Private::addDeviceModel(BluetoothDeviceModel* model)
{
    if (!model)
        return;
    for (const auto& ptr : deviceModels) {
        if (ptr.data() == model)
            return;
    }
    deviceModels.emplace_back(model);
}

void BluetoothHost::Private::removeDeviceModel(BluetoothDeviceModel* model) noexcept
{
    std::erase_if(deviceModels, [model](const QPointer<BluetoothDeviceModel>& ptr) {
        return ptr.isNull() || ptr.data() == model;
    });
}

void BluetoothHost::Private::handleInterfacesAdded(const QString& path, const PhosphorDBus::InterfaceMap& interfaces)
{
    const QPointer<BluetoothHost> hostGuard(owner);
    const auto adapterIt = interfaces.constFind(QLatin1String(kAdapterIface));
    if (adapterIt != interfaces.cend()) {
        addAdapter(path, adapterIt.value());
        if (!hostGuard)
            return;
    }

    const auto batteryIt = interfaces.constFind(QLatin1String(kBatteryIface));
    const auto deviceIt = interfaces.constFind(QLatin1String(kDeviceIface));
    if (deviceIt != interfaces.cend()) {
        const QVariantMap* initialBattery = (batteryIt != interfaces.cend()) ? &batteryIt.value() : nullptr;
        const bool added = addDevice(path, deviceIt.value(), initialBattery);
        if (added || !hostGuard)
            return;
    }

    if (batteryIt != interfaces.cend()) {
        const BluetoothDeviceHandle devHandle = store.findDeviceByPath(path);
        if (devHandle.isValid())
            applyDeviceBattery(devHandle, batteryIt.value());
    }
}

void BluetoothHost::Private::handleInterfacesRemoved(const QString& path, const QStringList& interfaces)
{
    const QPointer<BluetoothHost> hostGuard(owner);
    if (interfaces.contains(QLatin1String(kAdapterIface))) {
        const BluetoothAdapterHandle adapterHandle = store.findAdapterByPath(path);
        if (adapterHandle.isValid()) {
            removeAdapterHandle(adapterHandle);
            if (!hostGuard)
                return;
        }
        // Drop any devices keyed under this adapter's path even if BlueZ omits per-device removals.
        removeDevicesUnder(path);
        if (!hostGuard)
            return;
    }
    if (interfaces.contains(QLatin1String(kBatteryIface))) {
        const BluetoothDeviceHandle devHandle = store.findDeviceByPath(path);
        if (devHandle.isValid()) {
            applyDeviceBattery(devHandle, {});
            if (!hostGuard)
                return;
        }
    }
    if (interfaces.contains(QLatin1String(kDeviceIface))) {
        const BluetoothDeviceHandle devHandle = store.findDeviceByPath(path);
        if (devHandle.isValid())
            removeDeviceHandle(devHandle);
    }
}

void BluetoothHost::Private::addAdapter(const QString& path, const QVariantMap& properties)
{
    const BluetoothAdapterHandle handle = store.addAdapter(path, properties);
    if (!handle.isValid())
        return;

    if (handle.index >= adapterFacades.size())
        adapterFacades.resize(handle.index + 1, nullptr);

    const QPointer<BluetoothHost> hostGuard(owner);
    dispatchModelsImpl(owner, adapterModels, [handle](BluetoothAdapterModel* model) {
        model->onHandleAdded(handle);
    });
    if (!hostGuard)
        return;

    static const QMetaMethod kAdapterAddedSignal = QMetaMethod::fromSignal(&BluetoothHost::adapterAdded);
    if (owner->isSignalConnected(kAdapterAddedSignal) && store.isAlive(handle)) {
        if (BluetoothAdapter* facade = ensureAdapterFacade(handle)) {
            Q_EMIT owner->adapterAdded(facade);
            if (!hostGuard)
                return;
        }
    }
    Q_EMIT owner->adapterCountChanged();
}

void BluetoothHost::Private::removeAdapterHandle(BluetoothAdapterHandle handle)
{
    if (!store.isAlive(handle))
        return;

    const uint32_t row = store.rowOf(handle);
    BluetoothAdapter* rawFacade = adapterFacadeFor(handle);
    static const QMetaMethod kAdapterRemovedSignal = QMetaMethod::fromSignal(&BluetoothHost::adapterRemoved);
    if (!rawFacade && owner->isSignalConnected(kAdapterRemovedSignal))
        rawFacade = ensureAdapterFacade(handle);

    if (rawFacade) {
        adapterFacades[handle.index] = nullptr;
        rawFacade->detachWithSnapshot(store, handle);
    }
    QPointer<BluetoothAdapter> facadeGuard(rawFacade);

    RemovingAdapterEntry removingEntry;
    bool hasRemovingEntry = false;
    if (!adapterModels.empty()) {
        const uint32_t dense = store.resolveAdapterDense(handle);
        if (dense != BluetoothAdapterHandle::kInvalidIndex) {
            removingEntry.handle = handle;
            removingEntry.cold = store.adapterColdAtDense(dense);
            removingEntry.flags = store.adapterFlagsAtDense(dense);
            removingEntry.facade = facadeGuard;
            hasRemovingEntry = true;
        }
    }

    store.removeAdapter(handle);

    const QPointer<BluetoothHost> hostGuard(owner);
    if (hasRemovingEntry) {
        removingEntry.prev = removingAdapterHead;
        removingAdapterHead = &removingEntry;
        dispatchModelsImpl(owner, adapterModels, [handle, row](BluetoothAdapterModel* model) {
            model->onHandleRemoved(handle, row);
        });
        if (!hostGuard)
            return;
        removingAdapterHead = removingEntry.prev;
        if (!facadeGuard && removingEntry.facade)
            facadeGuard = removingEntry.facade;
    }

    if (facadeGuard) {
        Q_EMIT owner->adapterRemoved(facadeGuard.data());
        if (!hostGuard)
            return;
    }
    Q_EMIT owner->adapterCountChanged();
    if (facadeGuard)
        facadeGuard->deleteLater();
}

bool BluetoothHost::Private::addDevice(const QString& path, const QVariantMap& properties,
                                       const QVariantMap* initialBattery)
{
    const BluetoothDeviceHandle handle = store.addDevice(path, properties);
    if (!handle.isValid())
        return false;

    if (initialBattery)
        Q_UNUSED(store.applyDeviceBattery(handle, *initialBattery));

    if (handle.index >= deviceFacades.size())
        deviceFacades.resize(handle.index + 1, nullptr);

    const QPointer<BluetoothHost> hostGuard(owner);
    dispatchModelsImpl(owner, deviceModels, [handle](BluetoothDeviceModel* model) {
        model->onHandleAdded(handle);
    });
    if (!hostGuard)
        return true;

    static const QMetaMethod kDeviceAddedSignal = QMetaMethod::fromSignal(&BluetoothHost::deviceAdded);
    if (owner->isSignalConnected(kDeviceAddedSignal) && store.isAlive(handle)) {
        if (BluetoothDevice* facade = ensureDeviceFacade(handle)) {
            Q_EMIT owner->deviceAdded(facade);
            if (!hostGuard)
                return true;
        }
    }
    Q_EMIT owner->deviceCountChanged();
    return true;
}

void BluetoothHost::Private::removeDeviceHandle(BluetoothDeviceHandle handle)
{
    if (!store.isAlive(handle))
        return;

    const uint32_t row = store.rowOf(handle);
    BluetoothDevice* rawFacade = deviceFacadeFor(handle);
    static const QMetaMethod kDeviceRemovedSignal = QMetaMethod::fromSignal(&BluetoothHost::deviceRemoved);
    if (!rawFacade && owner->isSignalConnected(kDeviceRemovedSignal))
        rawFacade = ensureDeviceFacade(handle);

    if (rawFacade) {
        deviceFacades[handle.index] = nullptr;
        rawFacade->detachWithSnapshot(store, handle);
    }
    QPointer<BluetoothDevice> facadeGuard(rawFacade);

    RemovingDeviceEntry removingEntry;
    bool hasRemovingEntry = false;
    if (!deviceModels.empty()) {
        const uint32_t dense = store.resolveDeviceDense(handle);
        if (dense != BluetoothDeviceHandle::kInvalidIndex) {
            removingEntry.handle = handle;
            removingEntry.cold = store.deviceColdAtDense(dense);
            removingEntry.flags = store.deviceFlagsAtDense(dense);
            removingEntry.rssi = store.deviceRssiAtDense(dense);
            removingEntry.batteryPercentage = store.deviceBatteryAtDense(dense);
            removingEntry.facade = facadeGuard;
            hasRemovingEntry = true;
        }
    }

    store.removeDevice(handle);

    const QPointer<BluetoothHost> hostGuard(owner);
    if (hasRemovingEntry) {
        removingEntry.prev = removingDeviceHead;
        removingDeviceHead = &removingEntry;
        dispatchModelsImpl(owner, deviceModels, [handle, row](BluetoothDeviceModel* model) {
            model->onHandleRemoved(handle, row);
        });
        if (!hostGuard)
            return;
        removingDeviceHead = removingEntry.prev;
        if (!facadeGuard && removingEntry.facade)
            facadeGuard = removingEntry.facade;
    }

    if (facadeGuard) {
        Q_EMIT owner->deviceRemoved(facadeGuard.data());
        if (!hostGuard)
            return;
    }
    Q_EMIT owner->deviceCountChanged();
    if (facadeGuard)
        facadeGuard->deleteLater();
}

void BluetoothHost::Private::removeDevicesUnder(const QString& adapterPath)
{
    alignas(BluetoothDeviceHandle) std::array<std::byte, 64 * sizeof(BluetoothDeviceHandle)> stackBuf{};
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<BluetoothDeviceHandle> victims(&arena);
    store.collectDevicesUnderAdapterPath(adapterPath, victims);

    const QPointer<BluetoothHost> hostGuard(owner);
    for (const BluetoothDeviceHandle handle : victims) {
        if (!hostGuard)
            return;
        if (store.isAlive(handle))
            removeDeviceHandle(handle);
    }
}

void BluetoothHost::Private::dispatchAdapterChanges(BluetoothAdapterHandle handle, BluetoothAdapterChangeFlags changes)
{
    if (changes == AdapterChangeNone)
        return;

    const QPointer<BluetoothHost> hostGuard(owner);
    if (BluetoothAdapter* facade = adapterFacadeFor(handle)) {
        facade->emitChanges(changes);
        if (!hostGuard)
            return;
    }

    if (store.isAlive(handle)) {
        const uint32_t rowHint = store.rowOf(handle);
        dispatchModelsImpl(owner, adapterModels, [handle, rowHint, changes](BluetoothAdapterModel* model) {
            model->onHandleChanged(handle, rowHint, changes);
        });
    }
}

void BluetoothHost::Private::dispatchDeviceChanges(BluetoothDeviceHandle handle, BluetoothDeviceChangeFlags changes)
{
    if (changes == DeviceChangeNone)
        return;

    const QPointer<BluetoothHost> hostGuard(owner);
    if (BluetoothDevice* facade = deviceFacadeFor(handle)) {
        facade->emitChanges(changes);
        if (!hostGuard)
            return;
    }

    constexpr BluetoothDeviceChangeFlags kModelRolesMask =
        static_cast<BluetoothDeviceChangeFlags>(~static_cast<uint16_t>(DeviceChangeBatteryPercentage));
    if ((changes & kModelRolesMask) != 0 && store.isAlive(handle)) {
        const uint32_t rowHint = store.rowOf(handle);
        dispatchModelsImpl(owner, deviceModels, [handle, rowHint, changes](BluetoothDeviceModel* model) {
            model->onHandleChanged(handle, rowHint, changes);
        });
    }
}

void BluetoothHost::Private::requestAdapterAll(BluetoothAdapterHandle handle, const QString& path)
{
    if (!busConnected)
        return;
    PhosphorDBus::Client client(bus, service, path, &lcBluetoothAdapter());
    auto* watcher = new QDBusPendingCallWatcher(
        client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kAdapterIface)}), owner);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle, path](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            if (!store.isAlive(handle))
                return;
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcBluetoothAdapter) << "GetAll failed for" << path << ":" << reply.error().message();
                return;
            }
            const BluetoothAdapterChangeFlags changes = store.applyAdapterProperties(handle, reply.value());
            dispatchAdapterChanges(handle, changes);
        });
}

void BluetoothHost::Private::requestDeviceAll(BluetoothDeviceHandle handle, const QString& path)
{
    if (!busConnected)
        return;
    PhosphorDBus::Client client(bus, service, path, &lcBluetoothDevice());
    auto* watcher = new QDBusPendingCallWatcher(
        client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kDeviceIface)}), owner);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle, path](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            if (!store.isAlive(handle))
                return;
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcBluetoothDevice) << "GetAll failed for" << path << ":" << reply.error().message();
                return;
            }
            const BluetoothDeviceChangeFlags changes = store.applyDeviceProperties(handle, reply.value());
            dispatchDeviceChanges(handle, changes);
        });
}

void BluetoothHost::Private::applyAdapterPropertiesChanged(BluetoothAdapterHandle handle, const QVariantMap& changed,
                                                           const QStringList& invalidated)
{
    const BluetoothAdapterCold* cold = store.adapterCold(handle);
    if (!cold)
        return;
    const QString path = cold->dbusPath;

    const BluetoothAdapterChangeFlags changes = store.applyAdapterProperties(handle, changed);
    if (!invalidated.isEmpty())
        requestAdapterAll(handle, path);
    dispatchAdapterChanges(handle, changes);
}

void BluetoothHost::Private::applyDevicePropertiesChanged(BluetoothDeviceHandle handle, const QString& interfaceName,
                                                          const QVariantMap& changed, const QStringList& invalidated)
{
    if (interfaceName == QLatin1String(kBatteryIface)) {
        if (changed.contains(QStringLiteral("Percentage")) || invalidated.contains(QStringLiteral("Percentage")))
            applyDeviceBattery(handle, changed);
        return;
    }
    if (interfaceName != QLatin1String(kDeviceIface))
        return;

    const BluetoothDeviceCold* cold = store.deviceCold(handle);
    if (!cold)
        return;
    const QString path = cold->dbusPath;

    BluetoothDeviceChangeFlags changes = store.applyDeviceProperties(handle, changed);
    if (!invalidated.isEmpty()) {
        changes |= store.clearInvalidatedDeviceProperties(handle, invalidated);
        const bool onlyRssi = invalidated.size() == 1 && invalidated.contains(QLatin1String("RSSI"));
        if (!onlyRssi)
            requestDeviceAll(handle, path);
    }
    dispatchDeviceChanges(handle, changes);
}

void BluetoothHost::Private::applyDeviceBattery(BluetoothDeviceHandle handle, const QVariantMap& properties)
{
    if (store.applyDeviceBattery(handle, properties))
        dispatchDeviceChanges(handle, DeviceChangeBatteryPercentage);
}

void BluetoothHost::Private::observe()
{
    delete objectManager;
    objectManager = new PhosphorDBus::ObjectManager(bus, service, QLatin1String(kRootPath), owner, &lcBluetoothHost());
    QObject::connect(objectManager, &PhosphorDBus::ObjectManager::interfacesAdded, owner,
                     [this](const QString& path, const PhosphorDBus::InterfaceMap& interfaces) {
                         handleInterfacesAdded(path, interfaces);
                     });
    QObject::connect(objectManager, &PhosphorDBus::ObjectManager::interfacesRemoved, owner,
                     [this](const QString& path, const QStringList& interfaces) {
                         handleInterfacesRemoved(path, interfaces);
                     });
}

void BluetoothHost::Private::registerAgent()
{
    static QHash<QString, std::weak_ptr<BluetoothAgent>> agents;
    const auto key = bus.name() + QLatin1Char(':') + service;
    agent = agents.value(key).lock();
    if (agent)
        return;
    auto connection = bus;
    const auto destination = service;
    auto exported = std::make_shared<bool>(false);
    agent = std::shared_ptr<BluetoothAgent>(
        new BluetoothAgent, [connection, destination, exported](BluetoothAgent* instance) mutable {
            if (!*exported) {
                delete instance;
                return;
            }
            auto message =
                QDBusMessage::createMethodCall(destination, QLatin1String(kManagerPath),
                                               QLatin1String(kAgentManagerIface), QStringLiteral("UnregisterAgent"));
            message << QVariant::fromValue(QDBusObjectPath(BluetoothAgent::agentPath()));
            connection.asyncCall(message);
            connection.unregisterObject(BluetoothAgent::agentPath());
            delete instance;
        });
    if (!bus.registerObject(BluetoothAgent::agentPath(), agent.get(), QDBusConnection::ExportAllSlots)) {
        qCWarning(lcBluetoothHost) << "Failed to export the pairing agent.";
        agent.reset();
        return;
    }
    *exported = true;
    agents.insert(key, agent);
    auto* current = agent.get();
    const auto generation = std::make_shared<quint64>(0);
    const auto registerCurrent = [connection, destination, current, generation] {
        const auto requestGeneration = ++*generation;
        current->setAvailable(false);
        auto* watcher = new QDBusPendingCallWatcher(
            PhosphorDBus::Client(connection, destination, QLatin1String(kManagerPath), &lcBluetoothHost())
                .asyncCall(QLatin1String(kAgentManagerIface), QStringLiteral("RegisterAgent"),
                           {QVariant::fromValue(QDBusObjectPath(BluetoothAgent::agentPath())),
                            QString::fromLatin1(kAgentCapability)}),
            current);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, current,
                         [current, generation, requestGeneration](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (requestGeneration != *generation)
                                 return;
                             const QDBusPendingReply<> reply = *call;
                             current->setAvailable(!reply.isError()
                                                   || reply.error().name()
                                                       == QLatin1String("org.bluez.Error.AlreadyExists"));
                         });
    };
    auto* watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, current);
    QObject::connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, current,
                     [current, registerCurrent, generation](const QString&, const QString&, const QString& newOwner) {
                         ++*generation;
                         current->Cancel();
                         current->setAvailable(false);
                         if (!newOwner.isEmpty())
                             registerCurrent();
                     });
    registerCurrent();
}

void BluetoothHost::Private::detachAllFacades()
{
    for (BluetoothAdapter*& facade : adapterFacades) {
        if (facade) {
            facade->detachFromHost();
            facade = nullptr;
        }
    }
    for (BluetoothDevice*& facade : deviceFacades) {
        if (facade) {
            facade->detachFromHost();
            facade = nullptr;
        }
    }
}

void BluetoothHost::Private::notifyHostDestroyed()
{
    dispatchModelsImpl(owner, adapterModels, [](BluetoothAdapterModel* model) {
        model->onHostDestroyed();
    });
    adapterModels.clear();

    dispatchModelsImpl(owner, deviceModels, [](BluetoothDeviceModel* model) {
        model->onHostDestroyed();
    });
    deviceModels.clear();
}

BluetoothHost::BluetoothHost(QObject* parent)
    : BluetoothHost(QDBusConnection::systemBus(), QLatin1String(kDefaultBluezService), parent)
{
}

BluetoothHost::BluetoothHost(QDBusConnection connection, QString service, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection)))
{
    d->owner = this;
    d->service = std::move(service);

    if (!d->bus.isConnected()) {
        qCWarning(lcBluetoothHost) << "Bus is unavailable. BluetoothHost stays inert for" << d->service;
        return;
    }
    d->busConnected = true;

    const bool propsOk =
        d->bus.connect(d->service, QString(), QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"), this,
                       SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
    if (!propsOk) {
        qCWarning(lcBluetoothHost) << "PropertiesChanged subscription failed for" << d->service;
    }

    d->registerAgent();
    d->observe();
    auto* watcher = new QDBusServiceWatcher(d->service, d->bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& newOwner) {
                delete d->objectManager;
                d->objectManager = nullptr;
                const QPointer<BluetoothHost> hostGuard(this);
                while (hostGuard && d->store.deviceCount() > 0)
                    d->removeDeviceHandle(d->store.deviceAtRow(0));
                while (hostGuard && d->store.adapterCount() > 0)
                    d->removeAdapterHandle(d->store.adapterAtRow(0));
                if (hostGuard && !newOwner.isEmpty())
                    d->observe();
            });
}

BluetoothHost::~BluetoothHost()
{
    delete d->objectManager;
    d->objectManager = nullptr;
    d->notifyHostDestroyed();
    d->detachAllFacades();
}

void BluetoothHost::_q_onPropertiesChanged(const QString& interfaceName, const QVariantMap& changed,
                                           const QStringList& invalidated, const QDBusMessage& msg)
{
    const QString path = msg.path();
    if (path.isEmpty())
        return;

    if (interfaceName == QLatin1String(kAdapterIface)) {
        const BluetoothAdapterHandle handle = d->store.findAdapterByPath(path);
        if (handle.isValid())
            d->applyAdapterPropertiesChanged(handle, changed, invalidated);
    } else if (interfaceName == QLatin1String(kDeviceIface) || interfaceName == QLatin1String(kBatteryIface)) {
        const BluetoothDeviceHandle handle = d->store.findDeviceByPath(path);
        if (handle.isValid())
            d->applyDevicePropertiesChanged(handle, interfaceName, changed, invalidated);
    }
}

QList<BluetoothAdapter*> BluetoothHost::adapters() const
{
    const auto& order = d->store.orderedAdapters();
    QList<BluetoothAdapter*> result;
    result.reserve(static_cast<qsizetype>(order.size()));
    for (const BluetoothAdapterHandle handle : order) {
        if (BluetoothAdapter* facade = d->ensureAdapterFacade(handle))
            result.append(facade);
    }
    return result;
}

QList<BluetoothDevice*> BluetoothHost::devices() const
{
    const auto& order = d->store.orderedDevices();
    QList<BluetoothDevice*> result;
    result.reserve(static_cast<qsizetype>(order.size()));
    for (const BluetoothDeviceHandle handle : order) {
        if (BluetoothDevice* facade = d->ensureDeviceFacade(handle))
            result.append(facade);
    }
    return result;
}

int BluetoothHost::adapterCount() const
{
    return static_cast<int>(d->store.adapterCount());
}

int BluetoothHost::deviceCount() const
{
    return static_cast<int>(d->store.deviceCount());
}

const BluetoothStore& BluetoothHost::store() const noexcept
{
    return d->store;
}

BluetoothAgent* BluetoothHost::agent() const
{
    return d->agent.get();
}

BluetoothAdapter* BluetoothHost::adapterAt(int index) const
{
    if (index < 0 || static_cast<uint32_t>(index) >= d->store.adapterCount())
        return nullptr;
    const BluetoothAdapterHandle handle = d->store.adapterAtRow(static_cast<uint32_t>(index));
    return d->ensureAdapterFacade(handle);
}

BluetoothDevice* BluetoothHost::deviceAt(int index) const
{
    if (index < 0 || static_cast<uint32_t>(index) >= d->store.deviceCount())
        return nullptr;
    const BluetoothDeviceHandle handle = d->store.deviceAtRow(static_cast<uint32_t>(index));
    return d->ensureDeviceFacade(handle);
}

void BluetoothHost::refresh()
{
    if (d->busConnected)
        d->observe();
}

} // namespace PhosphorServiceBluetooth
