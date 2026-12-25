// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lockstatemachine.h"

#include "isessionlock.h"

#include <PhosphorServiceLock/IAuthenticator.h>

#include <QPointer>

#include <utility>

namespace PhosphorServiceLock {

namespace {

static_assert(static_cast<uint8_t>(LockService::State::Unlocked) == static_cast<uint8_t>(LockState::Unlocked));
static_assert(static_cast<uint8_t>(LockService::State::Locking) == static_cast<uint8_t>(LockState::Locking));
static_assert(static_cast<uint8_t>(LockService::State::Locked) == static_cast<uint8_t>(LockState::Locked));
static_assert(static_cast<uint8_t>(LockService::State::Authenticating)
              == static_cast<uint8_t>(LockState::Authenticating));
static_assert(static_cast<uint8_t>(LockService::State::Releasing) == static_cast<uint8_t>(LockState::Releasing));

[[nodiscard]] constexpr LockService::State toServiceState(LockState state) noexcept
{
    return static_cast<LockService::State>(static_cast<uint8_t>(state));
}

} // namespace

LockStateMachine::LockStateMachine(ISessionLock* lock, IAuthenticator* authenticator, QString username, QObject* parent)
    : QObject(parent)
    , m_lock(lock)
    , m_authenticator(authenticator)
    , m_store(std::move(username))
{
    m_releaseFailsafe.setSingleShot(true);
    connect(&m_releaseFailsafe, &QTimer::timeout, this, &LockStateMachine::onReleaseFailsafeTimeout);
    connect(m_lock, &ISessionLock::locked, this, &LockStateMachine::onLocked);
    connect(m_lock, &ISessionLock::finished, this, &LockStateMachine::onFinished);
    connect(m_authenticator, &IAuthenticator::succeeded, this, &LockStateMachine::onAuthSucceeded);
    connect(m_authenticator, &IAuthenticator::failed, this, &LockStateMachine::onAuthFailed);

    // A hot reload destroys the last machine while the compositor lock stays.
    // Without this, the session is locked and nothing asks for the password.
    // Nobody listens to this object yet, so the state needs no signal.
    if (m_lock->isHeld()) {
        (void)m_store.adoptCompositorLock(m_lock->isLocked());
    }
}

LockService::State LockStateMachine::state() const
{
    return toServiceState(m_store.state());
}

const LockStore& LockStateMachine::store() const noexcept
{
    return m_store;
}

void LockStateMachine::requestLock()
{
    QPointer<LockStateMachine> selfGuard(this);
    const LockTransition tx = m_store.requestLock();
    if (!tx.stateChanged) {
        return;
    }
    const uint32_t lockGen = m_store.lockGeneration();
    // Request and publish the compositor session lock before emitting stateChanged().
    // Lock surface observers bind visibility synchronously inside stateChanged().
    // Without a published lock, the QPA layer refuses to create the surface.
    if (tx.requestCompositorLock) {
        m_lock->lock();
        if (!selfGuard) {
            return;
        }
    }
    // Emit Locking only if m_lock->lock() kept the machine in Locking.
    // Synchronous locked() or finished() callbacks already emit stateChanged() for the new state.
    if (m_store.state() == LockState::Locking && m_store.lockGeneration() == lockGen) {
        Q_EMIT stateChanged();
    }
}

void LockStateMachine::onLocked()
{
    const LockTransition tx = m_store.onCompositorLocked();
    if (tx.stateChanged) {
        Q_EMIT stateChanged();
    }
}

void LockStateMachine::onFinished()
{
    QPointer<LockStateMachine> selfGuard(this);
    const LockTransition tx = m_store.onCompositorFinished();
    // Stop any running failsafe timer before emitting signals so timer state stays
    // synchronized with LockStore and cannot cancel a reentrantly started timer.
    if (tx.stopReleaseFailsafe) {
        m_releaseFailsafe.stop();
    }
    m_activeAuthGeneration = 0;
    if (!tx.stateChanged) {
        return;
    }
    Q_EMIT stateChanged();
    if (!selfGuard) {
        return;
    }
    if (tx.emitUnlocked) {
        Q_EMIT unlocked();
    }
}

void LockStateMachine::authenticate(const QString& password)
{
    QPointer<LockStateMachine> selfGuard(this);
    const LockTransition tx = m_store.beginAuthenticate();
    if (!tx.startAuth) {
        return;
    }
    const uint32_t authGen = tx.authGeneration;
    m_activeAuthGeneration = authGen;
    if (tx.stateChanged) {
        Q_EMIT stateChanged();
        if (!selfGuard) {
            return;
        }
    }
    if (m_store.state() == LockState::Authenticating && m_store.authGeneration() == authGen) {
        m_authenticator->authenticate(m_store.cold().userName, password);
    }
}

void LockStateMachine::onAuthSucceeded()
{
    QPointer<LockStateMachine> selfGuard(this);
    const LockTransition tx = m_store.onAuthSucceeded(m_activeAuthGeneration);
    if (!tx.stateChanged) {
        return;
    }
    m_activeAuthGeneration = 0;
    const uint32_t lockGen = m_store.lockGeneration();
    // Arm the release failsafe before emitting signals so a synchronous finishUnlock()
    // inside stateChanged() or aboutToUnlock() stops the timer cleanly.
    if (tx.startReleaseFailsafe) {
        m_releaseFailsafe.start(ReleaseFailsafeMs);
    }
    Q_EMIT stateChanged();
    if (!selfGuard) {
        return;
    }
    if (tx.emitAboutToUnlock && m_store.state() == LockState::Releasing && m_store.lockGeneration() == lockGen) {
        Q_EMIT aboutToUnlock();
    }
}

void LockStateMachine::applyUnlockTransition(const LockTransition& tx)
{
    if (!tx.stateChanged) {
        return;
    }
    QPointer<LockStateMachine> selfGuard(this);
    if (tx.stopReleaseFailsafe) {
        m_releaseFailsafe.stop();
    }
    // LockStore has already transitioned to Unlocked, so a synchronous finished()
    // callback from unlockAndDestroy() sees Unlocked and cannot double-emit unlocked().
    if (tx.releaseCompositorLock) {
        m_lock->unlockAndDestroy();
        if (!selfGuard) {
            return;
        }
    }
    Q_EMIT stateChanged();
    if (!selfGuard) {
        return;
    }
    if (tx.emitUnlocked) {
        Q_EMIT unlocked();
    }
}

void LockStateMachine::finishUnlock()
{
    applyUnlockTransition(m_store.finishUnlock());
}

void LockStateMachine::onReleaseFailsafeTimeout()
{
    applyUnlockTransition(m_store.onReleaseFailsafeTimeout());
}

void LockStateMachine::onAuthFailed(const QString& reason)
{
    QPointer<LockStateMachine> selfGuard(this);
    const LockTransition tx = m_store.onAuthFailed(m_activeAuthGeneration);
    if (!tx.stateChanged) {
        return;
    }
    const QString failureReason = reason;
    m_activeAuthGeneration = 0;
    Q_EMIT stateChanged();
    if (!selfGuard) {
        return;
    }
    if (tx.emitAuthFailed) {
        Q_EMIT authenticationFailed(failureReason);
    }
}

} // namespace PhosphorServiceLock
