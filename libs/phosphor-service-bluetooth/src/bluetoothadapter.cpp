// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "bluetoothhost_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QPointer>

Q_LOGGING_CATEGORY(lcBluetoothAdapter, "phosphor.service.bluetooth.adapter")

namespace PhosphorServiceBluetooth {

namespace {

struct DetachedAdapterSnapshot
{
    BluetoothAdapterCold cold;
    uint8_t flags = AdapterFlagNone;
};

struct StandaloneAdapterState
{
    BluetoothStore store;
    BluetoothAdapterHandle handle;
    QDBusConnection bus;
    bool busConnected = false;

    explicit StandaloneAdapterState(QDBusConnection connection)
        : bus(std::move(connection))
        , busConnected(bus.isConnected())
    {
    }
};

} // namespace

class BluetoothAdapter::Private
{
public:
    BluetoothAdapter* owner = nullptr;
    BluetoothHost::Private* host = nullptr;
    BluetoothAdapterHandle handle;
    QString path;
    std::unique_ptr<StandaloneAdapterState> standalone;
    std::unique_ptr<DetachedAdapterSnapshot> detached;

    [[nodiscard]] const BluetoothStore* activeStore(BluetoothAdapterHandle& outHandle) const noexcept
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

    [[nodiscard]] bool hasActiveBus() const noexcept
    {
        if (host && handle.isValid())
            return host->busConnected;
        return standalone && standalone->handle.isValid() && standalone->busConnected;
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
        PhosphorDBus::Client client(standalone->bus, QLatin1String(kDefaultBluezService), path, &lcBluetoothAdapter());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kAdapterIface)}),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            if (!standalone)
                return;
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcBluetoothAdapter) << "GetAll failed for" << path << ":" << reply.error().message();
                return;
            }
            const BluetoothAdapterChangeFlags changes =
                standalone->store.applyAdapterProperties(standalone->handle, reply.value());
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
            PhosphorDBus::Client(*bus, service, path, &lcBluetoothAdapter()).asyncCall(iface, method, arguments),
            owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, name](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<> reply = *call;
                             Q_EMIT owner->operationFinished(name, reply.isError() ? reply.error().name() : QString{});
                         });
    }

    void setAdapterProperty(const QString& property, const QVariant& value)
    {
        operation(QLatin1String(kPropsIface), QStringLiteral("Set"),
                  {QString::fromLatin1(kAdapterIface), property, QVariant::fromValue(QDBusVariant(value))}, property);
    }

    void callAdapterMethod(const QString& method)
    {
        operation(QLatin1String(kAdapterIface), method, {}, method);
    }
};

BluetoothAdapter::BluetoothAdapter(BluetoothHost* host, BluetoothAdapterHandle handle, const QString& dbusPath,
                                   QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->host = host ? host->d.get() : nullptr;
    d->handle = handle;
    d->path = dbusPath;
}

BluetoothAdapter::BluetoothAdapter(QDBusConnection connection, const QString& dbusPath,
                                   const QVariantMap& initialProperties, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->path = dbusPath;
    d->standalone = std::make_unique<StandaloneAdapterState>(std::move(connection));
    d->standalone->store.reserveAdapters(1);
    d->standalone->handle = d->standalone->store.addAdapter(dbusPath, initialProperties);

    if (!d->standalone->busConnected) {
        qCWarning(lcBluetoothAdapter) << "Bus is unavailable. Adapter stays inert:" << dbusPath;
        return;
    }
    if (!d->standalone->handle.isValid())
        return;

    const bool ok = d->standalone->bus.connect(QLatin1String(kDefaultBluezService), dbusPath,
                                               QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"), this,
                                               SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (!ok)
        qCWarning(lcBluetoothAdapter) << "PropertiesChanged subscription failed for" << dbusPath;
}

BluetoothAdapter::~BluetoothAdapter()
{
    if (d->host && d->handle.isValid())
        d->host->clearAdapterFacadeSlot(d->handle, this);
}

void BluetoothAdapter::detachWithSnapshot(const BluetoothStore& store, BluetoothAdapterHandle handle)
{
    const uint32_t dense = store.resolveAdapterDense(handle);
    if (dense != BluetoothAdapterHandle::kInvalidIndex)
        attachDetachedSnapshot(store.adapterColdAtDense(dense), store.adapterFlagsAtDense(dense));
    d->host = nullptr;
    d->handle = {};
}

void BluetoothAdapter::attachDetachedSnapshot(const BluetoothAdapterCold& cold, uint8_t flags)
{
    auto snap = std::make_unique<DetachedAdapterSnapshot>();
    snap->cold = cold;
    snap->flags = flags;
    d->detached = std::move(snap);
}

void BluetoothAdapter::detachFromHost() noexcept
{
    d->host = nullptr;
    d->handle = {};
}

void BluetoothAdapter::emitChanges(BluetoothAdapterChangeFlags changes)
{
    if (changes == AdapterChangeNone)
        return;
    const QPointer<BluetoothAdapter> guard(this);
    if ((changes & AdapterChangeAddress) != 0) {
        Q_EMIT addressChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangeName) != 0) {
        Q_EMIT nameChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangeAlias) != 0) {
        Q_EMIT aliasChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangePowered) != 0) {
        Q_EMIT poweredChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangeDiscoverable) != 0) {
        Q_EMIT discoverableChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangePairable) != 0) {
        Q_EMIT pairableChanged();
        if (!guard)
            return;
    }
    if ((changes & AdapterChangeDiscovering) != 0) {
        Q_EMIT discoveringChanged();
    }
}

QString BluetoothAdapter::dbusPath() const
{
    return d->path;
}

QString BluetoothAdapter::address() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothAdapterCold* c = store->adapterCold(h))
            return c->address;
    }
    return d->detached ? d->detached->cold.address : QString();
}

QString BluetoothAdapter::name() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothAdapterCold* c = store->adapterCold(h))
            return c->name;
    }
    return d->detached ? d->detached->cold.name : QString();
}

QString BluetoothAdapter::alias() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const BluetoothAdapterCold* c = store->adapterCold(h))
            return c->alias;
    }
    return d->detached ? d->detached->cold.alias : QString();
}

bool BluetoothAdapter::powered() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->adapterFlags(h))
            return (*f & AdapterFlagPowered) != 0;
    }
    return d->detached ? (d->detached->flags & AdapterFlagPowered) != 0 : false;
}

bool BluetoothAdapter::discoverable() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->adapterFlags(h))
            return (*f & AdapterFlagDiscoverable) != 0;
    }
    return d->detached ? (d->detached->flags & AdapterFlagDiscoverable) != 0 : false;
}

bool BluetoothAdapter::pairable() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->adapterFlags(h))
            return (*f & AdapterFlagPairable) != 0;
    }
    return d->detached ? (d->detached->flags & AdapterFlagPairable) != 0 : false;
}

bool BluetoothAdapter::discovering() const
{
    BluetoothAdapterHandle h;
    if (const BluetoothStore* store = d->activeStore(h)) {
        if (const auto f = store->adapterFlags(h))
            return (*f & AdapterFlagDiscovering) != 0;
    }
    return d->detached ? (d->detached->flags & AdapterFlagDiscovering) != 0 : false;
}

void BluetoothAdapter::setPowered(bool powered)
{
    d->setAdapterProperty(QStringLiteral("Powered"), powered);
}

void BluetoothAdapter::setDiscoverable(bool discoverable)
{
    d->setAdapterProperty(QStringLiteral("Discoverable"), discoverable);
}

void BluetoothAdapter::startDiscovery()
{
    d->callAdapterMethod(QStringLiteral("StartDiscovery"));
}

void BluetoothAdapter::stopDiscovery()
{
    d->callAdapterMethod(QStringLiteral("StopDiscovery"));
}

void BluetoothAdapter::removeDevice(const QString& devicePath)
{
    if (devicePath.isEmpty() || !d->hasActiveBus())
        return;
    d->operation(QLatin1String(kAdapterIface), QStringLiteral("RemoveDevice"),
                 {QVariant::fromValue(QDBusObjectPath(devicePath))}, QStringLiteral("RemoveDevice"));
}

void BluetoothAdapter::_q_onPropertiesChanged(const QString& interfaceName, const QVariantMap& changed,
                                              const QStringList& invalidated)
{
    if (interfaceName != QLatin1String(kAdapterIface))
        return;
    if (d->host && d->handle.isValid()) {
        d->host->applyAdapterPropertiesChanged(d->handle, changed, invalidated);
        return;
    }
    if (!d->standalone || !d->standalone->handle.isValid())
        return;

    const BluetoothAdapterChangeFlags changes =
        d->standalone->store.applyAdapterProperties(d->standalone->handle, changed);
    if (!invalidated.isEmpty())
        d->requestStandaloneAll();
    emitChanges(changes);
}

} // namespace PhosphorServiceBluetooth
