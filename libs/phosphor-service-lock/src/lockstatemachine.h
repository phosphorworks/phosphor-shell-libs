// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) lock state machine. It coordinates a session lock
// (ISessionLock) and an authenticator (IAuthenticator) behind seams over the
// QObject-free LockStore, so the whole lock policy (request -> locked ->
// authenticate -> unlock, with auth-failure retry and compositor-driven
// teardown) is unit-tested with fakes and no live compositor or PAM stack.
// LockService composes the real backends over it.

#include <PhosphorServiceLock/LockService.h>
#include <PhosphorServiceLock/LockStore.h>

#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>

namespace PhosphorServiceLock {

class ISessionLock;
class IAuthenticator;

class LockStateMachine : public QObject
{
    Q_OBJECT

public:
    /// @p lock and @p authenticator are borrowed (not owned); they must outlive
    /// this machine. @p username is the user authenticated on an unlock attempt.
    /// When @p lock already holds a session lock, the machine starts with it:
    /// `Locked`, or `Locking` while the compositor did not confirm it.
    LockStateMachine(ISessionLock* lock, IAuthenticator* authenticator, QString username, QObject* parent = nullptr);

    [[nodiscard]] LockService::State state() const;
    [[nodiscard]] const LockStore& store() const noexcept;
    [[nodiscard]] bool isReleaseFailsafeActive() const noexcept
    {
        return m_releaseFailsafe.isActive();
    }

    /// Request a lock. A no-op unless currently Unlocked.
    void requestLock();
    /// Verify @p password for the session user. A no-op unless currently Locked.
    void authenticate(const QString& password);
    /// Release the compositor lock from Releasing. See LockService::finishUnlock.
    void finishUnlock();
    /// How long Releasing waits for finishUnlock() before releasing anyway.
    static constexpr int ReleaseFailsafeMs = 1000;

Q_SIGNALS:
    void stateChanged();
    void authenticationFailed(const QString& reason);
    void aboutToUnlock();
    void unlocked();

private:
    void applyUnlockTransition(const LockTransition& tx);
    void onLocked();
    void onFinished();
    void onAuthSucceeded();
    void onAuthFailed(const QString& reason);
    void onReleaseFailsafeTimeout();

    ISessionLock* m_lock = nullptr;
    IAuthenticator* m_authenticator = nullptr;
    LockStore m_store;
    uint32_t m_activeAuthGeneration = 0;
    QTimer m_releaseFailsafe;
};

} // namespace PhosphorServiceLock
