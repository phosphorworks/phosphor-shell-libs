// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "bluetoothhost_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QPointer>

Q_LOGGING_CATEGORY(lcBluetoothDevice, "phosphor.service.bluetooth.device")

namespace PhosphorServiceBluetooth {

namespace {

struct DetachedDeviceSnapshot
{
    BluetoothDeviceCold cold;
    uint8_t flags = DeviceFlagNone;
    int rssi = 0;
    int batteryPercentage = -1;
};

struct StandaloneDeviceState
{
    BluetoothStore store;
    BluetoothDeviceHandle handle;
    QDBusConnection bus;
    bool busConnected = false;

    explicit StandaloneDeviceState(QDBusConnection connection)
        : bus(std::move(connection))
        , busConnected(bus.isConnected())
    {
    }
};

} // namespace

class BluetoothDevice::Private
{
public:
    BluetoothDevice* owner = nullptr;
    BluetoothHost::Private* host = nullptr;
    BluetoothDeviceHandle handle;
    QString path;
    std::unique_ptr<StandaloneDeviceState> standalone;
    std::unique_ptr<DetachedDeviceSnapshot> detached;

    [[nodiscard]] const BluetoothStore* activeStore(BluetoothDeviceHandle& outHandle) const noexcept
    {
        if (host && handle.isValid()) {
            outHandle = handle;
            return &host->store;
        }
        if (standalone && standalone->handle.isValid()) {
            outHandle = standalone->handle;
            return &standalone->store;
        }
        outHandle = {};
        return nullptr;
    }

    [[nodiscard]] bool activeBusAndService(QDBusConnection*& outBus, QString& outService) noexcept
    {
        if (host && handle.isValid()) {
            if (!host->busConnected)
                return false;
            outBus = &host->bus;
            outService = host->service;
            return true;
        }
        if (standalone && standalone->handle.isValid() && standalone->busConnected) {
            outBus = &standalone->bus;
            outService = QStringLiteral("org.bluez");
            return true;
        }
        return false;
    }

    void requestStandaloneAll()
    {
        if (!standalone || !standalone->busConnected || !standalone->handle.isValid())
            return;
        PhosphorDBus::Client client(standalone->bus, QLatin1String(kDefaultBluezService), path, &lcBluetoothDevice());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kDeviceIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            if (!standalone)
                return;
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcBluetoothDevice) << "GetAll failed for" << path << ":" << reply.error().message();
                return;
            }
            const BluetoothDeviceChangeFlags changes =
                standalone->store.applyDeviceProperties(standalone->handle, reply.value());
            owner->emitChanges(changes);
        });
    }

    void operation(const QString& iface, const QString& method, const QVariantList& arguments, const QString& name)
    {
        QDBusConnection* bus = nullptr;
        QString service;
        if (!activeBusAndService(bus, service)) {
            Q_EMIT owner->operationFinished(name, QStringLiteral("org.freedesktop.DBus.Error.Disconnected"));
            return;
        }
        auto* watcher = new QDBusPendingCallWatcher(
            PhosphorDBus::Client(*bus, service, path, &lcBluetoothDevice()).asyncCall(iface, method, arguments), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, name](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<> reply = *call;
                             Q_EMIT owner->operationFinished(name, reply.isError() ? reply.error().name() : QString{});
                         });
    }

    void setDeviceProperty(const QString& property, const QVariant& value)
    {
        operation(QLatin1String(kPropsIface), QStringLiteral("Set"),
                  {QString::fromLatin1(kDeviceIface), property, QVariant::fromValue(QDBusVariant(value))}, property);
    }

    void callDeviceMethod(const QString& method)
    {
        operation(QLatin1String(kDeviceIface), method, {}, method);
    }
};

BluetoothDevice::BluetoothDevice(BluetoothHost* host, BluetoothDeviceHandle handle, const QString& dbusPath,
                                 QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->host = host ? host->d.get() : nullptr;
    d->handle = handle;
    d->path = dbusPath;
}

BluetoothDevice::BluetoothDevice(QDBusConnection connection, const QString& dbusPath,
                                 const QVariantMap& initialProperties, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->path = dbusPath;
    d->standalone = std::make_unique<StandaloneDeviceState>(std::move(connection));
    d->standalone->store.reserveDevices(1);
    d->standalone->handle = d->standalone->store.addDevice(dbusPath, initialProperties);

    if (!d->standalone->busConnected) {
        qCWarning(lcBluetoothDevice) << "Bus is unavailable. Device stays inert:" << dbusPath;
        return;
    }
    if (!d->standalone->handle.isValid())
        return;

    const bool ok = d->standalone->bus.connect(QLatin1String(kDefaultBluezService), dbusPath,
                                               QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"), this,
                                               SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (!ok)
        qCWarning(lcBluetoothDevice) << "PropertiesChanged subscription failed for" << dbusPath;
}

BluetoothDevice::~BluetoothDevice()
{
    if (d->host && d->handle.isValid())
        d->host->clearDeviceFacadeSlot(d->handle, this);
}

void BluetoothDevice::detachWithSnapshot(const BluetoothStore& store, BluetoothDeviceHandle handle)
{
    const uint32_t dense = store.resolveDeviceDense(handle);
    if (dense != BluetoothDeviceHandle::kInvalidIndex) {
        attachDetachedSnapshot(store.deviceColdAtDense(dense), store.deviceFlagsAtDense(dense),
                               store.deviceRssiAtDense(dense), store.deviceBatteryAtDense(dense));
    }
    d->host = nullptr;
    d->handle = {};
}

void BluetoothDevice::attachDetachedSnapshot(const BluetoothDeviceCold& cold, uint8_t flags, int rssi,
                                             int batteryPercentage)
{
    auto snap = std::make_unique<DetachedDeviceSnapshot>();
    snap->cold = cold;
    snap->flags = flags;
    snap->rssi = rssi;
    snap->batteryPercentage = batteryPercentage;
    d->detached = std::move(snap);
}

void BluetoothDevice::detachFromHost() noexcept
{
    d->host = nullptr;
    d->handle = {};
}

void BluetoothDevice::emitChanges(BluetoothDeviceChangeFlags changes)
{
    if (changes == DeviceChangeNone)
        return;
    // Fast path for the most frequent discovery update (RSSI-only).
    if (changes == DeviceChangeRssi) {
        Q_EMIT rssiChanged();
        return;
    }

    const QPointer<BluetoothDevice> guard(this);
    if ((changes & DeviceChangeAddress) != 0) {
        Q_EMIT addressChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeName) != 0) {
        Q_EMIT nameChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeAlias) != 0) {
        Q_EMIT aliasChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeIcon) != 0) {
        Q_EMIT iconChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangePaired) != 0) {
        Q_EMIT pairedChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeTrusted) != 0) {
        Q_EMIT trustedChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeBlocked) != 0) {
        Q_EMIT blockedChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeConnected) != 0) {
        Q_EMIT connectedChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeRssi) != 0) {
        Q_EMIT rssiChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeBatteryPercentage) != 0) {
        Q_EMIT batteryPercentageChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeAdapter) != 0) {
        Q_EMIT adapterChanged();
        if (!guard)
            return;
    }
    if ((changes & DeviceChangeUuids) != 0) {
        Q_EMIT uuidsChanged();
    }
}

QString BluetoothDevice::dbusPath() const
{
    return d->path;
}

QString BluetoothDevice::address() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->address;
    }
    return d->detached ? d->detached->cold.address : QString();
}

QString BluetoothDevice::name() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->name;
    }
    return d->detached ? d->detached->cold.name : QString();
}

QString BluetoothDevice::alias() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->alias;
    }
    return d->detached ? d->detached->cold.alias : QString();
}

QString BluetoothDevice::icon() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->icon;
    }
    return d->detached ? d->detached->cold.icon : QString();
}

bool BluetoothDevice::paired() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->deviceFlags(h))
            return (*f & DeviceFlagPaired) != 0;
    }
    return d->detached ? (d->detached->flags & DeviceFlagPaired) != 0 : false;
}

bool BluetoothDevice::trusted() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->deviceFlags(h))
            return (*f & DeviceFlagTrusted) != 0;
    }
    return d->detached ? (d->detached->flags & DeviceFlagTrusted) != 0 : false;
}

bool BluetoothDevice::blocked() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->deviceFlags(h))
            return (*f & DeviceFlagBlocked) != 0;
    }
    return d->detached ? (d->detached->flags & DeviceFlagBlocked) != 0 : false;
}

bool BluetoothDevice::connected() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->deviceFlags(h))
            return (*f & DeviceFlagConnected) != 0;
    }
    return d->detached ? (d->detached->flags & DeviceFlagConnected) != 0 : false;
}

int BluetoothDevice::rssi() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto r = store->deviceRssi(h))
            return *r;
    }
    return d->detached ? d->detached->rssi : 0;
}

int BluetoothDevice::batteryPercentage() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto b = store->deviceBatteryPercentage(h))
            return *b;
    }
    return d->detached ? d->detached->batteryPercentage : -1;
}

void BluetoothDevice::applyBattery(const QVariantMap& properties)
{
    if (d->host && d->handle.isValid()) {
        d->host->applyDeviceBattery(d->handle, properties);
        return;
    }
    if (d->standalone && d->standalone->handle.isValid()) {
        if (d->standalone->store.applyDeviceBattery(d->standalone->handle, properties))
            emitChanges(DeviceChangeBatteryPercentage);
    }
}

QString BluetoothDevice::adapter() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->adapterPath;
    }
    return d->detached ? d->detached->cold.adapterPath : QString();
}

QStringList BluetoothDevice::uuids() const
{
    BluetoothDeviceHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothDeviceCold* c = store->deviceCold(h))
            return c->uuids;
    }
    return d->detached ? d->detached->cold.uuids : QStringList();
}

void BluetoothDevice::connectDevice()
{
    d->callDeviceMethod(QStringLiteral("Connect"));
}

void BluetoothDevice::disconnectDevice()
{
    d->callDeviceMethod(QStringLiteral("Disconnect"));
}

void BluetoothDevice::setTrusted(bool trusted)
{
    d->setDeviceProperty(QStringLiteral("Trusted"), trusted);
}

void BluetoothDevice::setBlocked(bool blocked)
{
    d->setDeviceProperty(QStringLiteral("Blocked"), blocked);
}

void BluetoothDevice::pair()
{
    d->callDeviceMethod(QStringLiteral("Pair"));
}

void BluetoothDevice::cancelPairing()
{
    d->callDeviceMethod(QStringLiteral("CancelPairing"));
}

void BluetoothDevice::_q_onPropertiesChanged(const QString& interfaceName, const QVariantMap& changed,
                                             const QStringList& invalidated)
{
    if (d->host && d->handle.isValid()) {
        d->host->applyDevicePropertiesChanged(d->handle, interfaceName, changed, invalidated);
        return;
    }
    if (!d->standalone || !d->standalone->handle.isValid())
        return;

    if (interfaceName == QLatin1String(kBatteryIface)) {
        if (changed.contains(QStringLiteral("Percentage")) || invalidated.contains(QStringLiteral("Percentage")))
            applyBattery(changed);
        return;
    }
    if (interfaceName != QLatin1String(kDeviceIface))
        return;

    BluetoothDeviceChangeFlags changes = d->standalone->store.applyDeviceProperties(d->standalone->handle, changed);
    if (!invalidated.isEmpty()) {
        changes |= d->standalone->store.clearInvalidatedDeviceProperties(d->standalone->handle, invalidated);
        const bool onlyRssi = invalidated.size() == 1 && invalidated.contains(QLatin1String("RSSI"));
        if (!onlyRssi)
            d->requestStandaloneAll();
    }
    emitChanges(changes);
}

} // namespace PhosphorServiceBluetooth
