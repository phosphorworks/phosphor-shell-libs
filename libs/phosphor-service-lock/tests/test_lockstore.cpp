// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceLock/LockService.h>
#include <PhosphorServiceLock/LockStore.h>

#include <QtTest/QtTest>

using namespace PhosphorServiceLock;

class TestLockStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void adoptsALockThatTheProcessHolds()
    {
        LockStore granted;
        const LockTransition tx = granted.adoptCompositorLock(true);
        QVERIFY(tx.stateChanged);
        QVERIFY(!tx.requestCompositorLock);
        QCOMPARE(granted.state(), LockState::Locked);
        QVERIFY(granted.lockGeneration() != 0);
        // Only the start of a store can adopt.
        QVERIFY(!granted.adoptCompositorLock(false).stateChanged);
        QCOMPARE(granted.state(), LockState::Locked);

        LockStore requested;
        QVERIFY(!requested.adoptCompositorLock(false).requestCompositorLock);
        QCOMPARE(requested.state(), LockState::Locking);
        QVERIFY(requested.onCompositorLocked().stateChanged);
        QCOMPARE(requested.state(), LockState::Locked);
    }

    void initialAndUserNameState()
    {
        LockStore store(QStringLiteral("alice"));
        QCOMPARE(store.state(), LockState::Unlocked);
        QVERIFY(!store.isLocked());
        QVERIFY(!store.isAuthInFlight());
        QVERIFY(!store.isReleaseTimerArmed());
        QCOMPARE(store.lockGeneration(), uint32_t(0));
        QCOMPARE(store.authGeneration(), uint32_t(0));
        QCOMPARE(store.failedAttempts(), uint32_t(0));
        QCOMPARE(store.cold().userName, QStringLiteral("alice"));

        store.setUserName(QStringLiteral("bob"));
        QCOMPARE(store.cold().userName, QStringLiteral("bob"));
    }

    void fullLockAuthRetryAndUnlockLifecycle()
    {
        LockStore store(QStringLiteral("alice"));

        // Invalid operations from Unlocked are no-ops.
        QVERIFY(!store.onCompositorLocked().stateChanged);
        QVERIFY(!store.beginAuthenticate().startAuth);
        QVERIFY(!store.finishUnlock().stateChanged);

        // Request lock -> Locking.
        const LockTransition req = store.requestLock();
        QVERIFY(req.stateChanged);
        QVERIFY(req.requestCompositorLock);
        QCOMPARE(store.state(), LockState::Locking);
        QVERIFY(!store.isLocked());
        const uint32_t lockGen1 = store.lockGeneration();
        QVERIFY(lockGen1 != 0);

        // Duplicate requestLock is ignored.
        QVERIFY(!store.requestLock().stateChanged);

        // Compositor grants lock -> Locked.
        const LockTransition granted = store.onCompositorLocked();
        QVERIFY(granted.stateChanged);
        QCOMPARE(store.state(), LockState::Locked);
        QVERIFY(store.isLocked());

        // Start authentication -> Authenticating.
        const LockTransition auth1 = store.beginAuthenticate();
        QVERIFY(auth1.stateChanged);
        QVERIFY(auth1.startAuth);
        QVERIFY(auth1.authGeneration != 0);
        QCOMPARE(store.state(), LockState::Authenticating);
        QVERIFY(store.isAuthInFlight());
        QVERIFY(store.isLocked());

        // Reject concurrent auth, epoch 0, and mismatched generations.
        QVERIFY(!store.beginAuthenticate().startAuth);
        QVERIFY(!store.onAuthSucceeded(0).stateChanged);
        QVERIFY(!store.onAuthSucceeded(auth1.authGeneration + 1u).stateChanged);
        QVERIFY(!store.onAuthFailed(0).stateChanged);
        QVERIFY(!store.onAuthFailed(auth1.authGeneration + 1u).stateChanged);

        // Failed auth returns to Locked and increments failedAttempts.
        const LockTransition failed = store.onAuthFailed(auth1.authGeneration);
        QVERIFY(failed.stateChanged);
        QVERIFY(failed.emitAuthFailed);
        QCOMPARE(store.state(), LockState::Locked);
        QVERIFY(!store.isAuthInFlight());
        QCOMPARE(store.failedAttempts(), uint32_t(1));

        // Duplicate completion with same auth generation is rejected.
        QVERIFY(!store.onAuthSucceeded(auth1.authGeneration).stateChanged);
        QVERIFY(!store.onAuthFailed(auth1.authGeneration).stateChanged);

        // Second attempt succeeds -> Releasing.
        const LockTransition auth2 = store.beginAuthenticate();
        QVERIFY(auth2.startAuth);
        QVERIFY(auth2.authGeneration != auth1.authGeneration);
        const LockTransition ok = store.onAuthSucceeded(auth2.authGeneration);
        QVERIFY(ok.stateChanged);
        QVERIFY(ok.startReleaseFailsafe);
        QVERIFY(ok.emitAboutToUnlock);
        QCOMPARE(store.state(), LockState::Releasing);
        QVERIFY(store.isLocked());
        QVERIFY(store.isReleaseTimerArmed());
        QVERIFY(!store.isAuthInFlight());

        // finishUnlock -> Unlocked.
        const LockTransition done = store.finishUnlock();
        QVERIFY(done.stateChanged);
        QVERIFY(done.stopReleaseFailsafe);
        QVERIFY(done.releaseCompositorLock);
        QVERIFY(done.emitUnlocked);
        QCOMPARE(store.state(), LockState::Unlocked);
        QVERIFY(!store.isLocked());
        QVERIFY(!store.isReleaseTimerArmed());
        QCOMPARE(store.failedAttempts(), uint32_t(0));
    }

    void compositorFinishInvalidatesInFlightAuthAndSignalsUnlockedFromReleasing()
    {
        LockStore store(QStringLiteral("alice"));
        (void)store.requestLock();
        (void)store.onCompositorLocked();
        const LockTransition auth1 = store.beginAuthenticate();
        QVERIFY(auth1.authGeneration != 0);

        // Compositor finishes mid-auth, resets to Unlocked without unlocked(), and invalidates auth1.
        const LockTransition ended = store.onCompositorFinished();
        QVERIFY(ended.stateChanged);
        QVERIFY(ended.stopReleaseFailsafe);
        QVERIFY(!ended.emitUnlocked);
        QCOMPARE(store.state(), LockState::Unlocked);
        QVERIFY(!store.isAuthInFlight());

        // Start a brand-new lock cycle and verify stale auth1 cannot unlock or fail it.
        const LockTransition req2 = store.requestLock();
        QVERIFY(req2.stateChanged);
        QVERIFY(store.lockGeneration() > 1u);
        (void)store.onCompositorLocked();
        const LockTransition auth2 = store.beginAuthenticate();
        QVERIFY(auth2.authGeneration != auth1.authGeneration);
        QVERIFY(!store.onAuthSucceeded(auth1.authGeneration).stateChanged);
        QVERIFY(!store.onAuthFailed(auth1.authGeneration).stateChanged);
        QCOMPARE(store.state(), LockState::Authenticating);

        // Succeed auth2 to enter Releasing, then end the lock from the compositor to emit unlocked().
        (void)store.onAuthSucceeded(auth2.authGeneration);
        QCOMPARE(store.state(), LockState::Releasing);
        const LockTransition endedReleasing = store.onCompositorFinished();
        QVERIFY(endedReleasing.stateChanged);
        QVERIFY(endedReleasing.stopReleaseFailsafe);
        QVERIFY(endedReleasing.emitUnlocked);
        QCOMPARE(store.state(), LockState::Unlocked);

        // Failsafe timeout path from Releasing also releases cleanly.
        (void)store.requestLock();
        (void)store.onCompositorLocked();
        const LockTransition auth3 = store.beginAuthenticate();
        (void)store.onAuthSucceeded(auth3.authGeneration);
        const LockTransition timedOut = store.onReleaseFailsafeTimeout();
        QVERIFY(timedOut.stateChanged);
        QVERIFY(timedOut.releaseCompositorLock);
        QVERIFY(timedOut.emitUnlocked);
        QCOMPARE(store.state(), LockState::Unlocked);
    }

    void lockServiceExposesReadOnlyStore()
    {
        LockService service;
        QCOMPARE(service.store().state(), LockState::Unlocked);
        QCOMPARE(service.store().isLocked(), service.isLocked());
        QCOMPARE(service.store().cold().userName, service.userName());
    }
};

QTEST_GUILESS_MAIN(TestLockStore)
#include "test_lockstore.moc"
