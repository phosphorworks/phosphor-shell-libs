// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerHost.h>

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerStore.h>

#include "upowerhost_p.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

Q_LOGGING_CATEGORY(lcUPowerHost, "phosphor.service.upower.host")

namespace {
constexpr auto kService = "org.freedesktop.UPower";
constexpr auto kPath = "/org/freedesktop/UPower";
constexpr auto kIface = "org.freedesktop.UPower";
constexpr auto kDeviceIface = "org.freedesktop.UPower.Device";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";

/// The reason of a failed call, or an empty text. An error on the bus can have no message, but it always has a name.
QString failureOf(const QDBusPendingCall& call)
{
    if (!call.isError()) {
        return {};
    }
    const QDBusError error = call.error();
    return error.message().isEmpty() ? error.name() : error.message();
}

class PropertiesSignalRelay : public QObject
{
    Q_OBJECT

public:
    using Callback = std::function<void(const QDBusMessage&)>;

    PropertiesSignalRelay(Callback callback, QObject* parent)
        : QObject(parent)
        , m_callback(std::move(callback))
    {
    }

public Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage& msg)
    {
        if (auto cb = m_callback) {
            cb(msg);
        }
    }

private:
    Callback m_callback;
};
} // namespace

namespace PhosphorServiceUPower {

class UPowerHost::Private
{
public:
    UPowerHost* owner = nullptr;
    QDBusConnection bus = QDBusConnection(QString());
    QString service = QLatin1String(kService);

    UPowerStore store;
    std::vector<QPointer<UPowerDevice>> slotFacades;
    std::vector<UPowerHostObserver*> observers;
    int internalDeviceAddedListeners = 0;
    int internalDeviceRemovedListeners = 0;
    bool tearingDown = false;

    bool available = false;
    bool pending = false;
    QString error;
    quint64 generation = 0;
    int remaining = 0;
    QSet<QString> removedDuringEnumeration;

    void teardown()
    {
        tearingDown = true;

        // Drain observers dynamically so sibling deletion or rebinding during
        // another observer's reset never dereferences freed memory.
        while (!observers.empty()) {
            UPowerHostObserver* obs = observers.front();
            observers.erase(observers.begin());
            if (internalDeviceAddedListeners > 0) {
                --internalDeviceAddedListeners;
            }
            if (internalDeviceRemovedListeners > 0) {
                --internalDeviceRemovedListeners;
            }
            obs->onHostDestroyed();
        }
        internalDeviceAddedListeners = 0;
        internalDeviceRemovedListeners = 0;

        for (const QPointer<UPowerDevice>& dev : slotFacades) {
            if (dev) {
                UPowerHostInternal::detachFacade(dev.data());
            }
        }
        slotFacades.clear();
    }

    UPowerDevice* ensureFacade(UPowerDeviceHandle handle)
    {
        if (!store.isValid(handle)) {
            return nullptr;
        }
        if (tearingDown) {
            // Do not create new children during teardown, but allow reading
            // already-materialized facades during modelAboutToBeReset().
            return existingFacade(handle);
        }
        if (handle.index >= slotFacades.size()) {
            slotFacades.resize(static_cast<std::size_t>(handle.index) + 1);
        }
        if (UPowerDevice* existing = slotFacades[handle.index].data()) {
            if (existing->handle() == handle) {
                return existing;
            }
            UPowerHostInternal::detachFacade(existing);
            slotFacades[handle.index].clear();
        }
        slotFacades[handle.index] = UPowerHostInternal::createHostFacade(owner, handle);
        return slotFacades[handle.index].data();
    }

    UPowerDevice* existingFacade(UPowerDeviceHandle handle) const
    {
        if (!handle.isValid() || handle.index >= slotFacades.size()) {
            return nullptr;
        }
        UPowerDevice* dev = slotFacades[handle.index].data();
        return (dev && dev->handle() == handle) ? dev : nullptr;
    }

    void setStatus(bool ready, bool loading, const QString& message = {})
    {
        if (available == ready && pending == loading && error == message) {
            return;
        }
        available = ready;
        pending = loading;
        error = message;
        Q_EMIT owner->availabilityChanged();
    }

    void setOnBattery(bool value)
    {
        if (!store.setOnBattery(value)) {
            return;
        }
        Q_EMIT owner->onBatteryChanged();
    }

    void clear()
    {
        QPointer<UPowerHost> selfGuard(owner);
        setDisplayDevice(QString());
        if (!selfGuard || tearingDown) {
            return;
        }
        while (store.listCount() > 0u) {
            const UPowerDeviceHandle h = store.listHandleAt(0u);
            const UPowerDeviceCold* c = store.cold(h);
            if (!c) {
                break;
            }
            const QString path = c->dbusPath;
            removeDevice(path);
            if (!selfGuard || tearingDown) {
                return;
            }
        }
        setOnBattery(false);
    }

    void completed(const QString& message)
    {
        if (!message.isEmpty()) {
            error = message;
        }
        if (--remaining == 0) {
            const auto failure = error;
            setStatus(failure.isEmpty(), false, failure);
        }
    }

    void requestOnBattery(QObject* receiver)
    {
        if (tearingDown || !bus.isConnected()) {
            return;
        }
        QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kPath), QLatin1String(kPropsIface),
                                                          QStringLiteral("Get"));
        msg << QLatin1String(kIface) << QStringLiteral("OnBattery");
        const auto revision = generation;
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 5000), receiver);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, receiver,
                         [this, revision](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (tearingDown || revision != generation) {
                                 return;
                             }
                             const QDBusPendingReply<QDBusVariant> reply = *call;
                             if (reply.isError()) {
                                 return;
                             }
                             setOnBattery(reply.value().variant().toBool());
                         });
    }

    /// @p done gets the reason of a failure, or an empty text. It does not run when a new refresh() started. With no
    /// connection, the call fails as each other call does.
    void requestDeviceAll(UPowerDeviceHandle handle, std::function<void(const QString&)> done = {})
    {
        const UPowerDeviceCold* c = tearingDown ? nullptr : store.cold(handle);
        if (!c) {
            return;
        }
        QDBusMessage msg =
            QDBusMessage::createMethodCall(service, c->dbusPath, QLatin1String(kPropsIface), QStringLiteral("GetAll"));
        msg << QLatin1String(kDeviceIface);
        const auto revision = generation;
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 5000), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, revision, handle, done = std::move(done)](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (tearingDown || revision != generation) {
                                 return;
                             }
                             const QDBusPendingReply<QVariantMap> reply = *call;
                             QPointer<UPowerHost> guard(owner);
                             const auto finish = [this, &guard, &done, &reply, revision] {
                                 if (done && guard && !tearingDown && revision == generation) {
                                     done(failureOf(reply));
                                 }
                             };
                             if (!store.isValid(handle)) {
                                 finish();
                                 return;
                             }
                             if (reply.isError()) {
                                 const UPowerDeviceCold* coldPtr = store.cold(handle);
                                 qCDebug(lcUPowerHost)
                                     << "GetAll failed for" << (coldPtr ? coldPtr->dbusPath : QString()) << ":"
                                     << reply.error().message();
                                 finish();
                                 return;
                             }
                             applyDevicePropsAndNotify(handle, reply.value());
                             finish();
                         });
    }

    void applyDevicePropsAndNotify(UPowerDeviceHandle handle, const QVariantMap& props)
    {
        if (tearingDown || !store.isValid(handle)) {
            return;
        }
        const UPowerDeviceChangeMask changes = store.applyDeviceProperties(handle, props);
        if (changes == UPowerDeviceChangeNone) {
            return;
        }
        QPointer<UPowerHost> selfGuard(owner);
        if ((changes & UPowerDeviceModelRolesMask) != 0u) {
            const auto observersCopy = observers;
            for (UPowerHostObserver* obs : observersCopy) {
                if (!selfGuard || tearingDown) {
                    return;
                }
                if (std::find(observers.begin(), observers.end(), obs) != observers.end()) {
                    obs->onStoreDeviceChanged(handle, changes);
                }
            }
            if (!selfGuard || tearingDown) {
                return;
            }
        }
        if (UPowerDevice* dev = existingFacade(handle)) {
            UPowerHostInternal::emitFacadeChanges(dev, changes);
        }
    }

    void setDisplayDevice(const QString& path)
    {
        if (!path.isEmpty() && !UPowerStore::isValidDevicePath(path)) {
            qCDebug(lcUPowerHost) << "Ignoring DisplayDevice with non-device path:" << path;
        }

        // Snapshot any materialized old display facade before store.setDisplayDevice()
        // destroys the old slot so the detached facade keeps its last readings.
        const UPowerDeviceHandle prevDisplay = store.displayDeviceHandle();
        QPointer<UPowerDevice> prevFacade(existingFacade(prevDisplay));
        UPowerDeviceHot prevHot{};
        UPowerDeviceCold prevCold{};
        bool hasPrevSnap = false;
        if (prevFacade) {
            if (const UPowerDeviceHot* h = store.hot(prevDisplay)) {
                prevHot = *h;
            }
            if (const UPowerDeviceCold* c = store.cold(prevDisplay)) {
                prevCold = *c;
            }
            hasPrevSnap = true;
        }

        UPowerDeviceHandle oldHandle{};
        bool oldDestroyed = false;
        if (!store.setDisplayDevice(path, &oldHandle, &oldDestroyed)) {
            return;
        }
        if (oldDestroyed && prevFacade) {
            UPowerHostInternal::detachFacade(prevFacade.data(), hasPrevSnap ? &prevHot : nullptr,
                                             hasPrevSnap ? &prevCold : nullptr);
            if (oldHandle.index < slotFacades.size() && slotFacades[oldHandle.index].data() == prevFacade.data()) {
                slotFacades[oldHandle.index].clear();
            }
            prevFacade->deleteLater();
        }
        if (store.displayDeviceHandle().isValid()) {
            // Until this answer, isPresent() is false for a battery that is there. So the host is not available yet. A
            // device that DeviceAdded gave before has no values yet too.
            ++remaining;
            requestDeviceAll(store.displayDeviceHandle(), [this](const QString& message) {
                completed(message);
            });
        }
        Q_EMIT owner->displayDeviceChanged();
    }

    void addDevice(const QString& path)
    {
        if (tearingDown) {
            return;
        }
        if (!UPowerStore::isValidDevicePath(path)) {
            qCDebug(lcUPowerHost) << "Ignoring add for non-device path:" << path;
            return;
        }
        bool createdSlot = false;
        const UPowerDeviceHandle handle = store.addListDevice(path, &createdSlot);
        if (!handle.isValid()) {
            qCDebug(lcUPowerHost) << "Device already known, ignoring duplicate add:" << path;
            return;
        }
        qCDebug(lcUPowerHost) << "Device added:" << path;
        if (createdSlot) {
            requestDeviceAll(handle);
        }

        QPointer<UPowerHost> selfGuard(owner);
        const auto observersCopy = observers;
        for (UPowerHostObserver* obs : observersCopy) {
            if (!selfGuard || tearingDown) {
                return;
            }
            if (std::find(observers.begin(), observers.end(), obs) != observers.end()) {
                obs->onStoreDeviceAdded(handle);
            }
        }
        if (!selfGuard || tearingDown) {
            return;
        }
        const int externalListeners =
            owner->receivers(SIGNAL(deviceAdded(PhosphorServiceUPower::UPowerDevice*))) - internalDeviceAddedListeners;
        if (externalListeners > 0) {
            if (UPowerDevice* dev = ensureFacade(handle)) {
                Q_EMIT owner->deviceAdded(dev);
                if (!selfGuard || tearingDown) {
                    return;
                }
            }
        }
        Q_EMIT owner->deviceCountChanged();
    }

    void removeDevice(const QString& path)
    {
        UPowerDeviceHandle removedHandle{};
        bool shouldDestroySlot = false;
        // Defer slot destruction until after observers finish rowsAboutToBeRemoved()
        // and any facade captures its final snapshot.
        if (!store.removeListDevice(path, &removedHandle, &shouldDestroySlot, /*deferSlotDestroy=*/true)) {
            return;
        }
        qCDebug(lcUPowerHost) << "Device removed:" << path;

        QPointer<UPowerHost> selfGuard(owner);
        const auto observersCopy = observers;
        for (UPowerHostObserver* obs : observersCopy) {
            if (!selfGuard || tearingDown) {
                return;
            }
            if (std::find(observers.begin(), observers.end(), obs) != observers.end()) {
                obs->onStoreDeviceRemoved(removedHandle);
            }
        }
        if (!selfGuard || tearingDown) {
            return;
        }

        // Look up or materialize any facade right before finalizeRemovedSlot()
        // so facades lazily created via DeviceRole inside rowsAboutToBeRemoved()
        // are also snapshotted, detached, and scheduled for deletion.
        QPointer<UPowerDevice> facade(existingFacade(removedHandle));
        const int externalRemoveListeners =
            owner->receivers(SIGNAL(deviceRemoved(PhosphorServiceUPower::UPowerDevice*)))
            - internalDeviceRemovedListeners;
        if (!facade && externalRemoveListeners > 0) {
            facade = ensureFacade(removedHandle);
        }

        UPowerDeviceHot hotSnap{};
        UPowerDeviceCold coldSnap{};
        bool hasSnap = false;
        if (facade && shouldDestroySlot) {
            if (const UPowerDeviceHot* h = store.hot(removedHandle)) {
                hotSnap = *h;
            }
            if (const UPowerDeviceCold* c = store.cold(removedHandle)) {
                coldSnap = *c;
            }
            hasSnap = true;
        }

        const bool destroyedSlot = shouldDestroySlot ? store.finalizeRemovedSlot(removedHandle) : false;
        if (destroyedSlot && facade) {
            UPowerHostInternal::detachFacade(facade.data(), hasSnap ? &hotSnap : nullptr,
                                             hasSnap ? &coldSnap : nullptr);
            if (removedHandle.index < slotFacades.size() && slotFacades[removedHandle.index].data() == facade.data()) {
                slotFacades[removedHandle.index].clear();
            }
        }

        if (facade) {
            Q_EMIT owner->deviceRemoved(facade.data());
            if (!selfGuard || tearingDown) {
                if (destroyedSlot && facade) {
                    facade->deleteLater();
                }
                return;
            }
        }
        Q_EMIT owner->deviceCountChanged();
        if (destroyedSlot && facade) {
            facade->deleteLater();
        }
    }

    void handleHostPropertiesChanged(const QString& iface, const QVariantMap& changed, const QStringList& invalidated)
    {
        if (tearingDown || iface != QLatin1String(kIface)) {
            return;
        }
        QPointer<UPowerHost> selfGuard(owner);
        if (const auto it = changed.constFind(QStringLiteral("OnBattery")); it != changed.constEnd()) {
            setOnBattery(it.value().toBool());
            if (!selfGuard || tearingDown) {
                return;
            }
        }
        if (invalidated.contains(QStringLiteral("OnBattery"))) {
            requestOnBattery(owner);
        }
    }

    void handleBusPropertiesChanged(const QDBusMessage& msg)
    {
        if (tearingDown) {
            return;
        }
        const QVariantList args = msg.arguments();
        if (args.size() < 3) {
            return;
        }
        const QString iface = args.at(0).toString();
        const QVariant& changedArg = args.at(1);
        const QVariantMap changed =
            changedArg.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(changedArg) : changedArg.toMap();
        const QStringList invalidated = args.at(2).toStringList();

        const QString objPath = msg.path();
        if (objPath == QLatin1String(kPath) && iface == QLatin1String(kIface)) {
            handleHostPropertiesChanged(iface, changed, invalidated);
            return;
        }
        if (iface == QLatin1String(kDeviceIface)) {
            const UPowerDeviceHandle handle = store.findByPath(objPath);
            if (!handle.isValid()) {
                return;
            }
            QPointer<UPowerHost> selfGuard(owner);
            applyDevicePropsAndNotify(handle, changed);
            if (selfGuard && !tearingDown && !invalidated.isEmpty() && store.isValid(handle)) {
                requestDeviceAll(handle);
            }
        }
    }
};

UPowerHost::UPowerHost(QObject* parent)
    : UPowerHost(QDBusConnection::systemBus(), QLatin1String(kService), parent)
{
}

UPowerHost::UPowerHost(const QDBusConnection& bus, const QString& service, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->bus = bus;
    d->service = service;

    // Single service-scoped PropertiesChanged subscription covering both the
    // UPower root object and all device objects under this service.
    auto* propsRelay = new PropertiesSignalRelay(
        [this](const QDBusMessage& msg) {
            d->handleBusPropertiesChanged(msg);
        },
        this);
    d->bus.connect(service, QString(), QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"), propsRelay,
                   SLOT(onPropertiesChanged(QDBusMessage)));
    d->bus.connect(service, QLatin1String(kPath), QLatin1String(kIface), QStringLiteral("DeviceAdded"), this,
                   SLOT(_q_onDeviceAdded(QDBusObjectPath)));
    d->bus.connect(service, QLatin1String(kPath), QLatin1String(kIface), QStringLiteral("DeviceRemoved"), this,
                   SLOT(_q_onDeviceRemoved(QDBusObjectPath)));

    auto* watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& ownerName) {
                if (d->tearingDown) {
                    return;
                }
                QPointer<UPowerHost> selfGuard(this);
                const auto revision = ++d->generation;
                d->clear();
                if (!selfGuard || d->tearingDown || revision != d->generation) {
                    return;
                }
                if (ownerName.isEmpty()) {
                    d->setStatus(false, false);
                } else {
                    refresh();
                }
            });
    refresh();
}

void UPowerHost::refresh()
{
    if (d->tearingDown) {
        return;
    }
    QPointer<UPowerHost> selfGuard(this);
    const auto revision = ++d->generation;
    d->clear();
    if (!selfGuard || d->tearingDown || revision != d->generation) {
        return;
    }
    d->removedDuringEnumeration.clear();
    d->remaining = 2;
    d->setStatus(false, true);
    if (!selfGuard || d->tearingDown || revision != d->generation) {
        return;
    }
    d->requestOnBattery(this);

    auto displayCall = QDBusMessage::createMethodCall(d->service, QLatin1String(kPath), QLatin1String(kIface),
                                                      QStringLiteral("GetDisplayDevice"));
    auto* display = new QDBusPendingCallWatcher(d->bus.asyncCall(displayCall, 5000), this);
    connect(display, &QDBusPendingCallWatcher::finished, this, [this, revision](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (d->tearingDown || revision != d->generation) {
            return;
        }
        QPointer<UPowerHost> guard(this);
        const QDBusPendingReply<QDBusObjectPath> reply = *call;
        if (!reply.isError()) {
            d->setDisplayDevice(reply.value().path());
            if (!guard || d->tearingDown || revision != d->generation) {
                return;
            }
        }
        d->completed(failureOf(reply));
    });

    auto enumerateCall = QDBusMessage::createMethodCall(d->service, QLatin1String(kPath), QLatin1String(kIface),
                                                        QStringLiteral("EnumerateDevices"));
    auto* enumerate = new QDBusPendingCallWatcher(d->bus.asyncCall(enumerateCall, 5000), this);
    connect(enumerate, &QDBusPendingCallWatcher::finished, this, [this, revision](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (d->tearingDown || revision != d->generation) {
            return;
        }
        QPointer<UPowerHost> guard(this);
        const QDBusPendingReply<QList<QDBusObjectPath>> reply = *call;
        if (!reply.isError()) {
            const auto paths = reply.value();
            for (const auto& path : paths) {
                if (!guard || d->tearingDown || revision != d->generation) {
                    return;
                }
                if (!d->removedDuringEnumeration.contains(path.path())) {
                    d->addDevice(path.path());
                }
            }
            if (!guard || d->tearingDown || revision != d->generation) {
                return;
            }
        }
        d->removedDuringEnumeration.clear();
        d->completed(failureOf(reply));
    });
}

UPowerHost::~UPowerHost()
{
    if (d) {
        d->teardown();
    }
}

const UPowerStore& UPowerHost::store() const
{
    return d->store;
}

bool UPowerHost::available() const
{
    return d->available;
}

bool UPowerHost::pending() const
{
    return d->pending;
}

QString UPowerHost::error() const
{
    return d->error;
}

bool UPowerHost::onBattery() const
{
    return d->store.onBattery();
}

UPowerDevice* UPowerHost::displayDevice() const
{
    const UPowerDeviceHandle handle = d->store.displayDeviceHandle();
    return handle.isValid() ? d->ensureFacade(handle) : nullptr;
}

int UPowerHost::deviceCount() const
{
    return static_cast<int>(d->store.listCount());
}

QList<UPowerDevice*> UPowerHost::devices() const
{
    const auto handles = d->store.listHandles();
    QList<UPowerDevice*> result;
    result.reserve(static_cast<qsizetype>(handles.size()));
    for (const UPowerDeviceHandle handle : handles) {
        if (UPowerDevice* dev = d->ensureFacade(handle)) {
            result.append(dev);
        }
    }
    return result;
}

UPowerDevice* UPowerHost::deviceAt(int index) const
{
    if (index < 0) {
        return nullptr;
    }
    const UPowerDeviceHandle handle = d->store.listHandleAt(static_cast<uint32_t>(index));
    return handle.isValid() ? d->ensureFacade(handle) : nullptr;
}

void UPowerHost::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                        const QStringList& invalidated)
{
    if (d->tearingDown) {
        return;
    }
    d->handleHostPropertiesChanged(iface, changed, invalidated);
}

void UPowerHost::_q_onDeviceAdded(const QDBusObjectPath& path)
{
    if (d->tearingDown) {
        return;
    }
    d->removedDuringEnumeration.remove(path.path());
    d->addDevice(path.path());
}

void UPowerHost::_q_onDeviceRemoved(const QDBusObjectPath& path)
{
    if (d->tearingDown) {
        return;
    }
    if (d->pending) {
        d->removedDuringEnumeration.insert(path.path());
    }
    d->removeDevice(path.path());
}

bool UPowerHostInternal::isTearingDown(const UPowerHost* host)
{
    return !host || !host->d || host->d->tearingDown;
}

void UPowerHostInternal::addObserver(UPowerHost* host, UPowerHostObserver* observer)
{
    if (!host || !host->d || host->d->tearingDown || !observer) {
        return;
    }
    auto& list = host->d->observers;
    if (std::find(list.begin(), list.end(), observer) == list.end()) {
        list.push_back(observer);
        ++host->d->internalDeviceAddedListeners;
        ++host->d->internalDeviceRemovedListeners;
    }
}

void UPowerHostInternal::removeObserver(UPowerHost* host, UPowerHostObserver* observer)
{
    if (!host || !host->d || !observer) {
        return;
    }
    auto& list = host->d->observers;
    const auto it = std::find(list.begin(), list.end(), observer);
    if (it != list.end()) {
        list.erase(it);
        if (host->d->internalDeviceAddedListeners > 0) {
            --host->d->internalDeviceAddedListeners;
        }
        if (host->d->internalDeviceRemovedListeners > 0) {
            --host->d->internalDeviceRemovedListeners;
        }
    }
}

UPowerDevice* UPowerHostInternal::ensureFacade(UPowerHost* host, UPowerDeviceHandle handle)
{
    return (host && host->d) ? host->d->ensureFacade(handle) : nullptr;
}

UPowerDeviceHandle UPowerHostInternal::handleForDevice(const UPowerHost* host, const UPowerDevice* device)
{
    if (!host || !host->d || !device) {
        return {};
    }
    const UPowerDeviceHandle handle = device->handle();
    if (!handle.isValid()) {
        return {};
    }
    const UPowerDeviceHot* hot = host->d->store.hot(handle);
    if (!hot || !hot->inList()) {
        return {};
    }
    if (handle.index < host->d->slotFacades.size() && host->d->slotFacades[handle.index].data() == device) {
        return handle;
    }
    return {};
}

} // namespace PhosphorServiceUPower

#include "upowerhost.moc"
