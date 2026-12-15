// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mprishost_p.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QPointer>
#include <QTimer>

#include <array>
#include <cstddef>
#include <memory_resource>

Q_LOGGING_CATEGORY(lcMprisPlayer, "phosphor.service.mpris.player")

namespace PhosphorServiceMpris {

static_assert(static_cast<int>(MprisPlaybackState::Stopped) == static_cast<int>(MprisPlayer::Stopped));
static_assert(static_cast<int>(MprisPlaybackState::Playing) == static_cast<int>(MprisPlayer::Playing));
static_assert(static_cast<int>(MprisPlaybackState::Paused) == static_cast<int>(MprisPlayer::Paused));
static_assert(static_cast<int>(MprisLoopState::LoopNone) == static_cast<int>(MprisPlayer::LoopNone));
static_assert(static_cast<int>(MprisLoopState::LoopTrack) == static_cast<int>(MprisPlayer::LoopTrack));
static_assert(static_cast<int>(MprisLoopState::LoopPlaylist) == static_cast<int>(MprisPlayer::LoopPlaylist));

namespace {

struct DetachedSnapshot
{
    MprisPlayerCold cold;
    MprisPlaybackState playbackState = MprisPlaybackState::Stopped;
    MprisLoopState loopState = MprisLoopState::LoopNone;
    int64_t positionUs = 0;
    int64_t lengthUs = 0;
    double volume = 0.0;
    double rate = 1.0;
    uint16_t flags = MprisCapNone;
};

struct StandaloneState
{
    MprisStore store;
    MprisPlayerHandle handle;
    QDBusConnection bus = QDBusConnection::sessionBus();
    QTimer positionTimer;
    QTimer artRetryTimer;
    bool busConnected = false;

    void syncTimers()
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
};

} // namespace

class MprisPlayer::Private
{
public:
    MprisPlayer* owner = nullptr;
    MprisHost::Private* host = nullptr;
    MprisPlayerHandle handle;
    QString serviceName;
    std::unique_ptr<StandaloneState> standalone;
    std::unique_ptr<DetachedSnapshot> detached;

    [[nodiscard]] const MprisStore* activeStore(MprisPlayerHandle& outHandle) const noexcept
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

    [[nodiscard]] QDBusConnection* activeBus() noexcept
    {
        if (host && handle.isValid())
            return &host->bus;
        if (standalone && standalone->handle.isValid() && standalone->busConnected)
            return &standalone->bus;
        return nullptr;
    }

    void standaloneGetAll(bool isRoot, bool clearRefresh)
    {
        if (!standalone || !standalone->busConnected || !standalone->handle.isValid())
            return;
        const char* iface = isRoot ? kRootIface : kPlayerIface;
        QDBusMessage msg = QDBusMessage::createMethodCall(serviceName, QLatin1String(kMprisPath),
                                                          QLatin1String(kPropsIface), QStringLiteral("GetAll"));
        msg << QLatin1String(iface);
        auto* watcher = new QDBusPendingCallWatcher(standalone->bus.asyncCall(msg), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, isRoot, clearRefresh](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             if (!standalone)
                                 return;
                             const MprisPlayerHandle h = standalone->handle;
                             if (clearRefresh) {
                                 if (isRoot)
                                     standalone->store.finishRootRefresh(h);
                                 else
                                     standalone->store.finishPlayerRefresh(h);
                             }

                             const QDBusPendingReply<QVariantMap> reply = *call;
                             if (reply.isError()) {
                                 qCDebug(lcMprisPlayer)
                                     << "GetAll failed for" << serviceName << ":" << reply.error().message();
                                 return;
                             }
                             const MprisChangeFlags changes = isRoot
                                 ? standalone->store.applyRoot(h, reply.value())
                                 : standalone->store.applyPlayer(h, reply.value(), true);
                             standalone->syncTimers();
                             owner->emitChanges(changes);
                         });
    }

    void standaloneGetPosition()
    {
        if (!standalone || !standalone->busConnected)
            return;
        QDBusMessage msg = QDBusMessage::createMethodCall(serviceName, QLatin1String(kMprisPath),
                                                          QLatin1String(kPropsIface), QStringLiteral("Get"));
        msg << QLatin1String(kPlayerIface) << QStringLiteral("Position");
        auto* watcher = new QDBusPendingCallWatcher(standalone->bus.asyncCall(msg), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            if (!standalone)
                return;
            const QDBusPendingReply<QDBusVariant> reply = *call;
            if (reply.isError())
                return;
            const int64_t newPos = reply.value().variant().toLongLong();
            if (standalone->store.applyPosition(standalone->handle, newPos))
                owner->emitChanges(MprisChangePosition);
        });
    }
};

MprisPlayer::MprisPlayer(MprisHost* host, MprisPlayerHandle handle, const QString& serviceName, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->host = host ? host->d.get() : nullptr;
    d->handle = handle;
    d->serviceName = serviceName;
}

MprisPlayer::MprisPlayer(const QString& serviceName, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->serviceName = serviceName;
    d->standalone = std::make_unique<StandaloneState>();
    d->standalone->store.reserve(1);
    d->standalone->handle = d->standalone->store.addPlayer(serviceName);
    d->standalone->busConnected = d->standalone->bus.isConnected();

    d->standalone->positionTimer.setSingleShot(false);
    connect(&d->standalone->positionTimer, &QTimer::timeout, this, [this]() {
        if (!d->standalone)
            return;
        alignas(MprisPlayerHandle) std::array<std::byte, 4 * sizeof(MprisPlayerHandle)> changedBuf{};
        alignas(MprisPlayerHandle) std::array<std::byte, 4 * sizeof(MprisPlayerHandle)> resyncBuf{};
        std::pmr::monotonic_buffer_resource changedArena(changedBuf.data(), changedBuf.size());
        std::pmr::monotonic_buffer_resource resyncArena(resyncBuf.data(), resyncBuf.size());
        std::pmr::vector<MprisPlayerHandle> changed(&changedArena);
        std::pmr::vector<MprisPlayerHandle> resync(&resyncArena);

        d->standalone->store.tickPositions(changed, resync);
        d->standalone->syncTimers();
        const QPointer<MprisPlayer> selfGuard(this);
        if (!changed.empty()) {
            emitChanges(MprisChangePosition);
            if (!selfGuard)
                return;
        }
        if (!resync.empty())
            d->standaloneGetPosition();
    });

    d->standalone->artRetryTimer.setSingleShot(false);
    connect(&d->standalone->artRetryTimer, &QTimer::timeout, this, [this]() {
        if (!d->standalone || !d->standalone->busConnected) {
            if (d->standalone)
                d->standalone->syncTimers();
            return;
        }
        alignas(MprisPlayerHandle) std::array<std::byte, 4 * sizeof(MprisPlayerHandle)> retryBuf{};
        std::pmr::monotonic_buffer_resource retryArena(retryBuf.data(), retryBuf.size());
        std::pmr::vector<MprisPlayerHandle> refreshNeeded(&retryArena);
        d->standalone->store.tickArtRetries(kArtRetryPollMs, refreshNeeded);
        d->standalone->syncTimers();
        if (!refreshNeeded.empty())
            d->standaloneGetAll(false, true);
    });

    if (d->standalone->busConnected && d->standalone->handle.isValid()) {
        const bool propsOk = d->standalone->bus.connect(
            serviceName, QLatin1String(kMprisPath), QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"),
            this, SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
        if (!propsOk)
            qCWarning(lcMprisPlayer) << "PropertiesChanged subscription failed for" << serviceName;

        const bool seekedOk =
            d->standalone->bus.connect(serviceName, QLatin1String(kMprisPath), QLatin1String(kPlayerIface),
                                       QStringLiteral("Seeked"), this, SLOT(_q_onSeeked(qlonglong)));
        if (!seekedOk)
            qCWarning(lcMprisPlayer) << "Seeked subscription failed for" << serviceName;

        d->standaloneGetAll(true, false);
        d->standaloneGetAll(false, false);
    }

    d->standalone->syncTimers();
}

MprisPlayer::~MprisPlayer()
{
    if (d->host && d->handle.isValid())
        d->host->clearFacadeSlot(d->handle, this);
}

void MprisPlayer::detachWithSnapshot(const MprisStore& store, MprisPlayerHandle handle)
{
    const uint32_t dense = store.resolveAliveDense(handle);
    if (dense != MprisPlayerHandle::kInvalidIndex) {
        attachDetachedSnapshot(store.coldAtDense(dense), store.playbackStateAtDense(dense),
                               store.loopStateAtDense(dense), store.positionUsAtDense(dense),
                               store.lengthUsAtDense(dense), store.volumeAtDense(dense), store.rateAtDense(dense),
                               store.flagsAtDense(dense));
    }
    d->host = nullptr;
    d->handle = {};
}

void MprisPlayer::attachDetachedSnapshot(const MprisPlayerCold& cold, MprisPlaybackState playbackState,
                                         MprisLoopState loopState, int64_t positionUs, int64_t lengthUs, double volume,
                                         double rate, uint16_t flags)
{
    auto snap = std::make_unique<DetachedSnapshot>();
    snap->cold = cold;
    snap->playbackState = playbackState;
    snap->loopState = loopState;
    snap->positionUs = positionUs;
    snap->lengthUs = lengthUs;
    snap->volume = volume;
    snap->rate = rate;
    snap->flags = flags;
    d->detached = std::move(snap);
}

void MprisPlayer::detachFromHost() noexcept
{
    d->host = nullptr;
    d->handle = {};
}

void MprisPlayer::emitChanges(MprisChangeFlags changes)
{
    if (changes == MprisChangeNone)
        return;
    if (changes == MprisChangePosition) {
        Q_EMIT positionChanged();
        return;
    }

    const QPointer<MprisPlayer> guard(this);
    if ((changes & MprisChangeIdentity) != 0) {
        Q_EMIT identityChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeDesktopEntry) != 0) {
        Q_EMIT desktopEntryChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangePlaybackState) != 0) {
        Q_EMIT playbackStateChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeMetadata) != 0) {
        Q_EMIT metadataChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangePosition) != 0) {
        Q_EMIT positionChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeVolume) != 0) {
        Q_EMIT volumeChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeRate) != 0) {
        Q_EMIT rateChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeLoopState) != 0) {
        Q_EMIT loopStateChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeShuffle) != 0) {
        Q_EMIT shuffleChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanPlay) != 0) {
        Q_EMIT canPlayChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanPause) != 0) {
        Q_EMIT canPauseChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanSeek) != 0) {
        Q_EMIT canSeekChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanGoNext) != 0) {
        Q_EMIT canGoNextChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanGoPrevious) != 0) {
        Q_EMIT canGoPreviousChanged();
        if (!guard)
            return;
    }
    if ((changes & MprisChangeCanControl) != 0) {
        Q_EMIT canControlChanged();
    }
}

QString MprisPlayer::identity() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->identity;
    }
    return d->detached ? d->detached->cold.identity : QString();
}

QString MprisPlayer::desktopEntry() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->desktopEntry;
    }
    return d->detached ? d->detached->cold.desktopEntry : QString();
}

QString MprisPlayer::serviceName() const
{
    return d->serviceName;
}

MprisPlayer::PlaybackState MprisPlayer::playbackState() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto s = store->playbackState(h))
            return static_cast<PlaybackState>(*s);
    }
    return d->detached ? static_cast<PlaybackState>(d->detached->playbackState) : Stopped;
}

bool MprisPlayer::isPlaying() const
{
    return playbackState() == Playing;
}

QString MprisPlayer::trackTitle() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->trackTitle;
    }
    return d->detached ? d->detached->cold.trackTitle : QString();
}

QString MprisPlayer::trackArtist() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->trackArtist;
    }
    return d->detached ? d->detached->cold.trackArtist : QString();
}

QString MprisPlayer::trackAlbum() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->trackAlbum;
    }
    return d->detached ? d->detached->cold.trackAlbum : QString();
}

QString MprisPlayer::trackArtUrl() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            return c->trackArtUrl;
    }
    return d->detached ? d->detached->cold.trackArtUrl : QString();
}

qreal MprisPlayer::position() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto pos = store->positionUs(h))
            return static_cast<qreal>(*pos) / 1e6;
    }
    return d->detached ? static_cast<qreal>(d->detached->positionUs) / 1e6 : 0.0;
}

qreal MprisPlayer::length() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto len = store->lengthUs(h))
            return static_cast<qreal>(*len) / 1e6;
    }
    return d->detached ? static_cast<qreal>(d->detached->lengthUs) / 1e6 : 0.0;
}

qreal MprisPlayer::volume() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto v = store->volume(h))
            return *v;
    }
    return d->detached ? d->detached->volume : 0.0;
}

qreal MprisPlayer::rate() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto r = store->rate(h))
            return *r;
    }
    return d->detached ? d->detached->rate : 1.0;
}

MprisPlayer::LoopState MprisPlayer::loopState() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto l = store->loopState(h))
            return static_cast<LoopState>(*l);
    }
    return d->detached ? static_cast<LoopState>(d->detached->loopState) : LoopNone;
}

bool MprisPlayer::shuffle() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapShuffle) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapShuffle) != 0 : false;
}

bool MprisPlayer::canPlay() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanPlay) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanPlay) != 0 : false;
}

bool MprisPlayer::canPause() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanPause) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanPause) != 0 : false;
}

bool MprisPlayer::canSeek() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanSeek) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanSeek) != 0 : false;
}

bool MprisPlayer::canGoNext() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanGoNext) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanGoNext) != 0 : false;
}

bool MprisPlayer::canGoPrevious() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanGoPrevious) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanGoPrevious) != 0 : false;
}

bool MprisPlayer::canControl() const
{
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const auto caps = store->capabilities(h))
            return (*caps & MprisCapCanControl) != 0;
    }
    return d->detached ? (d->detached->flags & MprisCapCanControl) != 0 : false;
}

void MprisPlayer::setVolume(qreal v)
{
    if (d->host && d->handle.isValid()) {
        d->host->setOptimisticVolume(d->handle, v);
        return;
    }
    if (d->standalone && d->standalone->handle.isValid()) {
        const MprisVolumeUpdate update = d->standalone->store.setOptimisticVolume(d->standalone->handle, v);
        if (!update.valid)
            return;
        if (d->standalone->busConnected)
            dbusMprisSetProperty(d->standalone->bus, this, d->serviceName, kPlayerIface, "Volume", update.clamped);
        if (update.changed)
            emitChanges(MprisChangeVolume);
    }
}

void MprisPlayer::setShuffle(bool s)
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisSetProperty(*bus, this, d->serviceName, kPlayerIface, "Shuffle", s);
}

void MprisPlayer::setLoopState(LoopState state)
{
    QString str = QStringLiteral("None");
    if (state == LoopTrack)
        str = QStringLiteral("Track");
    else if (state == LoopPlaylist)
        str = QStringLiteral("Playlist");
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisSetProperty(*bus, this, d->serviceName, kPlayerIface, "LoopStatus", str);
}

void MprisPlayer::play()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "Play");
}

void MprisPlayer::pause()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "Pause");
}

void MprisPlayer::stop()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "Stop");
}

void MprisPlayer::togglePlaying()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "PlayPause");
}

void MprisPlayer::next()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "Next");
}

void MprisPlayer::previous()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kPlayerIface, "Previous");
}

void MprisPlayer::seek(qreal offsetSeconds)
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisSeek(*bus, this, d->serviceName, offsetSeconds);
}

void MprisPlayer::setPosition(qreal absoluteSeconds)
{
    QDBusConnection* bus = d->activeBus();
    if (!bus)
        return;
    QString trackId;
    MprisPlayerHandle h;
    if (const MprisStore* store = d->activeStore(h)) {
        if (const MprisPlayerCold* c = store->cold(h))
            trackId = c->trackId;
    }
    dbusMprisSetPosition(*bus, this, d->serviceName, trackId, absoluteSeconds);
}

void MprisPlayer::raise()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kRootIface, "Raise");
}

void MprisPlayer::quit()
{
    if (QDBusConnection* bus = d->activeBus())
        dbusMprisCall(*bus, this, d->serviceName, kRootIface, "Quit");
}

void MprisPlayer::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                         const QStringList& invalidated)
{
    if (d->host && d->handle.isValid()) {
        d->host->applyPropertiesChanged(d->handle, iface, changed, invalidated);
        return;
    }
    if (!d->standalone || !d->standalone->handle.isValid())
        return;

    const MprisPlayerHandle h = d->standalone->handle;
    if (iface == QLatin1String(kRootIface)) {
        const MprisChangeFlags changes = d->standalone->store.applyRoot(h, changed);
        if (!invalidated.isEmpty() && d->standalone->busConnected && d->standalone->store.tryBeginRootRefresh(h))
            d->standaloneGetAll(true, true);
        emitChanges(changes);
    } else if (iface == QLatin1String(kPlayerIface)) {
        const MprisChangeFlags changes = d->standalone->store.applyPlayer(h, changed, false);
        d->standalone->syncTimers();
        if (!invalidated.isEmpty() && d->standalone->busConnected && d->standalone->store.tryBeginPlayerRefresh(h))
            d->standaloneGetAll(false, true);
        emitChanges(changes);
    }
}

void MprisPlayer::_q_onSeeked(qlonglong position)
{
    if (d->host && d->handle.isValid()) {
        d->host->applySeeked(d->handle, static_cast<int64_t>(position));
        return;
    }
    if (d->standalone && d->standalone->handle.isValid()) {
        if (d->standalone->store.applySeeked(d->standalone->handle, static_cast<int64_t>(position)))
            emitChanges(MprisChangePosition);
    }
}

} // namespace PhosphorServiceMpris
