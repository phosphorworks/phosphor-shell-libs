// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceSession/phosphorservicesession_export.h>

#include <QString>
#include <QStringView>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace PhosphorServiceSession {

/// Tagged power action index for `org.freedesktop.login1.Manager`.
enum class SessionAction : uint8_t {
    PowerOff = 0,
    Reboot = 1,
    Halt = 2,
    Suspend = 3,
    Hibernate = 4,
    HybridSleep = 5,
    SuspendThenHibernate = 6,
    Count = 7,
};

inline constexpr std::size_t kSessionActionCount = static_cast<std::size_t>(SessionAction::Count);

/// Parsed logind capability state.
enum class SessionAvailability : uint8_t {
    Unknown = 0,
    Yes = 1,
    No = 2,
    NotApplicable = 3,
    Challenge = 4,
    Blocked = 5,
};

/// Static D-Bus method metadata for one `SessionAction`.
struct SessionActionSpec
{
    SessionAction action = SessionAction::PowerOff;
    const char* canMethod = "";
    const char* actionMethod = "";
    const char* label = "";
};

/// Compact hot state for `SessionStore`.
///
/// Packs all seven capability bytes, state bitflags, and generational epochs
/// into 16 contiguous bytes separate from cold object path strings.
struct SessionHot
{
    static constexpr uint8_t FlagInteractive = 1u << 0;
    static constexpr uint8_t FlagSleepInhibitorHeld = 1u << 1;
    static constexpr uint8_t FlagKeyInhibitorHeld = 1u << 2;
    static constexpr uint8_t FlagSleepHandshakePending = 1u << 3;
    static constexpr uint8_t FlagSessionResolved = 1u << 4;
    static constexpr uint8_t FlagSleepInhibitorInFlight = 1u << 5;
    static constexpr uint8_t FlagKeyInhibitorInFlight = 1u << 6;

    std::array<SessionAvailability, kSessionActionCount> capabilities = {
        SessionAvailability::Unknown, SessionAvailability::Unknown, SessionAvailability::Unknown,
        SessionAvailability::Unknown, SessionAvailability::Unknown, SessionAvailability::Unknown,
        SessionAvailability::Unknown,
    };
    uint8_t flags = FlagInteractive;
    uint32_t refreshEpoch = 0;
    uint32_t sleepInhibitorGeneration = 0;
};
static_assert(sizeof(SessionHot) == 16);

/// Cold string metadata for `SessionStore`.
struct SessionCold
{
    QString sessionPath;
};

/// Pure value-type side effects produced by sleep handshake transitions.
struct SleepTransition
{
    bool emitPrepareForSleep = false;
    bool beforeSleep = false;
    bool emitAboutToSleep = false;
    bool startSleepTimer = false;
    bool stopSleepTimer = false;
    bool releaseSleepInhibitor = false;
    bool retakeSleepInhibitor = false;
    bool warnMissingInhibitor = false;
};

/// QObject-free, D-Bus-free state store for logind capabilities and sleep handshakes.
///
/// Tracks cached `Can*` capabilities in a contiguous 7-byte table and validates
/// generational refresh and inhibitor epochs. Evaluates `PrepareForSleep`
/// transitions with no heap allocations on steady-state reads.
class PHOSPHORSERVICESESSION_EXPORT SessionStore
{
public:
    SessionStore() = default;

    /// Parse a logind `Can*` reply string (`yes`, `no`, `na`, `challenge`, and the words for a block: `inhibited`,
    /// `inhibitor-blocked`, `challenge-inhibitor-blocked`). Any other value maps to `SessionAvailability::Unknown`.
    [[nodiscard]] static SessionAvailability parseAvailability(QStringView value) noexcept;

    /// Return true when an action with @p availability may be invoked (`Yes` or `Challenge`). logind refuses the plain
    /// request during a block, so `Blocked` is not one of them.
    [[nodiscard]] static constexpr bool isActionPermitted(SessionAvailability availability) noexcept
    {
        return availability == SessionAvailability::Yes || availability == SessionAvailability::Challenge;
    }

    /// Return static D-Bus method metadata for @p action.
    [[nodiscard]] static const SessionActionSpec& actionSpec(SessionAction action) noexcept;

    /// Return the static table of all seven power actions in enum order.
    [[nodiscard]] static std::span<const SessionActionSpec> allActions() noexcept;

    [[nodiscard]] const SessionHot& hot() const noexcept
    {
        return m_hot;
    }

    [[nodiscard]] const SessionCold& cold() const noexcept
    {
        return m_cold;
    }

    [[nodiscard]] SessionAvailability capability(SessionAction action) const noexcept
    {
        const auto idx = static_cast<std::size_t>(action);
        if (idx >= kSessionActionCount) {
            return SessionAvailability::Unknown;
        }
        return m_hot.capabilities[idx];
    }

    [[nodiscard]] bool canInvoke(SessionAction action) const noexcept
    {
        return isActionPermitted(capability(action));
    }

    [[nodiscard]] bool interactive() const noexcept
    {
        return (m_hot.flags & SessionHot::FlagInteractive) != 0;
    }

    bool setInteractive(bool value) noexcept;

    [[nodiscard]] bool isSessionResolved() const noexcept
    {
        return (m_hot.flags & SessionHot::FlagSessionResolved) != 0;
    }

    [[nodiscard]] bool isSleepInhibitorHeld() const noexcept
    {
        return (m_hot.flags & SessionHot::FlagSleepInhibitorHeld) != 0;
    }

    [[nodiscard]] bool isKeyInhibitorHeld() const noexcept
    {
        return (m_hot.flags & SessionHot::FlagKeyInhibitorHeld) != 0;
    }

    [[nodiscard]] bool isSleepHandshakePending() const noexcept
    {
        return (m_hot.flags & SessionHot::FlagSleepHandshakePending) != 0;
    }

    /// Start a new async capability refresh wave and return its generational epoch.
    [[nodiscard]] uint32_t beginCapabilityRefresh() noexcept;

    /// Apply one async `Can*` reply if @p epoch matches the current refresh epoch.
    /// Returns true when the cached capability value changed.
    bool applyCapabilityReply(uint32_t epoch, SessionAction action, SessionAvailability value) noexcept;

    /// Apply all seven capabilities in one batch. Returns true if any value changed.
    bool applyCapabilities(std::span<const SessionAvailability, kSessionActionCount> values) noexcept;

    /// Record the resolved logind session object path. Returns true when it changed.
    bool setSessionPath(const QString& path);

    /// Begin taking the sleep delay inhibitor. Returns a non-zero generation token,
    /// or 0 when the inhibitor is already held or in flight.
    [[nodiscard]] uint32_t beginSleepInhibitorRequest() noexcept;

    /// Complete a sleep inhibitor request for @p generation.
    /// Returns true when @p acquired is true and @p generation is still current.
    bool completeSleepInhibitorRequest(uint32_t generation, bool acquired) noexcept;

    /// Begin taking the handle-* key block inhibitor. Returns false if already held or in flight.
    [[nodiscard]] bool beginKeyInhibitorRequest() noexcept;

    /// Complete a key block inhibitor request.
    void completeKeyInhibitorRequest(bool acquired) noexcept;

    /// Advance the lock-before-sleep state machine on a `PrepareForSleep` edge.
    [[nodiscard]] SleepTransition onPrepareForSleep(bool beforeSleep) noexcept;

    /// Complete the lock-before-sleep handshake when the shell calls `allowSleep()`.
    [[nodiscard]] SleepTransition onAllowSleep() noexcept;

    /// Release the sleep inhibitor when the handshake safety timeout expires.
    [[nodiscard]] SleepTransition onSleepTimeout() noexcept;

private:
    SessionHot m_hot;
    SessionCold m_cold;
};

} // namespace PhosphorServiceSession
