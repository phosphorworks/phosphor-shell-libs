// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServicePolkit/phosphorservicepolkit_export.h>

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>

namespace PhosphorServicePolkit {

/// Authentication conversation phase.
///
/// Values mirror PolkitAgent::Phase so QObject adapters convert without tables.
enum class PolkitPhase : uint8_t {
    Idle = 0,
    Starting,
    Prompt,
    Checking,
    Unavailable,
    Failed,
    Success,
    Cancelled
};

/// Hot per-agent polkit state packed into 32 bytes.
struct PolkitHot
{
    static constexpr uint8_t FlagRegistered = 1u << 0;
    static constexpr uint8_t FlagHasActiveRequest = 1u << 1;
    static constexpr uint8_t FlagHasActiveSession = 1u << 2;
    static constexpr uint8_t FlagAnswered = 1u << 3;
    static constexpr uint8_t FlagSawError = 1u << 4;
    static constexpr uint8_t FlagEcho = 1u << 5;

    PolkitPhase phase = PolkitPhase::Idle;
    uint8_t flags = 0;
    uint16_t failedAttempts = 0;
    int32_t selectedIdentity = 0;
    int32_t identityCount = 0;
    uint32_t promptSequence = 0;
    uint64_t requestGeneration = 0;
    uint64_t sessionGeneration = 0;
};
static_assert(sizeof(PolkitHot) == 32);

/// Cold polkit configuration and active request metadata.
struct PolkitCold
{
    QString sessionId;
    QString objectPath;
    QString actionId;
    QString message;
    QString iconName;
    QString cookie;
    QVariantMap details;
    QStringList identities;
    QString prompt;
};

/// Decoded polkit authentication request payload.
struct PolkitRequestData
{
    QString actionId;
    QString message;
    QString iconName;
    QVariantMap details;
    QString cookie;
    QStringList identities;
};

/// Pure value-type side-effect plan produced by a PolkitStore transition.
struct PolkitTransition
{
    bool accepted = false;
    bool stateChanged = false;
    bool activeRequestChanged = false;
    bool promptChanged = false;
    bool echoChanged = false;
    bool emitPromptRequested = false;
    bool emitAuthenticationError = false;
    bool emitAuthenticationCompleted = false;
    bool emitAuthenticationCancelled = false;
    bool gainedAuthorization = false;
    bool stopSession = false;
    bool cancelSession = false;
    bool startSession = false;
    bool queueRetry = false;
    bool settleFailed = false;
    bool completePreviousResult = false;
    int32_t identityIndex = -1;
    uint32_t promptSequence = 0;
    uint64_t requestGeneration = 0;
    uint64_t sessionGeneration = 0;
};

/**
 * @brief QObject-free, polkit-qt-free state machine for PolicyKit authentication.
 *
 * Separates hot conversation flags, attempt counters, and monotonic request and
 * session generations (PolkitHot) from cold strings and request metadata
 * (PolkitCold). Every state mutation returns a PolkitTransition plan so
 * PolkitAgent executes PAM session actions and Qt signal emissions at the
 * boundary without embedding state transitions in callbacks.
 *
 * This store never holds the user's authentication response.
 */
class PHOSPHORSERVICEPOLKIT_EXPORT PolkitStore
{
public:
    static constexpr uint16_t kMaximumAttempts = 3;

    PolkitStore() = default;
    PolkitStore(QString sessionId, QString objectPath) noexcept;

    [[nodiscard]] const PolkitHot& hot() const noexcept
    {
        return m_hot;
    }

    [[nodiscard]] const PolkitCold& cold() const noexcept
    {
        return m_cold;
    }

    [[nodiscard]] bool registered() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagRegistered) != 0;
    }

    [[nodiscard]] bool hasActiveRequest() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagHasActiveRequest) != 0;
    }

    [[nodiscard]] bool hasActiveSession() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagHasActiveSession) != 0;
    }

    [[nodiscard]] PolkitPhase phase() const noexcept
    {
        return m_hot.phase;
    }

    [[nodiscard]] bool inputReady() const noexcept
    {
        return hasActiveRequest() && hasActiveSession() && m_hot.phase == PolkitPhase::Prompt;
    }

    [[nodiscard]] bool busy() const noexcept
    {
        return m_hot.phase == PolkitPhase::Starting || m_hot.phase == PolkitPhase::Checking;
    }

    [[nodiscard]] bool canRetry() const noexcept
    {
        return hasActiveRequest() && m_hot.phase == PolkitPhase::Unavailable && m_hot.failedAttempts < kMaximumAttempts;
    }

    [[nodiscard]] uint16_t failedAttempts() const noexcept
    {
        return m_hot.failedAttempts;
    }

    [[nodiscard]] int32_t selectedIdentity() const noexcept
    {
        return m_hot.selectedIdentity;
    }

    [[nodiscard]] int32_t identityCount() const noexcept
    {
        return m_hot.identityCount;
    }

    [[nodiscard]] uint64_t requestGeneration() const noexcept
    {
        return m_hot.requestGeneration;
    }

    [[nodiscard]] uint64_t sessionGeneration() const noexcept
    {
        return m_hot.sessionGeneration;
    }

    [[nodiscard]] uint32_t promptSequence() const noexcept
    {
        return m_hot.promptSequence;
    }

    [[nodiscard]] bool answered() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagAnswered) != 0;
    }

    [[nodiscard]] bool sawError() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagSawError) != 0;
    }

    [[nodiscard]] bool echo() const noexcept
    {
        return (m_hot.flags & PolkitHot::FlagEcho) != 0;
    }

    [[nodiscard]] bool canSelectIdentity(int32_t index) const noexcept
    {
        return hasActiveRequest() && index >= 0 && index < m_hot.identityCount && index != m_hot.selectedIdentity;
    }

    [[nodiscard]] bool isCurrentSession(uint64_t sessionGeneration) const noexcept
    {
        return hasActiveRequest() && hasActiveSession() && sessionGeneration != 0
            && sessionGeneration == m_hot.sessionGeneration;
    }

    /// Update the registration bit. Returns true when the value changes.
    bool setRegistered(bool registered) noexcept;

    /// Reserve the next non-zero request generation before settling a previous request.
    [[nodiscard]] uint64_t reserveRequestGeneration() noexcept;

    /// Install a request for a generation already reserved by reserveRequestGeneration().
    /// Rejects when the generation is stale or another request is still active.
    [[nodiscard]] PolkitTransition activateReservedRequest(uint64_t reservedGeneration, PolkitRequestData data);

    /// Replace any active request and install a new request in one step.
    [[nodiscard]] PolkitTransition beginRequest(PolkitRequestData data);

    /// Start a PAM authentication attempt for the selected identity.
    [[nodiscard]] PolkitTransition beginAuthenticate(bool hasSessionFactory);

    /// Attach a created session to the generation returned by beginAuthenticate().
    [[nodiscard]] bool attachSession(uint64_t sessionGeneration) noexcept;

    /// Record an incoming PAM prompt on the current session.
    [[nodiscard]] PolkitTransition onPromptRequested(uint64_t sessionGeneration, const QString& prompt, bool echo);

    /// Transition from Prompt to Checking when the user submits a response.
    [[nodiscard]] PolkitTransition onRespond() noexcept;

    /// Record a PAM error message on the current session. Returns true when current.
    [[nodiscard]] bool onSessionError(uint64_t sessionGeneration) noexcept;

    /// Handle completion of the active or starting PAM session.
    [[nodiscard]] PolkitTransition onSessionCompleted(uint64_t sessionGeneration, bool gained);

    /// Switch the selected identity on the active request and restart authentication.
    [[nodiscard]] PolkitTransition selectIdentity(int32_t index) noexcept;

    /// Begin a bounded retry from the Unavailable phase.
    [[nodiscard]] PolkitTransition beginRetry() noexcept;

    /// Invalidate and clear any active session without settling the request.
    [[nodiscard]] uint64_t stopSession() noexcept;

    /// Settle the active request with a terminal outcome (Success, Failed, or Cancelled).
    [[nodiscard]] PolkitTransition settleActive(PolkitPhase outcome);

private:
    static uint64_t nextNonZeroGeneration(uint64_t& counter) noexcept;
    void setFlag(uint8_t flag, bool on) noexcept;
    void clearActiveRequestFields() noexcept;
    void populateActiveRequest(PolkitRequestData data);

    PolkitHot m_hot;
    PolkitCold m_cold;
};

} // namespace PhosphorServicePolkit
