// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceLock/phosphorservicelock_export.h>

#include <QString>

#include <cstdint>

namespace PhosphorServiceLock {

/// Compact session-lock lifecycle state.
enum class LockState : uint8_t {
    Unlocked = 0,
    Locking = 1,
    Locked = 2,
    Authenticating = 3,
    Releasing = 4,
};

/// Compact 16-byte hot state for `LockStore`.
///
/// Packs the lock state, active flags, generational lock and authentication
/// epochs, and failed attempt counter separate from cold user metadata.
struct LockHot
{
    static constexpr uint8_t FlagAuthInFlight = 1u << 0;
    static constexpr uint8_t FlagReleaseTimerArmed = 1u << 1;

    LockState state = LockState::Unlocked;
    uint8_t flags = 0;
    uint16_t reserved = 0;
    uint32_t lockGeneration = 0;
    uint32_t authGeneration = 0;
    uint32_t failedAttempts = 0;
};
static_assert(sizeof(LockHot) == 16);

/// Cold metadata for `LockStore`.
struct LockCold
{
    QString userName;
};

/// Pure value-type side effects produced by a `LockStore` transition.
struct LockTransition
{
    bool stateChanged = false;
    bool requestCompositorLock = false;
    bool releaseCompositorLock = false;
    bool startAuth = false;
    bool startReleaseFailsafe = false;
    bool stopReleaseFailsafe = false;
    bool emitAboutToUnlock = false;
    bool emitUnlocked = false;
    bool emitAuthFailed = false;
    uint32_t authGeneration = 0;
};

/// QObject-free, Wayland-free, PAM-free session-lock state store.
///
/// Tracks the lock lifecycle in a 16-byte `LockHot` block with generational
/// lock and authentication epochs. Evaluates every state transition as a pure
/// `LockTransition` value with zero steady-state heap allocations.
class PHOSPHORSERVICELOCK_EXPORT LockStore
{
public:
    explicit LockStore(QString userName = {});

    [[nodiscard]] const LockHot& hot() const noexcept
    {
        return m_hot;
    }

    [[nodiscard]] const LockCold& cold() const noexcept
    {
        return m_cold;
    }

    [[nodiscard]] LockState state() const noexcept
    {
        return m_hot.state;
    }

    [[nodiscard]] bool isLocked() const noexcept
    {
        return m_hot.state == LockState::Locked || m_hot.state == LockState::Authenticating
            || m_hot.state == LockState::Releasing;
    }

    [[nodiscard]] bool isAuthInFlight() const noexcept
    {
        return (m_hot.flags & LockHot::FlagAuthInFlight) != 0;
    }

    [[nodiscard]] bool isReleaseTimerArmed() const noexcept
    {
        return (m_hot.flags & LockHot::FlagReleaseTimerArmed) != 0;
    }

    [[nodiscard]] uint32_t lockGeneration() const noexcept
    {
        return m_hot.lockGeneration;
    }

    [[nodiscard]] uint32_t authGeneration() const noexcept
    {
        return m_hot.authGeneration;
    }

    [[nodiscard]] uint32_t failedAttempts() const noexcept
    {
        return m_hot.failedAttempts;
    }

    void setUserName(QString userName);

    /// Request a compositor lock. Only valid from `Unlocked`.
    [[nodiscard]] LockTransition requestLock() noexcept;

    /// Take over a compositor lock that the process already holds, as after a hot
    /// reload. @p granted tells whether the compositor confirmed it: `Locked`,
    /// else `Locking`. Only valid from `Unlocked`.
    [[nodiscard]] LockTransition adoptCompositorLock(bool granted) noexcept;

    /// Compositor confirmed the lock. Only valid from `Locking`.
    [[nodiscard]] LockTransition onCompositorLocked() noexcept;

    /// Compositor refused or ended the lock. Always clears state back to `Unlocked`.
    [[nodiscard]] LockTransition onCompositorFinished() noexcept;

    /// Begin verifying credentials. Only valid from `Locked` when no attempt is in flight.
    [[nodiscard]] LockTransition beginAuthenticate() noexcept;

    /// Authentication succeeded for @p generation. Ignores stale generations.
    [[nodiscard]] LockTransition onAuthSucceeded(uint32_t generation) noexcept;

    /// Authentication failed for @p generation. Ignores stale generations.
    [[nodiscard]] LockTransition onAuthFailed(uint32_t generation) noexcept;

    /// Release the compositor lock after lock surfaces finish exiting. Only valid from `Releasing`.
    [[nodiscard]] LockTransition finishUnlock() noexcept;

    /// Release the compositor lock when the release failsafe timeout expires.
    [[nodiscard]] LockTransition onReleaseFailsafeTimeout() noexcept;

private:
    LockHot m_hot;
    LockCold m_cold;
};

} // namespace PhosphorServiceLock
