// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceLock/LockStore.h>

#include <limits>
#include <utility>

namespace PhosphorServiceLock {

namespace {

[[nodiscard]] constexpr uint32_t nextNonZeroGeneration(uint32_t current) noexcept
{
    const uint32_t next = current + 1u;
    return next == 0u ? 1u : next;
}

} // namespace

LockStore::LockStore(QString userName)
    : m_cold{std::move(userName)}
{
}

void LockStore::setUserName(QString userName)
{
    m_cold.userName = std::move(userName);
}

LockTransition LockStore::requestLock() noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Unlocked) {
        return tx;
    }
    m_hot.state = LockState::Locking;
    m_hot.flags = 0;
    m_hot.lockGeneration = nextNonZeroGeneration(m_hot.lockGeneration);
    m_hot.failedAttempts = 0;
    tx.stateChanged = true;
    tx.requestCompositorLock = true;
    return tx;
}

LockTransition LockStore::adoptCompositorLock(bool granted) noexcept
{
    LockTransition tx = requestLock();
    // The process has the lock object, so there is nothing to request.
    tx.requestCompositorLock = false;
    if (tx.stateChanged && granted) {
        m_hot.state = LockState::Locked;
    }
    return tx;
}

LockTransition LockStore::onCompositorLocked() noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Locking) {
        return tx;
    }
    m_hot.state = LockState::Locked;
    tx.stateChanged = true;
    return tx;
}

LockTransition LockStore::onCompositorFinished() noexcept
{
    LockTransition tx;
    tx.stopReleaseFailsafe = true;
    if (m_hot.state == LockState::Unlocked) {
        m_hot.flags = 0;
        return tx;
    }
    const bool wasReleasing = (m_hot.state == LockState::Releasing);
    if ((m_hot.flags & LockHot::FlagAuthInFlight) != 0) {
        // Invalidate any in-flight authentication attempt so a late reply cannot
        // match a subsequent lock cycle.
        m_hot.authGeneration = nextNonZeroGeneration(m_hot.authGeneration);
    }
    m_hot.state = LockState::Unlocked;
    m_hot.flags = 0;
    m_hot.failedAttempts = 0;
    tx.stateChanged = true;
    tx.emitUnlocked = wasReleasing;
    return tx;
}

LockTransition LockStore::beginAuthenticate() noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Locked || isAuthInFlight()) {
        return tx;
    }
    m_hot.authGeneration = nextNonZeroGeneration(m_hot.authGeneration);
    m_hot.flags |= LockHot::FlagAuthInFlight;
    m_hot.state = LockState::Authenticating;
    tx.stateChanged = true;
    tx.startAuth = true;
    tx.authGeneration = m_hot.authGeneration;
    return tx;
}

LockTransition LockStore::onAuthSucceeded(uint32_t generation) noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Authenticating || !isAuthInFlight() || generation == 0
        || generation != m_hot.authGeneration) {
        return tx;
    }
    m_hot.flags &= static_cast<uint8_t>(~LockHot::FlagAuthInFlight);
    m_hot.flags |= LockHot::FlagReleaseTimerArmed;
    m_hot.state = LockState::Releasing;
    tx.stateChanged = true;
    tx.startReleaseFailsafe = true;
    tx.emitAboutToUnlock = true;
    return tx;
}

LockTransition LockStore::onAuthFailed(uint32_t generation) noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Authenticating || !isAuthInFlight() || generation == 0
        || generation != m_hot.authGeneration) {
        return tx;
    }
    m_hot.flags &= static_cast<uint8_t>(~LockHot::FlagAuthInFlight);
    if (m_hot.failedAttempts < std::numeric_limits<uint32_t>::max()) {
        ++m_hot.failedAttempts;
    }
    m_hot.state = LockState::Locked;
    tx.stateChanged = true;
    tx.emitAuthFailed = true;
    return tx;
}

LockTransition LockStore::finishUnlock() noexcept
{
    LockTransition tx;
    if (m_hot.state != LockState::Releasing) {
        return tx;
    }
    m_hot.flags &= static_cast<uint8_t>(~(LockHot::FlagReleaseTimerArmed | LockHot::FlagAuthInFlight));
    m_hot.state = LockState::Unlocked;
    m_hot.failedAttempts = 0;
    tx.stateChanged = true;
    tx.stopReleaseFailsafe = true;
    tx.releaseCompositorLock = true;
    tx.emitUnlocked = true;
    return tx;
}

LockTransition LockStore::onReleaseFailsafeTimeout() noexcept
{
    return finishUnlock();
}

} // namespace PhosphorServiceLock
