// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mprishost_p.h"

#include <QDBusObjectPath>
#include <QMetaMethod>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory_resource>

Q_LOGGING_CATEGORY(lcMprisHost, "phosphor.service.mpris.host")

namespace PhosphorServiceMpris {

void watchMprisPendingCall(const QDBusPendingCall& call, QObject* receiver, const QString& service, const char* tag,
                           std::function<void()> refused)
{
    auto* watcher = new QDBusPendingCallWatcher(call, receiver);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, receiver,
                     [service, tag, refused = std::move(refused)](QDBusPendingCallWatcher* w) {
                         w->deleteLater();
                         const QDBusPendingReply<> reply = *w;
                         if (reply.isError()) {
                             qCDebug(lcMprisPlayer) << tag << "failed for" << service << ":" << reply.error().message();
                             if (refused)
                                 refused();
                         }
                     });
}

void dbusMprisSetProperty(QDBusConnection& bus, QObject* receiver, const QString& service, const char* iface,
                          const char* prop, const QVariant& value, std::function<void()> refused)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(kPropsIface),
                                                      QStringLiteral("Set"));
    msg << QLatin1String(iface) << QLatin1String(prop) << QVariant::fromValue(QDBusVariant(value));
    watchMprisPendingCall(bus.asyncCall(msg), receiver, service, prop, std::move(refused));
}

void dbusMprisCall(QDBusConnection& bus, QObject* receiver, const QString& service, const char* iface,
                   const char* method)
{
    QDBusMessage msg =
        QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(iface), QLatin1String(method));
    watchMprisPendingCall(bus.asyncCall(msg), receiver, service, method);
}

void dbusMprisSeek(QDBusConnection& bus, QObject* receiver, const QString& service, qreal offsetSeconds)
{
    if (!std::isfinite(offsetSeconds) || std::abs(offsetSeconds) > MprisStore::kMaxSeekSeconds) {
        qCDebug(lcMprisPlayer) << "seek dropped: invalid offset" << offsetSeconds << "for" << service;
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(kPlayerIface),
                                                      QStringLiteral("Seek"));
    msg << static_cast<qint64>(offsetSeconds * 1e6);
    watchMprisPendingCall(bus.asyncCall(msg), receiver, service, "Seek");
}

void dbusMprisSetPosition(QDBusConnection& bus, QObject* receiver, const QString& service, const QString& trackId,
                          qreal absoluteSeconds)
{
    if (!std::isfinite(absoluteSeconds) || std::abs(absoluteSeconds) > MprisStore::kMaxSeekSeconds) {
        qCDebug(lcMprisPlayer) << "setPosition dropped: invalid value" << absoluteSeconds << "for" << service;
        return;
    }
    if (trackId.isEmpty()) {
        qCDebug(lcMprisPlayer) << "setPosition dropped: no trackId yet for" << service;
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(kPlayerIface),
                                                      QStringLiteral("SetPosition"));
    msg << QVariant::fromValue(QDBusObjectPath(trackId)) << static_cast<qint64>(absoluteSeconds * 1e6);
    watchMprisPendingCall(bus.asyncCall(msg), receiver, service, "SetPosition");
}

namespace {

template<typename Fn>
void dispatchModelsImpl(const MprisHost* owner, const std::vector<QPointer<MprisPlayerModel>>& models, Fn&& fn)
{
    if (!owner || models.empty())
        return;
    const QPointer<const MprisHost> hostGuard(owner);
    alignas(QPointer<MprisPlayerModel>) std::array<std::byte, 32 * sizeof(QPointer<MprisPlayerModel>)> stackBuf{};
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<QPointer<MprisPlayerModel>> snapshot(&arena);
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

constexpr MprisChangeFlags kModelVisibleChanges = MprisChangeIdentity | MprisChangePlaybackState | MprisChangeMetadata;

} // namespace

MprisPlayer* MprisHost::Private::facadeFor(MprisPlayerHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= facades.size() || !store.isAlive(handle))
        return nullptr;
    return facades[handle.index];
}

MprisPlayer* MprisHost::Private::ensureFacade(MprisPlayerHandle handle)
{
    const MprisPlayerCold* cold = store.cold(handle);
    if (!cold)
        return nullptr;
    if (handle.index >= facades.size())
        facades.resize(handle.index + 1, nullptr);
    if (!facades[handle.index])
        facades[handle.index] = new MprisPlayer(owner, handle, cold->serviceName, owner);
    return facades[handle.index];
}

MprisHost::Private::RemovingEntry* MprisHost::Private::findRemoving(MprisPlayerHandle handle) const noexcept
{
    for (RemovingEntry* cur = removingHead; cur != nullptr; cur = cur->prev) {
        if (cur->handle == handle)
            return cur;
    }
    return nullptr;
}

MprisPlayer* MprisHost::Private::ensureRemovingFacade(RemovingEntry* entry)
{
    if (!entry)
        return nullptr;
    if (!entry->facade) {
        auto* detached = new MprisPlayer(nullptr, {}, entry->cold.serviceName, owner);
        detached->attachDetachedSnapshot(entry->cold, entry->playbackState, entry->loopState, entry->positionUs,
                                         entry->lengthUs, entry->volume, entry->rate, entry->flags);
        entry->facade = detached;
    }
    return entry->facade.data();
}

void MprisHost::Private::clearFacadeSlot(MprisPlayerHandle handle, const MprisPlayer* expected) noexcept
{
    if (handle.index < facades.size() && facades[handle.index] == expected)
        facades[handle.index] = nullptr;
}

MprisPlayerHandle MprisHost::Private::firstPlayer() const noexcept
{
    for (const MprisPlayerHandle handle : store.ordered()) {
        if (store.playbackState(handle) == MprisPlaybackState::Playing)
            return handle;
    }
    return store.isEmpty() ? MprisPlayerHandle{} : store.handleAtRow(0);
}

void MprisHost::Private::setCurrent(MprisPlayerHandle handle)
{
    if (current == handle)
        return;
    current = handle;
    Q_EMIT owner->currentPlayerChanged();
}

void MprisHost::Private::addModel(MprisPlayerModel* model)
{
    if (!model)
        return;
    for (const auto& ptr : models) {
        if (ptr.data() == model)
            return;
    }
    models.emplace_back(model);
}

void MprisHost::Private::removeModel(MprisPlayerModel* model) noexcept
{
    std::erase_if(models, [model](const QPointer<MprisPlayerModel>& ptr) {
        return ptr.isNull() || ptr.data() == model;
    });
}

void MprisHost::Private::syncTimers()
{
    if (store.playingCount() > 0) {
        if (!positionTimer.isActive())
            positionTimer.start(kPositionPollMs);
    } else if (positionTimer.isActive()) {
        positionTimer.stop();
    }

    if (busConnected && store.artRetryPendingCount() > 0) {
        if (!artRetryTimer.isActive())
            artRetryTimer.start(kArtRetryPollMs);
    } else if (artRetryTimer.isActive()) {
        artRetryTimer.stop();
    }
}

void MprisHost::Private::sendGetAll(MprisPlayerHandle handle, const QString& service, bool isRoot, bool clearRefresh)
{
    const char* iface = isRoot ? kRootIface : kPlayerIface;
    QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(kPropsIface),
                                                      QStringLiteral("GetAll"));
    msg << QLatin1String(iface);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                     [this, handle, service, isRoot, clearRefresh](QDBusPendingCallWatcher* call) {
                         call->deleteLater();
                         if (!store.isAlive(handle))
                             return;
                         if (clearRefresh) {
                             if (isRoot)
                                 store.finishRootRefresh(handle);
                             else
                                 store.finishPlayerRefresh(handle);
                         }

                         const QDBusPendingReply<QVariantMap> reply = *call;
                         if (reply.isError()) {
                             qCDebug(lcMprisPlayer) << "GetAll failed for" << service << ":" << reply.error().message();
                             return;
                         }

                         const MprisChangeFlags changes = isRoot ? store.applyRoot(handle, reply.value())
                                                                 : store.applyPlayer(handle, reply.value(), true);
                         syncTimers();
                         dispatchChanges(handle, changes);
                     });
}

void MprisHost::Private::sendGetPosition(MprisPlayerHandle handle, const QString& service)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, QLatin1String(kMprisPath), QLatin1String(kPropsIface),
                                                      QStringLiteral("Get"));
    msg << QLatin1String(kPlayerIface) << QStringLiteral("Position");
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (!store.isAlive(handle))
            return;
        const QDBusPendingReply<QDBusVariant> reply = *call;
        if (reply.isError())
            return;
        const int64_t newPos = reply.value().variant().toLongLong();
        if (store.applyPosition(handle, newPos))
            dispatchChanges(handle, MprisChangePosition);
    });
}

void MprisHost::Private::sendGetNameOwner(MprisPlayerHandle handle, const QString& service)
{
    QDBusMessage msg =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    msg << service;
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this, handle](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (!store.isAlive(handle))
            return;
        const QDBusPendingReply<QString> reply = *call;
        if (reply.isError())
            return;
        store.setBusOwner(handle, reply.value());
    });
}

void MprisHost::Private::addService(const QString& service, const QString& busOwner)
{
    const MprisPlayerHandle handle = store.addPlayer(service, busOwner);
    if (!handle.isValid())
        return;

    if (handle.index >= facades.size())
        facades.resize(handle.index + 1, nullptr);

    syncTimers();

    qCDebug(lcMprisHost) << "Player added:" << service;

    if (busConnected) {
        if (busOwner.isEmpty())
            sendGetNameOwner(handle, service);
        sendGetAll(handle, service, true, false);
        sendGetAll(handle, service, false, false);
    }

    const QPointer<MprisHost> hostGuard(owner);
    dispatchModelsImpl(owner, models, [handle](MprisPlayerModel* model) {
        model->onHandleAdded(handle);
    });
    if (!hostGuard)
        return;

    static const QMetaMethod kPlayerAddedSignal = QMetaMethod::fromSignal(&MprisHost::playerAdded);
    if (owner->isSignalConnected(kPlayerAddedSignal) && store.isAlive(handle)) {
        if (MprisPlayer* facade = ensureFacade(handle)) {
            Q_EMIT owner->playerAdded(facade);
            if (!hostGuard)
                return;
        }
    }
    if (!store.isAlive(current)) {
        setCurrent(firstPlayer());
        if (!hostGuard)
            return;
    }
    Q_EMIT owner->playerCountChanged();
}

void MprisHost::Private::removeService(const QString& service)
{
    const MprisPlayerHandle handle = store.findByService(service);
    if (!handle.isValid())
        return;

    const uint32_t row = store.rowOf(handle);
    qCDebug(lcMprisHost) << "Player removed:" << service;

    MprisPlayer* rawFacade = facadeFor(handle);
    static const QMetaMethod kPlayerRemovedSignal = QMetaMethod::fromSignal(&MprisHost::playerRemoved);
    if (!rawFacade && owner->isSignalConnected(kPlayerRemovedSignal))
        rawFacade = ensureFacade(handle);

    if (rawFacade) {
        facades[handle.index] = nullptr;
        rawFacade->detachWithSnapshot(store, handle);
    }
    QPointer<MprisPlayer> facadeGuard(rawFacade);

    // Keep a transient stack snapshot while models emit rowsAboutToBeRemoved so
    // MprisPlayerModel::data() can still serve every role for the removing row.
    RemovingEntry removingEntry;
    bool hasRemovingEntry = false;
    if (!models.empty()) {
        const uint32_t dense = store.resolveAliveDense(handle);
        if (dense != MprisPlayerHandle::kInvalidIndex) {
            removingEntry.handle = handle;
            removingEntry.cold = store.coldAtDense(dense);
            removingEntry.playbackState = store.playbackStateAtDense(dense);
            removingEntry.loopState = store.loopStateAtDense(dense);
            removingEntry.positionUs = store.positionUsAtDense(dense);
            removingEntry.lengthUs = store.lengthUsAtDense(dense);
            removingEntry.volume = store.volumeAtDense(dense);
            removingEntry.rate = store.rateAtDense(dense);
            removingEntry.flags = store.flagsAtDense(dense);
            removingEntry.facade = facadeGuard;
            hasRemovingEntry = true;
        }
    }

    // Remove from store before emitting signals so observers and ownership transfers see the detached state.
    store.removePlayer(handle);
    syncTimers();

    const QPointer<MprisHost> hostGuard(owner);
    if (hasRemovingEntry) {
        removingEntry.prev = removingHead;
        removingHead = &removingEntry;
        dispatchModelsImpl(owner, models, [handle, row](MprisPlayerModel* model) {
            model->onHandleRemoved(handle, row);
        });
        if (!hostGuard)
            return;
        removingHead = removingEntry.prev;
        if (!facadeGuard && removingEntry.facade)
            facadeGuard = removingEntry.facade;
    }

    if (!store.isAlive(current)) {
        setCurrent(firstPlayer());
        if (!hostGuard)
            return;
    }
    if (facadeGuard) {
        Q_EMIT owner->playerRemoved(facadeGuard.data());
        if (!hostGuard)
            return;
    }
    Q_EMIT owner->playerCountChanged();
    if (facadeGuard)
        facadeGuard->deleteLater();
}

void MprisHost::Private::dispatchChanges(MprisPlayerHandle handle, MprisChangeFlags changes)
{
    if (changes == MprisChangeNone)
        return;

    const QPointer<MprisHost> hostGuard(owner);
    // First, so that an observer of the playback sees the new current player,
    // and its own selection stays.
    if ((changes & MprisChangePlaybackState) != 0 && store.playbackState(handle) == MprisPlaybackState::Playing
        && store.playbackState(current) != MprisPlaybackState::Playing) {
        setCurrent(handle);
        if (!hostGuard)
            return;
    }
    if (MprisPlayer* facade = facadeFor(handle)) {
        facade->emitChanges(changes);
        if (!hostGuard)
            return;
    }

    if ((changes & kModelVisibleChanges) != 0 && store.isAlive(handle)) {
        const uint32_t rowHint = store.rowOf(handle);
        dispatchModelsImpl(owner, models, [handle, rowHint, changes](MprisPlayerModel* model) {
            model->onHandleChanged(handle, rowHint, changes);
        });
    }
}

void MprisHost::Private::applyPropertiesChanged(MprisPlayerHandle handle, const QString& iface,
                                                const QVariantMap& changed, const QStringList& invalidated)
{
    const MprisPlayerCold* cold = store.cold(handle);
    if (!cold)
        return;
    const QString service = cold->serviceName;

    if (iface == QLatin1String(kRootIface)) {
        const MprisChangeFlags changes = store.applyRoot(handle, changed);
        if (!invalidated.isEmpty() && busConnected && store.tryBeginRootRefresh(handle))
            sendGetAll(handle, service, true, true);
        dispatchChanges(handle, changes);
    } else if (iface == QLatin1String(kPlayerIface)) {
        const MprisChangeFlags changes = store.applyPlayer(handle, changed, false);
        syncTimers();
        if (!invalidated.isEmpty() && busConnected && store.tryBeginPlayerRefresh(handle))
            sendGetAll(handle, service, false, true);
        dispatchChanges(handle, changes);
    }
}

void MprisHost::Private::applySeeked(MprisPlayerHandle handle, int64_t posUs)
{
    if (store.applySeeked(handle, posUs))
        dispatchChanges(handle, MprisChangePosition);
}

void MprisHost::Private::setOptimisticVolume(MprisPlayerHandle handle, qreal volume)
{
    const MprisPlayerCold* cold = store.cold(handle);
    if (!cold)
        return;
    const QString service = cold->serviceName;
    const MprisVolumeUpdate update = store.setOptimisticVolume(handle, volume);
    if (!update.valid)
        return;
    // Issue D-Bus write before emitting volumeChanged so re-entrant writes preserve bus order.
    dbusMprisSetProperty(bus, owner, service, kPlayerIface, "Volume", update.clamped, [this, handle, service] {
        if (store.tryBeginPlayerRefresh(handle))
            sendGetAll(handle, service, false, true);
    });
    if (update.changed)
        dispatchChanges(handle, MprisChangeVolume);
}

void MprisHost::Private::onPositionTimerTick()
{
    alignas(MprisPlayerHandle) std::array<std::byte, 64 * sizeof(MprisPlayerHandle)> changedBuf{};
    alignas(MprisPlayerHandle) std::array<std::byte, 64 * sizeof(MprisPlayerHandle)> resyncBuf{};
    std::pmr::monotonic_buffer_resource changedArena(changedBuf.data(), changedBuf.size());
    std::pmr::monotonic_buffer_resource resyncArena(resyncBuf.data(), resyncBuf.size());
    std::pmr::vector<MprisPlayerHandle> changed(&changedArena);
    std::pmr::vector<MprisPlayerHandle> resync(&resyncArena);

    store.tickPositions(changed, resync);
    syncTimers();

    const QPointer<MprisHost> hostGuard(owner);
    for (const MprisPlayerHandle handle : changed) {
        if (!hostGuard)
            return;
        if (store.isAlive(handle))
            dispatchChanges(handle, MprisChangePosition);
    }
    if (!hostGuard)
        return;
    if (busConnected) {
        for (const MprisPlayerHandle handle : resync) {
            if (const MprisPlayerCold* cold = store.cold(handle))
                sendGetPosition(handle, cold->serviceName);
        }
    }
}

void MprisHost::Private::onArtRetryTimerTick()
{
    if (!busConnected) {
        syncTimers();
        return;
    }

    alignas(MprisPlayerHandle) std::array<std::byte, 64 * sizeof(MprisPlayerHandle)> retryBuf{};
    std::pmr::monotonic_buffer_resource retryArena(retryBuf.data(), retryBuf.size());
    std::pmr::vector<MprisPlayerHandle> refreshNeeded(&retryArena);

    store.tickArtRetries(kArtRetryPollMs, refreshNeeded);
    syncTimers();

    for (const MprisPlayerHandle handle : refreshNeeded) {
        if (const MprisPlayerCold* cold = store.cold(handle))
            sendGetAll(handle, cold->serviceName, false, true);
    }
}

void MprisHost::Private::detachAllFacades()
{
    for (MprisPlayer*& facade : facades) {
        if (facade) {
            facade->detachFromHost();
            facade = nullptr;
        }
    }
}

void MprisHost::Private::notifyHostDestroyed()
{
    dispatchModelsImpl(owner, models, [](MprisPlayerModel* model) {
        model->onHostDestroyed();
    });
    models.clear();
}

MprisHost::MprisHost(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->positionTimer.setSingleShot(false);
    connect(&d->positionTimer, &QTimer::timeout, this, [this]() {
        d->onPositionTimerTick();
    });
    d->artRetryTimer.setSingleShot(false);
    connect(&d->artRetryTimer, &QTimer::timeout, this, [this]() {
        d->onArtRetryTimerTick();
    });

    if (!d->bus.isConnected()) {
        qCInfo(lcMprisHost) << "Session bus is unavailable. MprisHost stays inert.";
        return;
    }
    d->busConnected = true;

    const bool subscribed =
        d->bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"), this,
                       SLOT(_q_nameOwnerChanged(QString, QString, QString)));
    if (!subscribed) {
        qCWarning(lcMprisHost) << "NameOwnerChanged subscription failed. MprisHost detects no new players.";
    }

    const bool propsOk = d->bus.connect(QString(), QLatin1String(kMprisPath), QLatin1String(kPropsIface),
                                        QStringLiteral("PropertiesChanged"), this,
                                        SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
    if (!propsOk) {
        qCWarning(lcMprisHost) << "PropertiesChanged subscription failed. MprisHost receives no player updates.";
    }

    const bool seekedOk = d->bus.connect(QString(), QLatin1String(kMprisPath), QLatin1String(kPlayerIface),
                                         QStringLiteral("Seeked"), this, SLOT(_q_onSeeked(qlonglong, QDBusMessage)));
    if (!seekedOk) {
        qCWarning(lcMprisHost) << "Seeked subscription failed. MprisHost receives no seek signals.";
    }

    QDBusMessage listMsg =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto* watcher = new QDBusPendingCallWatcher(d->bus.asyncCall(listMsg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        const QDBusPendingReply<QStringList> reply = *call;
        if (reply.isError()) {
            qCWarning(lcMprisHost) << "ListNames failed:" << reply.error().message();
            return;
        }
        const QPointer<MprisHost> hostGuard(this);
        const QStringList services = reply.value();
        for (const QString& service : services) {
            if (!hostGuard)
                return;
            d->addService(service);
        }
    });
}

MprisHost::~MprisHost()
{
    d->positionTimer.stop();
    d->artRetryTimer.stop();
    d->notifyHostDestroyed();
    d->detachAllFacades();
}

void MprisHost::_q_nameOwnerChanged(const QString& service, const QString& oldOwner, const QString& newOwner)
{
    if (!MprisStore::isValidServiceName(service))
        return;
    const QPointer<MprisHost> hostGuard(this);
    if (newOwner.isEmpty()) {
        d->removeService(service);
    } else if (oldOwner.isEmpty()) {
        d->addService(service, newOwner);
    } else {
        // The same player with another connection, so a selection stays.
        const bool wasCurrent = d->store.isAlive(d->current) && d->store.findByService(service) == d->current;
        d->removeService(service);
        if (!hostGuard)
            return;
        d->addService(service, newOwner);
        if (!hostGuard || !wasCurrent)
            return;
        if (const MprisPlayerHandle handle = d->store.findByService(service); handle.isValid())
            d->setCurrent(handle);
    }
}

void MprisHost::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed, const QStringList& invalidated,
                                       const QDBusMessage& msg)
{
    const QString sender = msg.service();
    if (sender.isEmpty())
        return;

    alignas(MprisPlayerHandle) std::array<std::byte, 16 * sizeof(MprisPlayerHandle)> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<MprisPlayerHandle> matches(&arena);
    d->store.collectByBusOwner(sender, matches);

    const QPointer<MprisHost> hostGuard(this);
    for (const MprisPlayerHandle handle : matches) {
        if (!hostGuard)
            return;
        if (d->store.isAlive(handle))
            d->applyPropertiesChanged(handle, iface, changed, invalidated);
    }
}

void MprisHost::_q_onSeeked(qlonglong position, const QDBusMessage& msg)
{
    const QString sender = msg.service();
    if (sender.isEmpty())
        return;

    alignas(MprisPlayerHandle) std::array<std::byte, 16 * sizeof(MprisPlayerHandle)> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<MprisPlayerHandle> matches(&arena);
    d->store.collectByBusOwner(sender, matches);

    const QPointer<MprisHost> hostGuard(this);
    for (const MprisPlayerHandle handle : matches) {
        if (!hostGuard)
            return;
        if (d->store.isAlive(handle))
            d->applySeeked(handle, static_cast<int64_t>(position));
    }
}

int MprisHost::playerCount() const
{
    return static_cast<int>(d->store.count());
}

QList<MprisPlayer*> MprisHost::players() const
{
    const auto& order = d->store.ordered();
    QList<MprisPlayer*> result;
    result.reserve(static_cast<qsizetype>(order.size()));
    for (const MprisPlayerHandle handle : order) {
        if (MprisPlayer* facade = d->ensureFacade(handle))
            result.append(facade);
    }
    return result;
}

MprisPlayer* MprisHost::playerAt(int index) const
{
    if (index < 0 || static_cast<uint32_t>(index) >= d->store.count())
        return nullptr;
    const MprisPlayerHandle handle = d->store.handleAtRow(static_cast<uint32_t>(index));
    return d->ensureFacade(handle);
}

MprisPlayer* MprisHost::currentPlayer() const
{
    return d->ensureFacade(d->current);
}

void MprisHost::setCurrentPlayer(MprisPlayer* player)
{
    if (!player)
        return;
    const MprisPlayerHandle handle = d->store.findByService(player->serviceName());
    if (d->facadeFor(handle) == player)
        d->setCurrent(handle);
}

const MprisStore& MprisHost::store() const noexcept
{
    return d->store;
}

} // namespace PhosphorServiceMpris
