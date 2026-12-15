// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessHost.h>

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>

#include "brightnesshost_p.h"

#include <PhosphorDBus/Client.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileSystemWatcher>
#include <QLoggingCategory>
#include <QPointer>
#include <QStringList>

#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
#include "ddccontroller.h"

#include <QThread>
#endif

#include <algorithm>
#include <utility>
#include <vector>

Q_LOGGING_CATEGORY(lcBrightnessHost, "phosphor.service.brightness.host")

namespace {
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

#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
    std::unique_ptr<QThread> ddcThread;
    DdcController* ddc = nullptr;
#endif

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    void teardown()
    {
        tearingDown = true;
#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
        if (ddc) {
            ddc->disconnect(owner);
            ddc = nullptr;
        }
        if (ddcThread) {
            ddcThread->quit();
            ddcThread->wait();
            ddcThread.reset();
        }
#endif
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

    void notifyBrightnessChanged(BrightnessDeviceHandle handle)
    {
        QPointer<BrightnessHost> selfGuard(owner);
        const auto observersCopy = observers;
        for (BrightnessHostObserver* obs : observersCopy) {
            if (!selfGuard) {
                return;
            }
            if (std::find(observers.begin(), observers.end(), obs) != observers.end()) {
                obs->onStoreDeviceBrightnessChanged(handle);
            }
        }
        if (!selfGuard) {
            return;
        }
        if (handle.index < slotFacades.size() && store.isValid(handle)) {
            if (BrightnessDevice* dev = slotFacades[handle.index].data(); dev && dev->handle() == handle) {
                BrightnessHostInternal::emitFacadeBrightnessChanged(dev);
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
            const BrightnessDeviceHandle handle = store.findByBrightnessPath(path);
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

#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
    void startDdc()
    {
        ddcThread = std::make_unique<QThread>();
        ddc = new DdcController; // no parent; deleted on worker thread finish
        ddc->moveToThread(ddcThread.get());
        QObject::connect(ddcThread.get(), &QThread::finished, ddc, &QObject::deleteLater);

        QObject::connect(ddc, &DdcController::displayFound, owner,
                         [this](const QString& id, const QString& name, int brightness, int maxValue) {
                             if (tearingDown) {
                                 return;
                             }
                             const BrightnessDeviceHandle handle =
                                 store.addExternalDevice(id, name, brightness, maxValue);
                             if (!handle.isValid()) {
                                 return;
                             }
                             QPointer<BrightnessHost> selfGuard(owner);
                             const auto observersCopy = observers;
                             for (BrightnessHostObserver* obs : observersCopy) {
                                 if (!selfGuard) {
                                     return;
                                 }
                                 if (std::find(observers.begin(), observers.end(), obs) != observers.end()) {
                                     obs->onStoreDeviceAdded(handle);
                                 }
                             }
                             if (!selfGuard) {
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
                         });

        QObject::connect(ddc, &DdcController::brightnessRead, owner, [this](const QString& id, int brightness) {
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

        ddcThread->start();
        QMetaObject::invokeMethod(
            ddc,
            [controller = ddc]() {
                controller->enumerate();
            },
            Qt::QueuedConnection);
    }
#endif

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
#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
    d->startDdc();
#endif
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
#ifdef PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL
        if (host->d->ddc) {
            DdcController* controller = host->d->ddc;
            const QString id = cold->id;
            QMetaObject::invokeMethod(
                controller,
                [controller, id, clamped]() {
                    controller->setBrightness(id, clamped);
                },
                Qt::QueuedConnection);
        }
#endif
        return;
    }

    const QString& effectiveSession = sessionPathOverride ? *sessionPathOverride : host->d->sessionPath;
    if (effectiveSession.isEmpty() || !host->d->bus.isConnected()) {
        qCDebug(lcBrightnessHost) << "no logind session; brightness write inert for" << cold->name;
        return;
    }
    const QString subsystem =
        hot->kind == BrightnessKind::Keyboard ? QStringLiteral("leds") : QStringLiteral("backlight");
    PhosphorDBus::Client session(host->d->bus, host->d->service, effectiveSession, &lcBrightnessHost());
    session.fireAndForget(host, QLatin1String(kSessionIface), QStringLiteral("SetBrightness"),
                          {subsystem, cold->name, static_cast<uint>(clamped)}, QStringLiteral("SetBrightness"));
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
