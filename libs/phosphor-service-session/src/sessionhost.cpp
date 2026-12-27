// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSession/SessionHost.h>

#include <PhosphorDBus/Client.h>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <utility>

#include <unistd.h>

Q_LOGGING_CATEGORY(lcSessionHost, "phosphor.service.session.host")

namespace PhosphorServiceSession {

namespace {

constexpr auto kManagerPath = "/org/freedesktop/login1";
constexpr auto kManagerIface = "org.freedesktop.login1.Manager";
constexpr auto kSessionIface = "org.freedesktop.login1.Session";

// Safety bound for the lock-before-sleep handshake: if the shell does not
// confirm the lock (call allowSleep()) within this window we release the delay
// inhibitor ourselves. Kept conservatively under logind's default
// InhibitDelayMaxSec (5s) so we always release before logind force-suspends.
constexpr int kSleepLockTimeoutMs = 4000;

static_assert(static_cast<uint8_t>(SessionHost::Availability::Unknown)
              == static_cast<uint8_t>(SessionAvailability::Unknown));
static_assert(static_cast<uint8_t>(SessionHost::Availability::Yes) == static_cast<uint8_t>(SessionAvailability::Yes));
static_assert(static_cast<uint8_t>(SessionHost::Availability::No) == static_cast<uint8_t>(SessionAvailability::No));
static_assert(static_cast<uint8_t>(SessionHost::Availability::NotApplicable)
              == static_cast<uint8_t>(SessionAvailability::NotApplicable));
static_assert(static_cast<uint8_t>(SessionHost::Availability::Challenge)
              == static_cast<uint8_t>(SessionAvailability::Challenge));
static_assert(static_cast<uint8_t>(SessionHost::Availability::Blocked)
              == static_cast<uint8_t>(SessionAvailability::Blocked));

[[nodiscard]] constexpr SessionHost::Availability toHostAvailability(SessionAvailability value) noexcept
{
    return static_cast<SessionHost::Availability>(static_cast<uint8_t>(value));
}

} // namespace

class SessionHost::Private
{
public:
    Private(QDBusConnection connection, QString service)
        : bus(std::move(connection))
        , service(std::move(service))
    {
    }

    SessionHost* owner = nullptr;
    QDBusConnection bus;
    QString service;
    SessionStore store;
    QString subscribedSessionPath;
    bool subscribedLockSignal = false;
    bool subscribedUnlockSignal = false;
    // What the programs block now, in the words of logind.
    QSet<QString> blocked;
    // The answers of logind that this library does not know, so that the log has each one time for each action.
    QSet<std::pair<SessionAction, QString>> unknownAnswers;

    // Inhibitor fds: the delay lock on "sleep" (released across the
    // lock-before-sleep handshake and re-taken on resume) and the block lock on
    // the handle-* keys (held for the host's lifetime). Each QDBusUnixFileDescriptor
    // owns a dup of the fd and closes it when cleared or destroyed.
    QDBusUnixFileDescriptor sleepInhibitor;
    QDBusUnixFileDescriptor keyInhibitor;
    QTimer sleepTimer;

    void refresh()
    {
        if (!bus.isConnected()) {
            return;
        }

        const uint32_t epoch = store.beginCapabilityRefresh();
        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcSessionHost());

        readBlocks(manager);
        for (const SessionActionSpec& spec : SessionStore::allActions()) {
            const QDBusPendingCall pending =
                manager.asyncCall(QLatin1String(kManagerIface), QLatin1String(spec.canMethod));
            auto* watcher = new QDBusPendingCallWatcher(pending, owner);
            const SessionAction action = spec.action;
            QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                             [this, epoch, action](QDBusPendingCallWatcher* call) {
                                 call->deleteLater();
                                 const QDBusPendingReply<QString> reply = *call;
                                 const SessionAvailability value = reply.isError()
                                     ? SessionAvailability::Unknown
                                     : SessionStore::parseAvailability(reply.value());
                                 if (!reply.isError() && value == SessionAvailability::Unknown) {
                                     tellUnknownAnswer(action, reply.value());
                                 }
                                 if (store.applyCapabilityReply(epoch, action, value)) {
                                     Q_EMIT owner->capabilitiesChanged();
                                 }
                             });
        }
    }

    // logind does not count a weak block of the user, so only the list with the users tells what counts.
    void readBlocks(const PhosphorDBus::Client& manager)
    {
        const QDBusPendingCall pending =
            manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("ListInhibitors"));
        auto* watcher = new QDBusPendingCallWatcher(pending, owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QSet<QString> now = blocksOf(call->reply());
            if (blocked != now) {
                blocked = now;
                Q_EMIT owner->capabilitiesChanged();
            }
        });
    }
    static QSet<QString> blocksOf(const QDBusMessage& reply)
    {
        QSet<QString> blocks;
        const auto list = reply.arguments().value(0).value<QDBusArgument>();
        if (list.currentSignature() != QLatin1String("a(ssssuu)")) {
            return blocks;
        }
        list.beginArray();
        while (!list.atEnd()) {
            QString what;
            QString who;
            QString why;
            QString mode;
            uint user = 0;
            uint process = 0;
            list.beginStructure();
            list >> what >> who >> why >> mode >> user >> process;
            list.endStructure();
            if (mode == QLatin1String("block") || (mode == QLatin1String("block-weak") && user != ::getuid())) {
                const QStringList parts = what.split(QLatin1Char(':'), Qt::SkipEmptyParts);
                blocks.unite(QSet<QString>(parts.begin(), parts.end()));
            }
        }
        list.endArray();
        return blocks;
    }

    // A menu hides an action with an unknown answer, so the log tells why.
    void tellUnknownAnswer(SessionAction action, const QString& answer)
    {
        const std::pair key{action, answer};
        if (unknownAnswers.contains(key)) {
            return;
        }
        unknownAnswers.insert(key);
        qCWarning(lcSessionHost) << "logind gave an unknown answer to" << SessionStore::actionSpec(action).canMethod
                                 << ":" << answer;
    }

    void resolveSession()
    {
        if (!bus.isConnected()) {
            return;
        }

        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcSessionHost());
        const QString xdgSessionId = qEnvironmentVariable("XDG_SESSION_ID");
        const QDBusPendingCall pending = xdgSessionId.isEmpty()
            ? manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("GetSessionByPID"),
                                {static_cast<uint>(QCoreApplication::applicationPid())})
            : manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("GetSession"), {xdgSessionId});
        auto* watcher = new QDBusPendingCallWatcher(pending, owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *call;
            if (reply.isError()) {
                qCDebug(lcSessionHost) << "logind session lookup failed; lock falls back to all sessions:"
                                       << reply.error().message();
                return;
            }
            if (store.setSessionPath(reply.value().path())) {
                subscribeSessionSignals();
            }
        });
    }

    void subscribeSessionSignals()
    {
        if (!bus.isConnected()) {
            return;
        }
        const QString& path = store.cold().sessionPath;
        if (path == subscribedSessionPath && (path.isEmpty() || (subscribedLockSignal && subscribedUnlockSignal))) {
            return;
        }
        if (!subscribedSessionPath.isEmpty()) {
            if (subscribedLockSignal) {
                bus.disconnect(service, subscribedSessionPath, QLatin1String(kSessionIface), QStringLiteral("Lock"),
                               owner, SLOT(onSessionLock()));
            }
            if (subscribedUnlockSignal) {
                bus.disconnect(service, subscribedSessionPath, QLatin1String(kSessionIface), QStringLiteral("Unlock"),
                               owner, SLOT(onSessionUnlock()));
            }
            subscribedSessionPath.clear();
            subscribedLockSignal = false;
            subscribedUnlockSignal = false;
        }
        if (path.isEmpty()) {
            return;
        }
        subscribedLockSignal = bus.connect(service, path, QLatin1String(kSessionIface), QStringLiteral("Lock"), owner,
                                           SLOT(onSessionLock()));
        if (!subscribedLockSignal) {
            qCWarning(lcSessionHost) << "failed to subscribe to the logind session Lock signal at" << path;
        }
        subscribedUnlockSignal = bus.connect(service, path, QLatin1String(kSessionIface), QStringLiteral("Unlock"),
                                             owner, SLOT(onSessionUnlock()));
        if (!subscribedUnlockSignal) {
            qCWarning(lcSessionHost) << "failed to subscribe to the logind session Unlock signal at" << path;
        }
        if (subscribedLockSignal || subscribedUnlockSignal) {
            subscribedSessionPath = path;
        }
    }

    void powerAction(SessionAction action)
    {
        const SessionActionSpec& spec = SessionStore::actionSpec(action);
        if (store.capability(action) == SessionAvailability::Blocked) {
            qCWarning(lcSessionHost) << spec.label << "refused: a program blocks it";
            return;
        }
        if (!store.canInvoke(action)) {
            qCWarning(lcSessionHost) << spec.label << "refused: logind reports the action is not available";
            return;
        }
        if (!bus.isConnected()) {
            qCWarning(lcSessionHost) << spec.label << "refused: no logind connection";
            return;
        }
        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcSessionHost());
        manager.fireAndForget(owner, QLatin1String(kManagerIface), QLatin1String(spec.actionMethod),
                              {store.interactive()}, QLatin1String(spec.label));
    }

    void takeSleepInhibitor()
    {
        if (!bus.isConnected()) {
            return;
        }
        const uint32_t generation = store.beginSleepInhibitorRequest();
        if (generation == 0) {
            return;
        }
        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcSessionHost());
        const QString what = QStringLiteral("sleep");
        const QDBusPendingCall pending =
            manager.asyncCall(QLatin1String(kManagerIface), QStringLiteral("Inhibit"),
                              {what, QStringLiteral("Phosphor Shell"),
                               QStringLiteral("lock the session before the system sleeps"), QStringLiteral("delay")});
        auto* watcher = new QDBusPendingCallWatcher(pending, owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner,
                         [this, generation, what](QDBusPendingCallWatcher* call) {
                             call->deleteLater();
                             const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *call;
                             if (reply.isError()) {
                                 qCWarning(lcSessionHost)
                                     << "logind Inhibit failed for" << what << ":" << reply.error().message();
                                 store.completeSleepInhibitorRequest(generation, false);
                                 return;
                             }
                             const QDBusUnixFileDescriptor fd = reply.value();
                             if (!fd.isValid()) {
                                 qCWarning(lcSessionHost) << "logind Inhibit returned an invalid fd for" << what
                                                          << "; the inhibitor is not held";
                                 store.completeSleepInhibitorRequest(generation, false);
                                 return;
                             }
                             if (store.completeSleepInhibitorRequest(generation, true)) {
                                 sleepInhibitor = fd;
                             }
                         });
    }

    void takeKeyInhibitor()
    {
        if (!bus.isConnected() || !store.beginKeyInhibitorRequest()) {
            return;
        }
        PhosphorDBus::Client manager(bus, service, QLatin1String(kManagerPath), &lcSessionHost());
        const QString what =
            QStringLiteral("handle-power-key:handle-suspend-key:handle-hibernate-key:handle-lid-switch");
        const QDBusPendingCall pending = manager.asyncCall(
            QLatin1String(kManagerIface), QStringLiteral("Inhibit"),
            {what, QStringLiteral("Phosphor Shell"),
             QStringLiteral("the shell handles the power, suspend, hibernate, and lid keys"), QStringLiteral("block")});
        auto* watcher = new QDBusPendingCallWatcher(pending, owner);
        QObject::connect(
            watcher, &QDBusPendingCallWatcher::finished, owner, [this, what](QDBusPendingCallWatcher* call) {
                call->deleteLater();
                const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *call;
                if (reply.isError()) {
                    qCWarning(lcSessionHost) << "logind Inhibit failed for" << what << ":" << reply.error().message();
                    store.completeKeyInhibitorRequest(false);
                    return;
                }
                const QDBusUnixFileDescriptor fd = reply.value();
                if (!fd.isValid()) {
                    qCWarning(lcSessionHost)
                        << "logind Inhibit returned an invalid fd for" << what << "; the inhibitor is not held";
                    store.completeKeyInhibitorRequest(false);
                    return;
                }
                keyInhibitor = fd;
                store.completeKeyInhibitorRequest(true);
            });
    }

    void subscribePrepareForSleep()
    {
        if (!bus.isConnected()) {
            return;
        }
        if (!bus.connect(service, QLatin1String(kManagerPath), QLatin1String(kManagerIface),
                         QStringLiteral("PrepareForSleep"), owner, SLOT(onPrepareForSleep(bool)))) {
            qCWarning(lcSessionHost)
                << "failed to subscribe to logind PrepareForSleep; the lock-before-sleep handshake will not run";
        }
    }

    void handlePrepareForSleep(bool beforeSleep)
    {
        QPointer<SessionHost> selfGuard(owner);
        const SleepTransition tx = store.onPrepareForSleep(beforeSleep);

        // Stop any running timeout before emitting signals so timer state stays in sync
        // with FlagSleepHandshakePending and cannot cancel a reentrantly started timer.
        if (tx.stopSleepTimer) {
            sleepTimer.stop();
        }
        if (tx.emitPrepareForSleep) {
            Q_EMIT owner->prepareForSleep(tx.beforeSleep);
            if (!selfGuard) {
                return;
            }
        }
        if (tx.warnMissingInhibitor) {
            qCWarning(lcSessionHost)
                << "PrepareForSleep without a held sleep inhibitor; skipping the lock-before-sleep handshake";
            return;
        }
        if (tx.startSleepTimer && store.isSleepHandshakePending()) {
            sleepTimer.start(kSleepLockTimeoutMs);
        }
        if (tx.emitAboutToSleep && store.isSleepHandshakePending()) {
            Q_EMIT owner->aboutToSleep();
            if (!selfGuard) {
                return;
            }
        }
        // Check live store state on resume so an allowSleep() called synchronously inside
        // prepareForSleep(false) still re-arms the delay inhibitor.
        if (!tx.beforeSleep && !store.isSleepHandshakePending() && !store.isSleepInhibitorHeld()) {
            takeSleepInhibitor();
        }
    }

    void applyReleaseTransition(const SleepTransition& tx)
    {
        if (tx.stopSleepTimer) {
            sleepTimer.stop();
        }
        if (tx.releaseSleepInhibitor) {
            // Closing the fd releases the delay inhibitor, letting suspend proceed.
            sleepInhibitor = QDBusUnixFileDescriptor();
        }
    }

    void allowSleep()
    {
        applyReleaseTransition(store.onAllowSleep());
    }

    void handleSleepTimeout()
    {
        qCWarning(lcSessionHost) << "lock-before-sleep confirmation timed out; releasing the sleep inhibitor";
        applyReleaseTransition(store.onSleepTimeout());
    }
};

SessionHost::SessionHost(QObject* parent)
    : SessionHost(QDBusConnection::systemBus(), QStringLiteral("org.freedesktop.login1"), parent)
{
}

SessionHost::SessionHost(QDBusConnection connection, QString service, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection), std::move(service)))
{
    d->owner = this;

    d->sleepTimer.setSingleShot(true);
    connect(&d->sleepTimer, &QTimer::timeout, this, [this] {
        d->handleSleepTimeout();
    });

    d->refresh();
    d->resolveSession();
    d->takeKeyInhibitor();
    d->takeSleepInhibitor();
    d->subscribePrepareForSleep();
}

SessionHost::~SessionHost() = default;

SessionHost::Availability SessionHost::canPowerOff() const
{
    return toHostAvailability(d->store.capability(SessionAction::PowerOff));
}

SessionHost::Availability SessionHost::canReboot() const
{
    return toHostAvailability(d->store.capability(SessionAction::Reboot));
}

SessionHost::Availability SessionHost::canHalt() const
{
    return toHostAvailability(d->store.capability(SessionAction::Halt));
}

SessionHost::Availability SessionHost::canSuspend() const
{
    return toHostAvailability(d->store.capability(SessionAction::Suspend));
}

SessionHost::Availability SessionHost::canHibernate() const
{
    return toHostAvailability(d->store.capability(SessionAction::Hibernate));
}

SessionHost::Availability SessionHost::canHybridSleep() const
{
    return toHostAvailability(d->store.capability(SessionAction::HybridSleep));
}

SessionHost::Availability SessionHost::canSuspendThenHibernate() const
{
    return toHostAvailability(d->store.capability(SessionAction::SuspendThenHibernate));
}

bool SessionHost::shutdownBlocked() const
{
    return d->blocked.contains(QStringLiteral("shutdown"));
}

bool SessionHost::sleepBlocked() const
{
    return d->blocked.contains(QStringLiteral("sleep"));
}

const SessionStore& SessionHost::store() const noexcept
{
    return d->store;
}

void SessionHost::refreshCapabilities()
{
    d->refresh();
}

bool SessionHost::interactive() const
{
    return d->store.interactive();
}

void SessionHost::setInteractive(bool interactive)
{
    if (!d->store.setInteractive(interactive)) {
        return;
    }
    Q_EMIT interactiveChanged();
}

void SessionHost::lock()
{
    if (!d->bus.isConnected()) {
        qCWarning(lcSessionHost) << "lock refused: no logind connection";
        return;
    }
    if (d->store.isSessionResolved()) {
        PhosphorDBus::Client session(d->bus, d->service, d->store.cold().sessionPath, &lcSessionHost());
        session.fireAndForget(this, QLatin1String(kSessionIface), QStringLiteral("Lock"), {}, QStringLiteral("Lock"));
        return;
    }
    qCDebug(lcSessionHost) << "session path unresolved; locking all sessions";
    PhosphorDBus::Client manager(d->bus, d->service, QLatin1String(kManagerPath), &lcSessionHost());
    manager.fireAndForget(this, QLatin1String(kManagerIface), QStringLiteral("LockSessions"), {},
                          QStringLiteral("LockSessions"));
}

void SessionHost::logout()
{
    Q_EMIT logoutRequested();
}

void SessionHost::terminateSession()
{
    if (!d->bus.isConnected() || !d->store.isSessionResolved()) {
        qCWarning(lcSessionHost) << "terminateSession refused: no resolved logind session";
        return;
    }
    PhosphorDBus::Client session(d->bus, d->service, d->store.cold().sessionPath, &lcSessionHost());
    session.fireAndForget(this, QLatin1String(kSessionIface), QStringLiteral("Terminate"), {},
                          QStringLiteral("Terminate"));
}

void SessionHost::suspend()
{
    d->powerAction(SessionAction::Suspend);
}

void SessionHost::hibernate()
{
    d->powerAction(SessionAction::Hibernate);
}

void SessionHost::hybridSleep()
{
    d->powerAction(SessionAction::HybridSleep);
}

void SessionHost::suspendThenHibernate()
{
    d->powerAction(SessionAction::SuspendThenHibernate);
}

void SessionHost::reboot()
{
    d->powerAction(SessionAction::Reboot);
}

void SessionHost::powerOff()
{
    d->powerAction(SessionAction::PowerOff);
}

void SessionHost::halt()
{
    d->powerAction(SessionAction::Halt);
}

void SessionHost::allowSleep()
{
    d->allowSleep();
}

void SessionHost::onPrepareForSleep(bool beforeSleep)
{
    d->handlePrepareForSleep(beforeSleep);
}

void SessionHost::onSessionLock()
{
    Q_EMIT lockRequested();
}

void SessionHost::onSessionUnlock()
{
    Q_EMIT unlockRequested();
}

} // namespace PhosphorServiceSession
