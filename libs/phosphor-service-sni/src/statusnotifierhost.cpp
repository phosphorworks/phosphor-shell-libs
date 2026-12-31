// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierHost.h>

#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorWayland/XdgActivation.h>

#include "dbustypes.h"
#include "sniinternal_p.h"
#include "statusnotifierwatcher.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>
#include <vector>

namespace {
Q_LOGGING_CATEGORY(lcSniHost, "phosphor.service.sni.host")
} // namespace

namespace PhosphorServiceSni {

namespace {
inline QString watcherService()
{
    return QStringLiteral("org.kde.StatusNotifierWatcher");
}
inline QString watcherPath()
{
    return QStringLiteral("/StatusNotifierWatcher");
}
inline QString watcherInterface()
{
    return QStringLiteral("org.kde.StatusNotifierWatcher");
}
} // namespace

class StatusNotifierHost::Private
{
public:
    struct ObjectSlot
    {
        uint32_t generation = 0;
        QPointer<StatusNotifierItem> item;
    };

    explicit Private(StatusNotifierHost* q)
        : q(q)
    {
    }

    StatusNotifierHost* q;
    StatusNotifierWatcher* watcher = nullptr;
    QString hostServiceName;
    QDBusServiceWatcher* nameWatcher = nullptr;
    QDBusServiceWatcher* itemOwnerWatcher = nullptr;

    SniItemStore store;
    std::vector<ObjectSlot> itemObjects;
    std::vector<QPointer<StatusNotifierItemModel>> itemModels;
    RemovingSniItemEntry* removingHead = nullptr;
    std::vector<SniItemHandle> unregisteringHandles;

    QHash<QString, quint64> pendingItems;
    /// The items of `pendingItems` that wait for the first answer of their app.
    QHash<QString, QPointer<StatusNotifierItem>> loadingItems;
    QHash<QString, quint64> itemGenerations;
    QHash<QString, QSet<QString>> itemsByService;
    quint64 nextRegistration = 0;
    quint64 nextSeed = 0;
    std::unique_ptr<PhosphorWayland::XdgActivation> activation;
    StatusNotifierItem::ActivationTokenSource tokenSource;

    template<typename Fn>
    void dispatchItemModels(Fn&& fn)
    {
        if (itemModels.empty()) {
            return;
        }
        const QPointer<StatusNotifierHost> hostGuard(q);
        std::array<std::byte, 512> stackBuf;
        std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
        std::pmr::vector<QPointer<StatusNotifierItemModel>> snapshot(&arena);
        snapshot.reserve(itemModels.size());
        for (const QPointer<StatusNotifierItemModel>& m : itemModels) {
            if (m) {
                snapshot.push_back(m);
            }
        }
        for (const QPointer<StatusNotifierItemModel>& ptr : snapshot) {
            if (!hostGuard) {
                return;
            }
            if (!ptr.isNull() && ptr->host() == q) {
                fn(ptr.data());
            }
        }
    }

    [[nodiscard]] StatusNotifierItem* findItemObject(SniItemHandle handle) const noexcept
    {
        if (!handle.isValid() || handle.index >= itemObjects.size()) {
            return nullptr;
        }
        const ObjectSlot& slot = itemObjects[handle.index];
        return (slot.generation == handle.generation) ? slot.item.data() : nullptr;
    }

    void setItemObject(SniItemHandle handle, StatusNotifierItem* item)
    {
        if (handle.index >= itemObjects.size()) {
            itemObjects.resize(static_cast<std::size_t>(handle.index) + 1);
        }
        itemObjects[handle.index] = ObjectSlot{handle.generation, item};
    }

    void clearItemObject(SniItemHandle handle) noexcept
    {
        if (handle.index < itemObjects.size() && itemObjects[handle.index].generation == handle.generation) {
            itemObjects[handle.index] = ObjectSlot{};
        }
    }

    void notifyModelsItemChanged(SniItemHandle handle, SniItemChangeMask mask)
    {
        if (!mask.any() || !store.isValid(handle)) {
            return;
        }
        dispatchItemModels([this, handle, mask](StatusNotifierItemModel* model) {
            Detail::ItemModelObserverAccess::onItemChanged(model, q, handle, mask);
        });
    }

    void connectToWatcher();
    void registerHost();
    bool claimHostName();
    void announceHost();
    void seedExistingItems(bool skipZombieReap);
    void onItemRegistered(const QString& canonical);
    void onItemLoaded(const QString& canonical, quint64 generation);
    void onItemUnregistered(const QString& canonical);
};

void StatusNotifierHost::Private::connectToWatcher()
{
    auto bus = QDBusConnection::sessionBus();
    itemOwnerWatcher = new QDBusServiceWatcher(q);
    itemOwnerWatcher->setConnection(bus);
    itemOwnerWatcher->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    QObject::connect(itemOwnerWatcher, &QDBusServiceWatcher::serviceOwnerChanged, q,
                     [this](const QString& service, const QString& oldOwner, const QString& newOwner) {
                         if (oldOwner.isEmpty() || oldOwner == newOwner) {
                             return;
                         }
                         const QPointer<StatusNotifierHost> hostGuard(q);
                         const auto canonicals = itemsByService.value(service);
                         for (const auto& canonical : canonicals) {
                             onItemUnregistered(canonical);
                             if (!hostGuard) {
                                 return;
                             }
                         }
                     });

    watcher = new StatusNotifierWatcher(q);
    qCInfo(lcSniHost) << "watcher owner?" << watcher->isServiceOwner()
                      << "(if false, another shell owns the canonical watcher)";

    if (watcher->isServiceOwner()) {
        QObject::connect(watcher, &StatusNotifierWatcher::StatusNotifierItemRegistered, q, [this](const QString& c) {
            onItemRegistered(c);
        });
        QObject::connect(watcher, &StatusNotifierWatcher::StatusNotifierItemUnregistered, q, [this](const QString& c) {
            onItemUnregistered(c);
        });
    } else {
        if (!bus.connect(watcherService(), watcherPath(), watcherInterface(),
                         QStringLiteral("StatusNotifierItemRegistered"), q, SLOT(_q_remoteItemRegistered(QString)))) {
            qCWarning(lcSniHost) << "failed to subscribe to StatusNotifierItemRegistered; tray will not populate";
        }
        if (!bus.connect(watcherService(), watcherPath(), watcherInterface(),
                         QStringLiteral("StatusNotifierItemUnregistered"), q,
                         SLOT(_q_remoteItemUnregistered(QString)))) {
            qCWarning(lcSniHost) << "failed to subscribe to StatusNotifierItemUnregistered; stale items will linger";
        }
        QObject::connect(watcher, &StatusNotifierWatcher::promotedToOwner, q, [this]() {
            auto sessionBus = QDBusConnection::sessionBus();
            sessionBus.disconnect(watcherService(), watcherPath(), watcherInterface(),
                                  QStringLiteral("StatusNotifierItemRegistered"), q,
                                  SLOT(_q_remoteItemRegistered(QString)));
            sessionBus.disconnect(watcherService(), watcherPath(), watcherInterface(),
                                  QStringLiteral("StatusNotifierItemUnregistered"), q,
                                  SLOT(_q_remoteItemUnregistered(QString)));
            QObject::connect(watcher, &StatusNotifierWatcher::StatusNotifierItemRegistered, q,
                             [this](const QString& c) {
                                 onItemRegistered(c);
                             });
            QObject::connect(watcher, &StatusNotifierWatcher::StatusNotifierItemUnregistered, q,
                             [this](const QString& c) {
                                 onItemUnregistered(c);
                             });
            // The host was registered only with the watcher that ended. Some apps show no item until the watcher
            // tells that it has a host.
            if (claimHostName()) {
                announceHost();
            }
            seedExistingItems(true);
        });
    }
}

bool StatusNotifierHost::Private::claimHostName()
{
    if (!hostServiceName.isEmpty()) {
        return true;
    }
    QDBusConnectionInterface* iface = QDBusConnection::sessionBus().interface();
    if (!iface) {
        qCWarning(lcSniHost) << "no session bus connection; SNI host disabled";
        return false;
    }
    const auto name = QStringLiteral("org.kde.StatusNotifierHost-%1").arg(QCoreApplication::applicationPid());
    const auto reply = iface->registerService(name, QDBusConnectionInterface::DontQueueService);
    if (!reply.isValid() || reply.value() != QDBusConnectionInterface::ServiceRegistered) {
        qCWarning(lcSniHost) << "failed to register host service" << name << ":"
                             << (reply.isValid() ? QStringLiteral("not registered") : reply.error().message());
        return false;
    }
    hostServiceName = name;
    return true;
}

void StatusNotifierHost::Private::announceHost()
{
    QDBusMessage registerCall = QDBusMessage::createMethodCall(watcherService(), watcherPath(), watcherInterface(),
                                                               QStringLiteral("RegisterStatusNotifierHost"));
    registerCall << hostServiceName;
    auto* registerWatcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(registerCall), q);
    QObject::connect(registerWatcher, &QDBusPendingCallWatcher::finished, q, [](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        const QDBusPendingReply<> reply = *w;
        if (reply.isError()) {
            qCWarning(lcSniHost) << "RegisterStatusNotifierHost rejected:" << reply.error().message();
        }
    });
}

void StatusNotifierHost::Private::registerHost()
{
    const bool isFirstRegistration = hostServiceName.isEmpty();
    if (!claimHostName()) {
        return;
    }

    const bool watcherPresent =
        QDBusConnection::sessionBus().interface()->isServiceRegistered(watcherService()).value();
    if (isFirstRegistration) {
        qCInfo(lcSniHost) << "host name registered:" << hostServiceName << "watcher present?" << watcherPresent;
    }
    if (watcherPresent) {
        announceHost();
        seedExistingItems(false);
    } else if (!isFirstRegistration) {
        qCInfo(lcSniHost) << "watcher iface not available, deferring registration for" << hostServiceName;
    }
}

void StatusNotifierHost::Private::seedExistingItems(bool skipZombieReap)
{
    auto bus = QDBusConnection::sessionBus();
    const quint64 seedGeneration = ++nextSeed;
    const quint64 registrationCutoff = nextRegistration;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        watcherService(), watcherPath(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    msg << watcherInterface() << QStringLiteral("RegisteredStatusNotifierItems");
    auto pending = bus.asyncCall(msg);
    auto* callWatcher = new QDBusPendingCallWatcher(pending, q);
    QObject::connect(callWatcher, &QDBusPendingCallWatcher::finished, q,
                     [this, callWatcher, skipZombieReap, seedGeneration, registrationCutoff] {
                         callWatcher->deleteLater();
                         if (seedGeneration != nextSeed) {
                             return;
                         }
                         QDBusPendingReply<QVariant> reply = *callWatcher;
                         if (reply.isError()) {
                             return;
                         }
                         const QPointer<StatusNotifierHost> hostGuard(q);
                         const auto list = reply.value().toStringList();
                         qCInfo(lcSniHost)
                             << "seedExistingItems found" << list.size() << "pre-existing tray item(s):" << list;
                         if (!skipZombieReap) {
                             const QSet<QString> incoming(list.cbegin(), list.cend());
                             std::array<std::byte, 1024> stackBuf;
                             std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
                             std::pmr::vector<QString> zombies(&arena);
                             for (auto it = itemGenerations.cbegin(); it != itemGenerations.cend(); ++it) {
                                 if (it.value() <= registrationCutoff && !incoming.contains(it.key())) {
                                     zombies.push_back(it.key());
                                 }
                             }
                             for (const QString& canonical : zombies) {
                                 qCInfo(lcSniHost) << "reaping zombie item after watcher respawn:" << canonical;
                                 onItemUnregistered(canonical);
                                 if (!hostGuard) {
                                     return;
                                 }
                             }
                         } else {
                             qCInfo(lcSniHost)
                                 << "skipping zombie reconciliation: this is a passive→active promotion seed";
                         }
                         store.reserve(store.count() + static_cast<std::size_t>(list.size()));
                         for (const QString& canonical : list) {
                             onItemRegistered(canonical);
                             if (!hostGuard) {
                                 return;
                             }
                         }
                     });
}

void StatusNotifierHost::Private::onItemRegistered(const QString& canonical)
{
    if (store.findByCanonical(canonical).isValid() || pendingItems.contains(canonical)) {
        return;
    }
    QString service;
    QString path;
    if (!SniItemStore::splitCanonical(canonical, service, path)) {
        if (canonical.contains(QLatin1Char('/'))) {
            qCWarning(lcSniHost) << "refusing malformed item canonical from bus:" << canonical;
        }
        return;
    }

    if (!itemsByService.contains(service)) {
        itemOwnerWatcher->addWatchedService(service);
    }
    itemsByService[service].insert(canonical);
    const quint64 generation = ++nextRegistration;
    pendingItems.insert(canonical, generation);
    itemGenerations.insert(canonical, generation);

    auto call =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    call << service;
    auto* check = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), q);
    QObject::connect(check, &QDBusPendingCallWatcher::finished, q, [this, check, canonical, service, path, generation] {
        check->deleteLater();
        if (pendingItems.value(canonical) != generation) {
            return;
        }
        const QDBusPendingReply<bool> reply = *check;
        if (reply.isError() || !reply.value()) {
            onItemUnregistered(canonical);
            return;
        }
        // The item shows only when its app has answered, so no view gets an item without a name and an icon.
        auto* item = new StatusNotifierItem(service, path, q);
        loadingItems.insert(canonical, item);
        QObject::connect(
            item, &StatusNotifierItem::validChanged, q,
            [this, canonical, generation] {
                onItemLoaded(canonical, generation);
            },
            Qt::SingleShotConnection);
    });
}

void StatusNotifierHost::Private::onItemLoaded(const QString& canonical, quint64 generation)
{
    if (pendingItems.value(canonical) != generation) {
        return;
    }
    pendingItems.remove(canonical);
    StatusNotifierItem* const item = loadingItems.take(canonical);
    if (!item) {
        return;
    }

    bool created = false;
    const SniItemHandle handle =
        store.insertItem(canonical, item->dbusService(), item->dbusPath(), generation, &created);
    if (!created || !handle.isValid()) {
        item->deleteLater();
        return;
    }

    setItemObject(handle, item);
    Detail::ItemAccess::bindHost(item, q, handle);

    qCInfo(lcSniHost) << "item registered:" << canonical << "→ service" << item->dbusService() << "path"
                      << item->dbusPath() << "(total items now:" << store.count() << ")";

    const QPointer<StatusNotifierHost> hostGuard(q);
    dispatchItemModels([this, handle](StatusNotifierItemModel* model) {
        Detail::ItemModelObserverAccess::onItemAdded(model, q, handle);
    });
    if (!hostGuard || !store.isValid(handle)) {
        return;
    }
    Q_EMIT q->itemAdded(item);
    if (!hostGuard) {
        return;
    }
    Q_EMIT q->itemCountChanged();
}

void StatusNotifierHost::Private::onItemUnregistered(const QString& canonical)
{
    pendingItems.remove(canonical);
    if (StatusNotifierItem* const loading = loadingItems.take(canonical)) {
        Detail::ItemAccess::unbindHost(loading);
        loading->deleteLater();
    }
    itemGenerations.remove(canonical);
    const QString service = canonical.section(QLatin1Char('/'), 0, 0);
    auto owner = itemsByService.find(service);
    if (owner != itemsByService.end()) {
        owner->remove(canonical);
        if (owner->isEmpty()) {
            itemsByService.erase(owner);
            itemOwnerWatcher->removeWatchedService(service);
        }
    }

    const SniItemHandle handle = store.findByCanonical(canonical);
    if (!handle.isValid()) {
        return;
    }
    if (std::find(unregisteringHandles.cbegin(), unregisteringHandles.cend(), handle) != unregisteringHandles.cend()) {
        return;
    }

    unregisteringHandles.push_back(handle);
    const QPointer<StatusNotifierHost> hostGuard(q);
    QPointer<StatusNotifierItem> object = findItemObject(handle);
    if (object) {
        Q_EMIT q->itemRemoved(object);
        if (!hostGuard) {
            return;
        }
    }
    std::erase(unregisteringHandles, handle);
    if (!store.isValid(handle)) {
        return;
    }

    RemovingSniItemEntry entry;
    entry.handle = handle;
    entry.hot = *store.hot(handle);
    entry.cold = *store.cold(handle);
    entry.object = object ? object : QPointer<StatusNotifierItem>(findItemObject(handle));

    if (entry.object) {
        Detail::ItemAccess::unbindHost(entry.object);
    }
    clearItemObject(handle);

    entry.next = removingHead;
    removingHead = &entry;
    store.removeItem(handle);

    dispatchItemModels([this, handle](StatusNotifierItemModel* model) {
        Detail::ItemModelObserverAccess::onItemRemoved(model, q, handle);
    });
    if (!hostGuard) {
        return;
    }
    removingHead = entry.next;

    Q_EMIT q->itemCountChanged();
    if (!hostGuard) {
        return;
    }
    if (entry.object) {
        entry.object->deleteLater();
    }
}

StatusNotifierHost::StatusNotifierHost(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(this))
{
    registerDBusTypes();
    d->activation = std::make_unique<PhosphorWayland::XdgActivation>(this);
    d->connectToWatcher();

    d->nameWatcher = new QDBusServiceWatcher(watcherService(), QDBusConnection::sessionBus(),
                                             QDBusServiceWatcher::WatchForRegistration, this);
    connect(d->nameWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this](const QString&) {
        if (d->watcher && d->watcher->isServiceOwner()) {
            qCDebug(lcSniHost) << "watcher name registered by our own promotion; keeping the promotion's seed";
            return;
        }
        d->registerHost();
    });

    d->registerHost();
}

StatusNotifierHost::~StatusNotifierHost()
{
    auto models = std::move(d->itemModels);
    d->itemModels.clear();
    for (const QPointer<StatusNotifierItemModel>& ptr : models) {
        if (!ptr.isNull() && ptr->host() == this) {
            Detail::ItemModelObserverAccess::onHostDestroyed(ptr.data(), this);
        }
    }
    for (Private::ObjectSlot& slot : d->itemObjects) {
        if (slot.item) {
            Detail::ItemAccess::unbindHost(slot.item);
        }
    }
    d->itemObjects.clear();

    if (!d->hostServiceName.isEmpty()) {
        auto bus = QDBusConnection::sessionBus();
        if (QDBusConnectionInterface* iface = bus.interface()) {
            iface->unregisterService(d->hostServiceName);
        }
    }
}

const SniItemStore& StatusNotifierHost::store() const noexcept
{
    return d->store;
}

QList<StatusNotifierItem*> StatusNotifierHost::items() const
{
    const auto handles = d->store.handles();
    QList<StatusNotifierItem*> result;
    result.reserve(static_cast<qsizetype>(handles.size()));
    for (const SniItemHandle h : handles) {
        if (StatusNotifierItem* obj = d->findItemObject(h)) {
            result.append(obj);
        }
    }
    return result;
}

int StatusNotifierHost::itemCount() const
{
    return static_cast<int>(d->store.count());
}

StatusNotifierItem* StatusNotifierHost::itemAt(int index) const
{
    const auto handles = d->store.handles();
    if (index < 0 || static_cast<std::size_t>(index) >= handles.size()) {
        return nullptr;
    }
    return d->findItemObject(handles[static_cast<std::size_t>(index)]);
}

void StatusNotifierHost::setActivationTokenSource(StatusNotifierItem::ActivationTokenSource source)
{
    d->tokenSource = std::move(source);
}

void StatusNotifierHost::_q_remoteItemRegistered(const QString& canonical)
{
    d->onItemRegistered(canonical);
}

void StatusNotifierHost::_q_remoteItemUnregistered(const QString& canonical)
{
    d->onItemUnregistered(canonical);
}

namespace Detail {

const SniItemStore& HostAccess::store(const StatusNotifierHost* host)
{
    return host->d->store;
}

void HostAccess::registerItemModel(StatusNotifierHost* host, StatusNotifierItemModel* model)
{
    if (!host || !model) {
        return;
    }
    auto& models = host->d->itemModels;
    std::erase_if(models, [](const QPointer<StatusNotifierItemModel>& ptr) {
        return ptr.isNull();
    });
    const bool already =
        std::any_of(models.cbegin(), models.cend(), [model](const QPointer<StatusNotifierItemModel>& p) {
            return p.data() == model;
        });
    if (!already) {
        models.emplace_back(model);
    }
}

void HostAccess::unregisterItemModel(StatusNotifierHost* host, StatusNotifierItemModel* model)
{
    if (!host || !model) {
        return;
    }
    std::erase_if(host->d->itemModels, [model](const QPointer<StatusNotifierItemModel>& ptr) {
        return ptr.isNull() || ptr.data() == model;
    });
}

StatusNotifierItem* HostAccess::itemObject(const StatusNotifierHost* host, SniItemHandle handle)
{
    return host ? host->d->findItemObject(handle) : nullptr;
}

const RemovingSniItemEntry* HostAccess::findRemovingItem(const StatusNotifierHost* host, SniItemHandle handle)
{
    if (!host) {
        return nullptr;
    }
    for (const RemovingSniItemEntry* e = host->d->removingHead; e != nullptr; e = e->next) {
        if (e->handle == handle) {
            return e;
        }
    }
    return nullptr;
}

void HostAccess::syncItemMetadata(StatusNotifierHost* host, SniItemHandle handle, const QString& id,
                                  const QString& title, const QString& category, StatusNotifierItem::Status status,
                                  const QString& toolTipTitle, const QString& toolTipBody, const QString& menuPath,
                                  bool itemIsMenu, bool valid, int32_t windowId, bool iconChanged)
{
    if (!host || !host->d->store.isValid(handle)) {
        return;
    }
    SniItemChangeMask mask = host->d->store.setMetadata(handle, id, title, category, status, toolTipTitle, toolTipBody,
                                                        menuPath, itemIsMenu, valid, windowId);
    if (iconChanged) {
        mask.bits |= SniItemChangeMask::Icon;
    }
    host->d->notifyModelsItemChanged(handle, mask);
}

void HostAccess::syncItemIcon(StatusNotifierHost* host, SniItemHandle handle, int32_t preferredIconSize)
{
    if (!host || !host->d->store.isValid(handle)) {
        return;
    }
    host->d->store.setPreferredIconSize(handle, preferredIconSize);
    host->d->notifyModelsItemChanged(handle, {SniItemChangeMask::Icon});
}

std::optional<QFuture<QString>> HostAccess::requestActivationToken(StatusNotifierHost* host, QWindow* window,
                                                                   const QString& appId)
{
    if (!host) {
        return std::nullopt;
    }
    if (host->d->tokenSource) {
        return host->d->tokenSource(window, appId);
    }
    if (host->d->activation && host->d->activation->isSupported()) {
        return host->d->activation->requestToken(window, appId);
    }
    return std::nullopt;
}

} // namespace Detail

} // namespace PhosphorServiceSni
