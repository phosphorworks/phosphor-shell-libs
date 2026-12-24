// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessHost.h>

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>

#include "brightnesshost_p.h"
#include "monitorworker.h"

#include <PhosphorDBus/Client.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileSystemWatcher>
#include <QLoggingCategory>
#include <QPointer>
#include <QStringList>

#include <algorithm>
#include <utility>
#include <vector>

Q_LOGGING_CATEGORY(lcBrightnessHost, "phosphor.service.brightness.host")

namespace {
constexpr QLatin1StringView kHardwareChangeSuffix("_hw_changed");
constexpr auto kLogindService = "org.freedesktop.login1";
constexpr auto kManagerPath = "/org/freedesktop/login1";
constexpr auto kManagerIface = "org.freedesktop.login1.Manager";
constexpr auto kSessionIface = "org.freedesktop.login1.Session";
} // namespace

namespace PhosphorServiceBrightness {

class BrightnessHost::Private
{
public:
    BrightnessHost* owner = nullptr;
    QString sysfsRoot;
    QDBusConnection bus;
    QString service;
    QString sessionPath;

    BrightnessStore store;
    std::vector<QPointer<BrightnessDevice>> slotFacades;
    std::vector<BrightnessHostObserver*> observers;
    int internalDeviceAddedListeners = 0;
    bool tearingDown = false;

    // One shared file watcher for all host-managed sysfs devices.
    std::unique_ptr<QFileSystemWatcher> watcher;

    // The external monitors, null when the host has none. The worker outlives
    // every host.
    MonitorWorker* monitors = nullptr;
    // The first probe that started after this host asked for one.
    quint64 firstProbe = 0;

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    void teardown()
    {
        tearingDown = true;
        // Never wait for the worker here: a monitor call can hang, and this is
        // the GUI thread. A brightness that the user asked for stays queued.
        if (monitors) {
            monitors->disconnect(owner);
            monitors = nullptr;
        }
        watcher.reset();

        // Drain observers dynamically so any sibling removed or rebound during
        // another observer's reset is skipped instead of visited after destruction.
        while (!observers.empty()) {
            BrightnessHostObserver* obs = observers.front();
            observers.erase(observers.begin());
            if (internalDeviceAddedListeners > 0) {
                --internalDeviceAddedListeners;
            }
            obs->onHostDestroyed();
        }
        internalDeviceAddedListeners = 0;

        for (const QPointer<BrightnessDevice>& dev : slotFacades) {
            if (dev) {
                BrightnessHostInternal::detachFacade(dev.data());
            }
        }
        slotFacades.clear();
    }

    BrightnessDevice* ensureFacade(BrightnessDeviceHandle handle)
    {
        if (tearingDown || !store.isValid(handle)) {
            return nullptr;
        }
        if (handle.index >= slotFacades.size()) {
            slotFacades.resize(static_cast<std::size_t>(handle.index) + 1);
        }
        if (BrightnessDevice* existing = slotFacades[handle.index].data()) {
            if (existing->handle() == handle) {
                return existing;
            }
            BrightnessHostInternal::detachFacade(existing);
            slotFacades[handle.index].clear();
        }
        slotFacades[handle.index] = BrightnessHostInternal::createHostFacade(owner, handle);
        return slotFacades[handle.index].data();
    }

    // Returns false when an observer destroyed the host, and this object with it.
    [[nodiscard]] bool notifyObservers(void (BrightnessHostObserver::*function)(BrightnessDeviceHandle),
                                       BrightnessDeviceHandle handle)
    {
        const QPointer<BrightnessHost> selfGuard(owner);
        const auto observersCopy = observers;
        for (BrightnessHostObserver* observer : observersCopy) {
            if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
                (observer->*function)(handle);
                if (!selfGuard) {
                    return false;
                }
            }
        }
        return true;
    }

    void notifyBrightnessChanged(BrightnessDeviceHandle handle)
    {
        if (!notifyObservers(&BrightnessHostObserver::onStoreDeviceBrightnessChanged, handle)) {
            return;
        }
        if (handle.index < slotFacades.size() && store.isValid(handle)) {
            if (BrightnessDevice* dev = slotFacades[handle.index].data(); dev && dev->handle() == handle) {
                BrightnessHostInternal::emitFacadeBrightnessChanged(dev);
            }
        }
    }

    void notifyWriteFailed(BrightnessDeviceHandle handle)
    {
        if (!tearingDown && handle.index < slotFacades.size() && store.isValid(handle)) {
            if (BrightnessDevice* dev = slotFacades[handle.index].data(); dev && dev->handle() == handle) {
                BrightnessHostInternal::emitFacadeWriteFailed(dev);
            }
        }
    }

    void setupWatcher()
    {
        if (!store.hasSysfsDevices()) {
            return;
        }
        QStringList paths;
        paths.reserve(static_cast<qsizetype>(store.count()));
        const auto hotSpan = store.hotSpan();
        const auto coldSpan = store.coldSpan();
        for (std::size_t i = 0; i < hotSpan.size(); ++i) {
            if (hotSpan[i].isSysfs() && !coldSpan[i].brightnessPath.isEmpty()) {
                paths.append(coldSpan[i].brightnessPath);
                // The kernel reports a change that the firmware made, such as
                // the key of a keyboard light, on this file only.
                const QString hardwarePath = coldSpan[i].brightnessPath + kHardwareChangeSuffix;
                if (QFile::exists(hardwarePath)) {
                    paths.append(hardwarePath);
                }
            }
        }
        if (paths.isEmpty()) {
            return;
        }
        watcher = std::make_unique<QFileSystemWatcher>();
        const QStringList failed = watcher->addPaths(paths);
        for (const QString& path : failed) {
            qCDebug(lcBrightnessHost) << "could not watch brightness path" << path << "; external changes untracked";
        }
        if (watcher->files().isEmpty()) {
            watcher.reset();
            return;
        }
        QObject::connect(watcher.get(), &QFileSystemWatcher::fileChanged, owner, [this](const QString& path) {
            const BrightnessDeviceHandle handle = store.findByBrightnessPath(
                path.endsWith(kHardwareChangeSuffix) ? path.chopped(kHardwareChangeSuffix.size()) : path);
            if (!handle.isValid()) {
                return;
            }
            const bool changed = store.refreshSysfsDevice(handle);
            if (watcher && !watcher->files().contains(path) && !watcher->addPath(path)) {
                qCDebug(lcBrightnessHost) << "lost brightness watch for" << path << "; external changes untracked";
            }
            if (changed) {
                notifyBrightnessChanged(handle);
            }
        });
    }

    void enumerate()
    {
        (void)store.enumerateSysfs(sysfsRoot);
        setupWatcher();
    }

    void startMonitors(MonitorWorker* worker)
    {
        if (monitors || !worker) {
            return;
        }
        monitors = worker;
        QObject::connect(worker, &MonitorWorker::probed, owner,
                         [this](quint64 number, const QList<MonitorReading>& readings) {
                             // An older probe answers a host that can be gone.
                             if (tearingDown || number < firstProbe) {
                                 return;
                             }
                             QPointer<BrightnessHost> selfGuard(owner);
                             const auto gone = goneMonitors(readings);
                             for (const BrightnessDeviceHandle handle : gone) {
                                 removeMonitor(handle);
                                 if (!selfGuard) {
                                     return;
                                 }
                             }
                             for (const MonitorReading& reading : readings) {
                                 applyMonitorReading(reading);
                                 if (!selfGuard) {
                                     return;
                                 }
                             }
                         });
        QObject::connect(worker, &MonitorWorker::brightnessRead, owner, [this](const QString& id, int brightness) {
            if (tearingDown) {
                return;
            }
            const BrightnessDeviceHandle handle = store.findById(id);
            if (!handle.isValid()) {
                qCDebug(lcBrightnessHost) << "DDC read-back for unknown display dropped:" << id;
                return;
            }
            if (store.applyExternalBrightness(handle, brightness)) {
                notifyBrightnessChanged(handle);
            }
        });
        QObject::connect(worker, &MonitorWorker::brightnessRefused, owner, [this](const QString& id) {
            notifyWriteFailed(store.findById(id));
        });
        firstProbe = worker->requestProbe();
    }

    // The monitors that are no longer connected. Another monitor can have the bus,
    // and thus the id, of one that is gone.
    [[nodiscard]] std::vector<BrightnessDeviceHandle> goneMonitors(const QList<MonitorReading>& readings) const
    {
        std::vector<BrightnessDeviceHandle> gone;
        const auto handles = store.handles();
        for (std::size_t i = 0; i < handles.size(); ++i) {
            const BrightnessDeviceHot& hot = store.hotSpan()[i];
            const BrightnessDeviceCold& cold = store.coldSpan()[i];
            if (hot.kind != BrightnessKind::ExternalDisplay) {
                continue;
            }
            const bool connected =
                std::any_of(readings.cbegin(), readings.cend(), [&hot, &cold](const MonitorReading& reading) {
                    return reading.id == cold.id && reading.name == cold.name
                        && (reading.maxBrightness <= 0 || reading.maxBrightness == hot.maxBrightness);
                });
            if (!connected) {
                gone.push_back(handles[i]);
            }
        }
        return gone;
    }

    // A handler of a signal can destroy the host, and this object with it.
    void removeMonitor(BrightnessDeviceHandle handle)
    {
        // Before the removal: a model reads its row until the row is gone.
        if (!store.isValid(handle) || !notifyObservers(&BrightnessHostObserver::onStoreDeviceRemoved, handle)) {
            return;
        }
        QPointer<BrightnessDevice> facade;
        if (handle.index < slotFacades.size() && slotFacades[handle.index]
            && slotFacades[handle.index]->handle() == handle) {
            // The facade keeps the last values for those who still hold it.
            facade = std::exchange(slotFacades[handle.index], nullptr);
            BrightnessHostInternal::detachFacade(facade);
        }
        if (!store.removeDevice(handle)) {
            return;
        }
        // An observer that was bound during the calls above got the device from the
        // store. For the others, this does nothing.
        if (!notifyObservers(&BrightnessHostObserver::onStoreDeviceRemoved, handle)) {
            return;
        }
        const QPointer<BrightnessHost> selfGuard(owner);
        if (facade) {
            facade->deleteLater();
            Q_EMIT owner->deviceRemoved(facade);
            if (!selfGuard) {
                return;
            }
        }
        Q_EMIT owner->deviceCountChanged();
    }

    // A handler of a signal can destroy the host, and this object with it.
    void applyMonitorReading(const MonitorReading& reading)
    {
        if (reading.maxBrightness <= 0) {
            return; // it did not answer
        }
        if (const BrightnessDeviceHandle known = store.findById(reading.id); known.isValid()) {
            if (store.applyExternalBrightness(known, reading.brightness)) {
                notifyBrightnessChanged(known);
            }
            return;
        }
        const BrightnessDeviceHandle handle =
            store.addExternalDevice(reading.id, reading.name, reading.brightness, reading.maxBrightness);
        if (!handle.isValid()) {
            return;
        }
        QPointer<BrightnessHost> selfGuard(owner);
        if (!notifyObservers(&BrightnessHostObserver::onStoreDeviceAdded, handle)) {
            return;
        }
        const int externalListeners =
            owner->receivers(SIGNAL(deviceAdded(PhosphorServiceBrightness::BrightnessDevice*)))
            - internalDeviceAddedListeners;
        if (externalListeners > 0) {
            if (BrightnessDevice* dev = ensureFacade(handle)) {
                Q_EMIT owner->deviceAdded(dev);
                if (!selfGuard) {
                    return;
                }
            }
        }
        Q_EMIT owner->deviceCountChanged();
    }

    void resolveSession()
    {
        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcBrightnessHost());
        const QString xdgSessionId = qEnvironmentVariable("XDG_SESSION_ID");
        const QDBusPendingCall pending = xdgSessionId.isEmpty()
            ? manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("GetSessionByPID"),
                                {static_cast<uint>(QCoreApplication::applicationPid())})
            : manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("GetSession"), {xdgSessionId});
        auto* watcherCall = new QDBusPendingCallWatcher(pending, owner);
        QObject::connect(watcherCall, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *call;
            if (reply.isError()) {
                qCDebug(lcBrightnessHost)
                    << "logind session lookup failed; brightness writes inert:" << reply.error().message();
                return;
            }
            sessionPath = reply.value().path();
        });
    }
};

BrightnessHost::BrightnessHost(QObject* parent)
    : BrightnessHost(QStringLiteral("/sys"), QDBusConnection::systemBus(), QLatin1String(kLogindService), QString(),
                     parent)
{
    d->startMonitors(MonitorWorker::shared());
}

BrightnessHost::BrightnessHost(QString sysfsRoot, QDBusConnection connection, QString service, QString sessionPath,
                               QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection)))
{
    d->owner = this;
    d->sysfsRoot = std::move(sysfsRoot);
    d->service = std::move(service);
    d->sessionPath = std::move(sessionPath);

    d->enumerate();

    if (d->sessionPath.isEmpty() && d->bus.isConnected() && d->store.hasSysfsDevices()) {
        d->resolveSession();
    }
}

BrightnessHost::~BrightnessHost()
{
    if (d) {
        d->teardown();
    }
}

const BrightnessStore& BrightnessHost::store() const
{
    return d->store;
}

QList<BrightnessDevice*> BrightnessHost::devices() const
{
    const auto handles = d->store.handles();
    QList<BrightnessDevice*> result;
    result.reserve(static_cast<qsizetype>(handles.size()));
    for (const BrightnessDeviceHandle handle : handles) {
        if (BrightnessDevice* dev = d->ensureFacade(handle)) {
            result.append(dev);
        }
    }
    return result;
}

int BrightnessHost::deviceCount() const
{
    return static_cast<int>(d->store.count());
}

BrightnessDevice* BrightnessHost::deviceAt(int index) const
{
    if (index < 0) {
        return nullptr;
    }
    const BrightnessDeviceHandle handle = d->store.handleAt(static_cast<uint32_t>(index));
    return handle.isValid() ? d->ensureFacade(handle) : nullptr;
}

bool BrightnessHostInternal::isTearingDown(const BrightnessHost* host)
{
    return !host || !host->d || host->d->tearingDown;
}

void BrightnessHostInternal::addObserver(BrightnessHost* host, BrightnessHostObserver* observer)
{
    if (!host || !host->d || host->d->tearingDown || !observer) {
        return;
    }
    auto& list = host->d->observers;
    if (std::find(list.begin(), list.end(), observer) == list.end()) {
        list.push_back(observer);
        ++host->d->internalDeviceAddedListeners;
    }
}

void BrightnessHostInternal::removeObserver(BrightnessHost* host, BrightnessHostObserver* observer)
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
    }
}

BrightnessDevice* BrightnessHostInternal::ensureFacade(BrightnessHost* host, BrightnessDeviceHandle handle)
{
    return (host && host->d) ? host->d->ensureFacade(handle) : nullptr;
}

BrightnessDeviceHandle BrightnessHostInternal::handleForDevice(const BrightnessHost* host,
                                                               const BrightnessDevice* device)
{
    if (!host || !host->d || !device) {
        return {};
    }
    const BrightnessDeviceHandle handle = device->handle();
    if (!handle.isValid() || !host->d->store.isValid(handle)) {
        return {};
    }
    if (handle.index < host->d->slotFacades.size() && host->d->slotFacades[handle.index].data() == device) {
        return handle;
    }
    return {};
}

void BrightnessHostInternal::setDeviceBrightness(BrightnessHost* host, BrightnessDeviceHandle handle, int value,
                                                 const QString* sessionPathOverride)
{
    if (!host || !host->d || host->d->tearingDown) {
        return;
    }
    const BrightnessDeviceHot* hot = host->d->store.hot(handle);
    const BrightnessDeviceCold* cold = host->d->store.cold(handle);
    if (!hot || !cold || hot->maxBrightness <= 0) {
        return;
    }
    const int clamped = BrightnessStore::clampBrightness(value, hot->maxBrightness);
    if (hot->kind == BrightnessKind::ExternalDisplay) {
        if (host->d->monitors) {
            host->d->monitors->requestBrightness(cold->id, clamped);
        }
        return;
    }

    const QString& effectiveSession = sessionPathOverride ? *sessionPathOverride : host->d->sessionPath;
    if (effectiveSession.isEmpty() || !host->d->bus.isConnected()) {
        qCDebug(lcBrightnessHost) << "no logind session; brightness write inert for" << cold->name;
        host->d->notifyWriteFailed(handle);
        return;
    }
    const QString subsystem =
        hot->kind == BrightnessKind::Keyboard ? QStringLiteral("leds") : QStringLiteral("backlight");
    PhosphorDBus::Client session(host->d->bus, host->d->service, effectiveSession, &lcBrightnessHost());
    auto* reply =
        new QDBusPendingCallWatcher(session.asyncCall(QLatin1String(kSessionIface), QStringLiteral("SetBrightness"),
                                                      {subsystem, cold->name, static_cast<uint>(clamped)}),
                                    host);
    QObject::connect(reply, &QDBusPendingCallWatcher::finished, host, [host, handle](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (call->isError()) {
            qCWarning(lcBrightnessHost) << "SetBrightness failed:" << call->error().message();
            host->d->notifyWriteFailed(handle);
        }
    });
}

void BrightnessHostInternal::startMonitors(BrightnessHost* host, MonitorWorker* worker)
{
    if (host && host->d && !host->d->tearingDown) {
        host->d->startMonitors(worker);
    }
}

void BrightnessHostInternal::refreshDevice(BrightnessHost* host, BrightnessDeviceHandle handle)
{
    if (!host || !host->d || host->d->tearingDown) {
        return;
    }
    if (host->d->store.refreshSysfsDevice(handle)) {
        host->d->notifyBrightnessChanged(handle);
    }
}

void BrightnessHostInternal::applyExternalValue(BrightnessHost* host, BrightnessDeviceHandle handle, int value)
{
    if (!host || !host->d || host->d->tearingDown) {
        return;
    }
    if (host->d->store.applyExternalBrightness(handle, value)) {
        host->d->notifyBrightnessChanged(handle);
    }
}

} // namespace PhosphorServiceBrightness
