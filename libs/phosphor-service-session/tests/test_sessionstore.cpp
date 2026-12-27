// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSession/SessionHost.h>
#include <PhosphorServiceSession/SessionStore.h>

#include <QDBusConnection>
#include <QMetaObject>
#include <QTest>

#include <array>
#include <memory>

using namespace PhosphorServiceSession;

class TestSessionStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parseAvailabilityMatchesLogindStrings()
    {
        QCOMPARE(SessionStore::parseAvailability(u"yes"), SessionAvailability::Yes);
        QCOMPARE(SessionStore::parseAvailability(u"no"), SessionAvailability::No);
        QCOMPARE(SessionStore::parseAvailability(u"na"), SessionAvailability::NotApplicable);
        QCOMPARE(SessionStore::parseAvailability(u"challenge"), SessionAvailability::Challenge);
        QCOMPARE(SessionStore::parseAvailability(u"inhibited"), SessionAvailability::Blocked);
        QCOMPARE(SessionStore::parseAvailability(u"inhibitor-blocked"), SessionAvailability::Blocked);
        QCOMPARE(SessionStore::parseAvailability(u"challenge-inhibitor-blocked"), SessionAvailability::Blocked);
        QCOMPARE(SessionStore::parseAvailability(u""), SessionAvailability::Unknown);
        QCOMPARE(SessionStore::parseAvailability(u"YES"), SessionAvailability::Unknown);
        QCOMPARE(SessionStore::parseAvailability(u"gibberish"), SessionAvailability::Unknown);

        QVERIFY(SessionStore::isActionPermitted(SessionAvailability::Yes));
        QVERIFY(SessionStore::isActionPermitted(SessionAvailability::Challenge));
        QVERIFY(!SessionStore::isActionPermitted(SessionAvailability::Blocked));
        QVERIFY(!SessionStore::isActionPermitted(SessionAvailability::No));
        QVERIFY(!SessionStore::isActionPermitted(SessionAvailability::NotApplicable));
        QVERIFY(!SessionStore::isActionPermitted(SessionAvailability::Unknown));
    }

    void actionMetadataTableCoversAllActions()
    {
        const auto specs = SessionStore::allActions();
        QCOMPARE(specs.size(), kSessionActionCount);
        for (std::size_t i = 0; i < kSessionActionCount; ++i) {
            const auto action = static_cast<SessionAction>(i);
            QCOMPARE(specs[i].action, action);
            QCOMPARE(SessionStore::actionSpec(action).action, action);
            QVERIFY(specs[i].canMethod[0] != '\0');
            QVERIFY(specs[i].actionMethod[0] != '\0');
            QVERIFY(specs[i].label[0] != '\0');
        }
    }

    void capabilityRefreshEpochRejectsStaleReplies()
    {
        SessionStore store;
        // Epoch 0 is reserved as unstarted and must be rejected.
        QVERIFY(!store.applyCapabilityReply(0, SessionAction::Suspend, SessionAvailability::Yes));
        QCOMPARE(store.capability(SessionAction::Suspend), SessionAvailability::Unknown);

        const uint32_t epoch1 = store.beginCapabilityRefresh();
        QVERIFY(epoch1 != 0);
        QVERIFY(store.applyCapabilityReply(epoch1, SessionAction::Suspend, SessionAvailability::Yes));
        QVERIFY(!store.applyCapabilityReply(epoch1, SessionAction::Suspend, SessionAvailability::Yes));
        QCOMPARE(store.capability(SessionAction::Suspend), SessionAvailability::Yes);
        QVERIFY(store.canInvoke(SessionAction::Suspend));

        // Starting a new refresh invalidates epoch1 so out-of-order replies cannot overwrite newer state.
        const uint32_t epoch2 = store.beginCapabilityRefresh();
        QVERIFY(epoch2 != epoch1);
        QVERIFY(store.applyCapabilityReply(epoch2, SessionAction::Suspend, SessionAvailability::No));
        QVERIFY(!store.applyCapabilityReply(epoch1, SessionAction::Suspend, SessionAvailability::Yes));
        QCOMPARE(store.capability(SessionAction::Suspend), SessionAvailability::No);
        QVERIFY(!store.canInvoke(SessionAction::Suspend));

        // Batch update advances refreshEpoch so earlier in-flight async replies cannot clobber it.
        const std::array<SessionAvailability, kSessionActionCount> batch = {
            SessionAvailability::Yes, SessionAvailability::Challenge,     SessionAvailability::No,
            SessionAvailability::Yes, SessionAvailability::NotApplicable, SessionAvailability::Unknown,
            SessionAvailability::Yes,
        };
        QVERIFY(store.applyCapabilities(batch));
        QVERIFY(!store.applyCapabilities(batch));
        QVERIFY(!store.applyCapabilityReply(epoch2, SessionAction::Suspend, SessionAvailability::No));
        QCOMPARE(store.capability(SessionAction::Suspend), SessionAvailability::Yes);
        QCOMPARE(store.capability(SessionAction::Reboot), SessionAvailability::Challenge);
        QCOMPARE(store.capability(SessionAction::Hibernate), SessionAvailability::NotApplicable);
    }

    void sleepHandshakeAndGenerationalInhibitorLifecycle()
    {
        SessionStore store;
        QVERIFY(!store.isSleepInhibitorHeld());
        QVERIFY(!store.isSleepHandshakePending());

        // PrepareForSleep(true) with no inhibitor warns and skips handshake.
        const SleepTransition noInhib = store.onPrepareForSleep(true);
        QVERIFY(noInhib.emitPrepareForSleep);
        QVERIFY(noInhib.beforeSleep);
        QVERIFY(noInhib.warnMissingInhibitor);
        QVERIFY(!noInhib.emitAboutToSleep);
        QVERIFY(!noInhib.startSleepTimer);

        // Acquire sleep inhibitor. Duplicate in-flight request returns 0.
        const uint32_t gen1 = store.beginSleepInhibitorRequest();
        QVERIFY(gen1 != 0);
        QCOMPARE(store.beginSleepInhibitorRequest(), uint32_t(0));

        // Duplicate resume while acquire is in flight must not request a second Inhibit call.
        const SleepTransition resumeInFlight = store.onPrepareForSleep(false);
        QVERIFY(resumeInFlight.stopSleepTimer);
        QVERIFY(!resumeInFlight.retakeSleepInhibitor);

        // Complete acquire -> inhibitor held. Duplicate completion with same gen must be ignored.
        QVERIFY(store.completeSleepInhibitorRequest(gen1, true));
        QVERIFY(store.isSleepInhibitorHeld());
        QVERIFY(!store.completeSleepInhibitorRequest(gen1, false));
        QVERIFY(store.isSleepInhibitorHeld());

        // PrepareForSleep(true) while held enters handshake.
        const SleepTransition sleepStart = store.onPrepareForSleep(true);
        QVERIFY(sleepStart.emitPrepareForSleep);
        QVERIFY(sleepStart.emitAboutToSleep);
        QVERIFY(sleepStart.startSleepTimer);
        QVERIFY(!sleepStart.warnMissingInhibitor);
        QVERIFY(store.isSleepHandshakePending());

        // Duplicate PrepareForSleep(true) while handshake is already pending must not re-emit
        // aboutToSleep or restart the safety timeout.
        const SleepTransition duplicateSleep = store.onPrepareForSleep(true);
        QVERIFY(duplicateSleep.emitPrepareForSleep);
        QVERIFY(duplicateSleep.beforeSleep);
        QVERIFY(!duplicateSleep.emitAboutToSleep);
        QVERIFY(!duplicateSleep.startSleepTimer);
        QVERIFY(!duplicateSleep.warnMissingInhibitor);
        QVERIFY(store.isSleepHandshakePending());

        // allowSleep() clears handshake, stops timer, releases inhibitor.
        const SleepTransition allowed = store.onAllowSleep();
        QVERIFY(allowed.stopSleepTimer);
        QVERIFY(allowed.releaseSleepInhibitor);
        QVERIFY(!store.isSleepHandshakePending());
        QVERIFY(!store.isSleepInhibitorHeld());

        // Resume triggers retake once.
        const SleepTransition resume = store.onPrepareForSleep(false);
        QVERIFY(resume.emitPrepareForSleep);
        QVERIFY(!resume.beforeSleep);
        QVERIFY(resume.stopSleepTimer);
        QVERIFY(resume.retakeSleepInhibitor);

        // If allowSleep() runs while a new acquire is in flight, its stale completion is discarded.
        const uint32_t gen2 = store.beginSleepInhibitorRequest();
        QVERIFY(gen2 != 0 && gen2 != gen1);
        const SleepTransition earlyAllow = store.onAllowSleep();
        QVERIFY(earlyAllow.releaseSleepInhibitor);
        QVERIFY(!store.completeSleepInhibitorRequest(gen2, true));
        QVERIFY(!store.isSleepInhibitorHeld());

        // Key inhibitor lifecycle ignores stray completions when no request is in flight.
        QVERIFY(!store.isKeyInhibitorHeld());
        store.completeKeyInhibitorRequest(true);
        QVERIFY(!store.isKeyInhibitorHeld());
        QVERIFY(store.beginKeyInhibitorRequest());
        QVERIFY(!store.beginKeyInhibitorRequest());
        store.completeKeyInhibitorRequest(true);
        QVERIFY(store.isKeyInhibitorHeld());
        store.completeKeyInhibitorRequest(false);
        QVERIFY(store.isKeyInhibitorHeld());
        QVERIFY(!store.beginKeyInhibitorRequest());
    }

    void sessionPathAndHostSelfDestructionInPrepareForSleepAreSafe()
    {
        SessionStore store;
        QVERIFY(!store.isSessionResolved());
        QVERIFY(store.setSessionPath(QStringLiteral("/org/freedesktop/login1/session/_31")));
        QVERIFY(!store.setSessionPath(QStringLiteral("/org/freedesktop/login1/session/_31")));
        QVERIFY(store.isSessionResolved());
        QVERIFY(store.setSessionPath(QString()));
        QVERIFY(!store.isSessionResolved());

        // Deleting SessionHost inside prepareForSleep() must not cause use-after-free.
        const QDBusConnection disconnected{QString()};
        auto host = std::make_unique<SessionHost>(disconnected, QStringLiteral("org.example.login1"));
        QCOMPARE(host->store().interactive(), true);
        QObject::connect(host.get(), &SessionHost::prepareForSleep, this, [&host](bool) {
            host.reset();
        });
        QVERIFY(QMetaObject::invokeMethod(host.get(), "onPrepareForSleep", Qt::DirectConnection, Q_ARG(bool, true)));
        QVERIFY(!host);
    }
};

QTEST_GUILESS_MAIN(TestSessionStore)
#include "test_sessionstore.moc"
