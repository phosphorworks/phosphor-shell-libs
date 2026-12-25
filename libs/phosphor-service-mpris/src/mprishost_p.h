// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisPlayerModel.h>
#include <PhosphorServiceMpris/MprisStore.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLoggingCategory>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <vector>

Q_DECLARE_LOGGING_CATEGORY(lcMprisHost)
Q_DECLARE_LOGGING_CATEGORY(lcMprisPlayer)

namespace PhosphorServiceMpris {

inline constexpr auto kMprisPath = "/org/mpris/MediaPlayer2";
inline constexpr auto kPlayerIface = "org.mpris.MediaPlayer2.Player";
inline constexpr auto kRootIface = "org.mpris.MediaPlayer2";
inline constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
inline constexpr int kPositionPollMs = 1000;
inline constexpr uint16_t kArtRetryPollMs = 500;

/// @p refused runs when the call fails and @p receiver is still there.
void watchMprisPendingCall(const QDBusPendingCall& call, QObject* receiver, const QString& service, const char* tag,
                           std::function<void()> refused = {});
void dbusMprisSetProperty(QDBusConnection& bus, QObject* receiver, const QString& service, const char* iface,
                          const char* prop, const QVariant& value, std::function<void()> refused = {});
void dbusMprisCall(QDBusConnection& bus, QObject* receiver, const QString& service, const char* iface,
                   const char* method);
void dbusMprisSeek(QDBusConnection& bus, QObject* receiver, const QString& service, qreal offsetSeconds);
void dbusMprisSetPosition(QDBusConnection& bus, QObject* receiver, const QString& service, const QString& trackId,
                          qreal absoluteSeconds);

class MprisHost::Private
{
public:
    struct RemovingEntry
    {
        MprisPlayerHandle handle;
        MprisPlayerCold cold;
        MprisPlaybackState playbackState = MprisPlaybackState::Stopped;
        MprisLoopState loopState = MprisLoopState::LoopNone;
        int64_t positionUs = 0;
        int64_t lengthUs = 0;
        double volume = 0.0;
        double rate = 1.0;
        uint16_t flags = MprisCapNone;
        QPointer<MprisPlayer> facade;
        RemovingEntry* prev = nullptr;
    };

    MprisHost* owner = nullptr;
    QDBusConnection bus = QDBusConnection::sessionBus();
    MprisStore store;
    MprisPlayerHandle current;
    std::vector<MprisPlayer*> facades;
    std::vector<QPointer<MprisPlayerModel>> models;
    RemovingEntry* removingHead = nullptr;
    QTimer positionTimer;
    QTimer artRetryTimer;
    bool busConnected = false;

    void addService(const QString& service, const QString& busOwner = {});
    void removeService(const QString& service);

    [[nodiscard]] MprisPlayer* facadeFor(MprisPlayerHandle handle) const noexcept;
    [[nodiscard]] MprisPlayer* ensureFacade(MprisPlayerHandle handle);
    [[nodiscard]] RemovingEntry* findRemoving(MprisPlayerHandle handle) const noexcept;
    [[nodiscard]] MprisPlayer* ensureRemovingFacade(RemovingEntry* entry);
    void clearFacadeSlot(MprisPlayerHandle handle, const MprisPlayer* expected) noexcept;

    /// Emits the change. The host can be gone after it.
    void setCurrent(MprisPlayerHandle handle);
    /// The first player that plays, or else the first one.
    [[nodiscard]] MprisPlayerHandle firstPlayer() const noexcept;

    void addModel(MprisPlayerModel* model);
    void removeModel(MprisPlayerModel* model) noexcept;

    void applyPropertiesChanged(MprisPlayerHandle handle, const QString& iface, const QVariantMap& changed,
                                const QStringList& invalidated);
    void applySeeked(MprisPlayerHandle handle, int64_t posUs);
    void setOptimisticVolume(MprisPlayerHandle handle, qreal volume);

    void dispatchChanges(MprisPlayerHandle handle, MprisChangeFlags changes);
    void syncTimers();
    void onPositionTimerTick();
    void onArtRetryTimerTick();

    void sendGetAll(MprisPlayerHandle handle, const QString& service, bool isRoot, bool clearRefresh);
    void sendGetPosition(MprisPlayerHandle handle, const QString& service);
    void sendGetNameOwner(MprisPlayerHandle handle, const QString& service);

    void detachAllFacades();
    void notifyHostDestroyed();
};

} // namespace PhosphorServiceMpris
