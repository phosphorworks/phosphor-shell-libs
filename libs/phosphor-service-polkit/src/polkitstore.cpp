// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePolkit/PolkitStore.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace PhosphorServicePolkit {

namespace {

constexpr bool isTerminalOutcome(PolkitPhase phase) noexcept
{
    return phase == PolkitPhase::Success || phase == PolkitPhase::Failed || phase == PolkitPhase::Cancelled;
}

constexpr bool isSessionPhase(PolkitPhase phase) noexcept
{
    return phase == PolkitPhase::Starting || phase == PolkitPhase::Prompt || phase == PolkitPhase::Checking;
}

} // namespace

PolkitStore::PolkitStore(QString sessionId, QString objectPath) noexcept
{
    m_cold.sessionId = std::move(sessionId);
    m_cold.objectPath = std::move(objectPath);
}

uint64_t PolkitStore::nextNonZeroGeneration(uint64_t& counter) noexcept
{
    ++counter;
    if (counter == 0) {
        ++counter;
    }
    return counter;
}

void PolkitStore::setFlag(uint8_t flag, bool on) noexcept
{
    if (on) {
        m_hot.flags |= flag;
    } else {
        m_hot.flags &= static_cast<uint8_t>(~flag);
    }
}

void PolkitStore::clearActiveRequestFields() noexcept
{
    setFlag(PolkitHot::FlagHasActiveRequest, false);
    setFlag(PolkitHot::FlagAnswered, false);
    setFlag(PolkitHot::FlagSawError, false);
    setFlag(PolkitHot::FlagEcho, false);
    m_hot.failedAttempts = 0;
    m_hot.selectedIdentity = 0;
    m_hot.identityCount = 0;
    m_cold.actionId.clear();
    m_cold.message.clear();
    m_cold.iconName.clear();
    m_cold.cookie.clear();
    m_cold.details.clear();
    m_cold.identities.clear();
    m_cold.prompt.clear();
}

void PolkitStore::populateActiveRequest(PolkitRequestData data)
{
    m_cold.actionId = std::move(data.actionId);
    m_cold.message = std::move(data.message);
    m_cold.iconName = std::move(data.iconName);
    m_cold.details = std::move(data.details);
    m_cold.cookie = std::move(data.cookie);
    m_cold.identities = std::move(data.identities);
    m_cold.prompt.clear();

    setFlag(PolkitHot::FlagHasActiveRequest, true);
    setFlag(PolkitHot::FlagHasActiveSession, false);
    setFlag(PolkitHot::FlagAnswered, false);
    setFlag(PolkitHot::FlagSawError, false);
    setFlag(PolkitHot::FlagEcho, false);
    m_hot.failedAttempts = 0;
    m_hot.selectedIdentity = 0;
    m_hot.identityCount =
        static_cast<int32_t>(std::min<qsizetype>(m_cold.identities.size(), std::numeric_limits<int32_t>::max()));
}

bool PolkitStore::setRegistered(bool isRegistered) noexcept
{
    if (registered() == isRegistered) {
        return false;
    }
    setFlag(PolkitHot::FlagRegistered, isRegistered);
    return true;
}

uint64_t PolkitStore::reserveRequestGeneration() noexcept
{
    return nextNonZeroGeneration(m_hot.requestGeneration);
}

PolkitTransition PolkitStore::activateReservedRequest(uint64_t reservedGeneration, PolkitRequestData data)
{
    PolkitTransition tx;
    if (reservedGeneration == 0 || m_hot.requestGeneration != reservedGeneration || hasActiveRequest()) {
        return tx;
    }

    const PolkitPhase oldPhase = m_hot.phase;
    populateActiveRequest(std::move(data));
    m_hot.phase = PolkitPhase::Idle;

    tx.accepted = true;
    tx.stateChanged = (oldPhase != PolkitPhase::Idle);
    tx.activeRequestChanged = true;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

PolkitTransition PolkitStore::beginRequest(PolkitRequestData data)
{
    PolkitTransition tx;
    const bool hadRequest = hasActiveRequest();
    const bool hadSession = hasActiveSession();

    const uint64_t generation = reserveRequestGeneration();
    if (hadRequest) {
        (void)stopSession();
        clearActiveRequestFields();
        tx.completePreviousResult = true;
        tx.stopSession = hadSession;
        tx.cancelSession = hadSession;
        tx.emitAuthenticationCancelled = true;
    }

    const PolkitPhase oldPhase = m_hot.phase;
    populateActiveRequest(std::move(data));
    m_hot.phase = PolkitPhase::Idle;

    tx.accepted = true;
    tx.stateChanged = hadRequest || (oldPhase != PolkitPhase::Idle);
    tx.activeRequestChanged = true;
    tx.requestGeneration = generation;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

PolkitTransition PolkitStore::beginAuthenticate(bool hasSessionFactory)
{
    PolkitTransition tx;
    if (!hasActiveRequest() || hasActiveSession()
        || (m_hot.phase != PolkitPhase::Idle && m_hot.phase != PolkitPhase::Starting)) {
        return tx;
    }

    if (m_hot.selectedIdentity < 0 || m_hot.selectedIdentity >= m_hot.identityCount || !hasSessionFactory) {
        tx = settleActive(PolkitPhase::Failed);
        tx.settleFailed = true;
        return tx;
    }

    const PolkitPhase oldPhase = m_hot.phase;
    m_hot.phase = PolkitPhase::Starting;
    setFlag(PolkitHot::FlagAnswered, false);
    setFlag(PolkitHot::FlagSawError, false);
    const uint64_t sessionGen = nextNonZeroGeneration(m_hot.sessionGeneration);

    tx.accepted = true;
    tx.stateChanged = (oldPhase != PolkitPhase::Starting);
    tx.startSession = true;
    tx.identityIndex = m_hot.selectedIdentity;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = sessionGen;
    return tx;
}

bool PolkitStore::attachSession(uint64_t sessionGeneration) noexcept
{
    if (!hasActiveRequest() || hasActiveSession() || sessionGeneration == 0
        || sessionGeneration != m_hot.sessionGeneration || m_hot.phase != PolkitPhase::Starting) {
        return false;
    }
    setFlag(PolkitHot::FlagHasActiveSession, true);
    return true;
}

PolkitTransition PolkitStore::onPromptRequested(uint64_t sessionGeneration, const QString& prompt, bool echo)
{
    PolkitTransition tx;
    if (!isCurrentSession(sessionGeneration)) {
        return tx;
    }

    tx.promptChanged = (m_cold.prompt != prompt);
    tx.echoChanged = (this->echo() != echo);
    m_cold.prompt = prompt;
    setFlag(PolkitHot::FlagEcho, echo);

    const PolkitPhase oldPhase = m_hot.phase;
    m_hot.phase = PolkitPhase::Prompt;
    ++m_hot.promptSequence;
    if (m_hot.promptSequence == 0) {
        ++m_hot.promptSequence;
    }

    tx.accepted = true;
    tx.stateChanged = (oldPhase != PolkitPhase::Prompt);
    tx.emitPromptRequested = true;
    tx.promptSequence = m_hot.promptSequence;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

PolkitTransition PolkitStore::onRespond() noexcept
{
    PolkitTransition tx;
    if (!inputReady()) {
        return tx;
    }

    setFlag(PolkitHot::FlagAnswered, true);
    m_hot.phase = PolkitPhase::Checking;

    tx.accepted = true;
    tx.stateChanged = true;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

bool PolkitStore::onSessionError(uint64_t sessionGeneration) noexcept
{
    if (!isCurrentSession(sessionGeneration)) {
        return false;
    }
    setFlag(PolkitHot::FlagSawError, true);
    return true;
}

PolkitTransition PolkitStore::onSessionCompleted(uint64_t sessionGeneration, bool gained)
{
    PolkitTransition tx;
    if (!hasActiveRequest() || sessionGeneration == 0 || sessionGeneration != m_hot.sessionGeneration
        || !isSessionPhase(m_hot.phase)) {
        return tx;
    }

    if (gained) {
        if (!hasActiveSession()) {
            return tx;
        }
        tx = settleActive(PolkitPhase::Success);
        tx.cancelSession = false;
        return tx;
    }

    const bool wasAnswered = answered();
    const bool hadError = sawError();
    const bool hadSession = hasActiveSession();

    (void)stopSession();
    if (m_hot.failedAttempts < kMaximumAttempts) {
        ++m_hot.failedAttempts;
    }

    if (m_hot.failedAttempts >= kMaximumAttempts) {
        tx.accepted = true;
        tx.stopSession = hadSession;
        tx.cancelSession = false;
        tx.emitAuthenticationError = !hadError;
        tx.settleFailed = true;
        tx.requestGeneration = m_hot.requestGeneration;
        tx.sessionGeneration = m_hot.sessionGeneration;
        return tx;
    }

    if (!wasAnswered) {
        const PolkitPhase oldPhase = m_hot.phase;
        m_hot.phase = PolkitPhase::Unavailable;
        tx.accepted = true;
        tx.stateChanged = (oldPhase != PolkitPhase::Unavailable);
        tx.stopSession = hadSession;
        tx.cancelSession = false;
        tx.emitAuthenticationError = !hadError;
        tx.requestGeneration = m_hot.requestGeneration;
        tx.sessionGeneration = m_hot.sessionGeneration;
        return tx;
    }

    const PolkitPhase oldPhase = m_hot.phase;
    m_hot.phase = PolkitPhase::Starting;
    tx.accepted = true;
    tx.stateChanged = (oldPhase != PolkitPhase::Starting);
    tx.stopSession = hadSession;
    tx.cancelSession = false;
    tx.emitAuthenticationError = !hadError;
    tx.queueRetry = true;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

PolkitTransition PolkitStore::selectIdentity(int32_t index) noexcept
{
    PolkitTransition tx;
    if (!canSelectIdentity(index)) {
        return tx;
    }

    const bool hadSession = hasActiveSession();
    (void)stopSession();
    const PolkitPhase oldPhase = m_hot.phase;
    m_hot.selectedIdentity = index;
    m_hot.phase = PolkitPhase::Starting;

    tx.accepted = true;
    tx.stateChanged = (oldPhase != PolkitPhase::Starting);
    tx.stopSession = hadSession;
    tx.cancelSession = hadSession;
    tx.startSession = true;
    tx.identityIndex = index;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

PolkitTransition PolkitStore::beginRetry() noexcept
{
    PolkitTransition tx;
    if (!canRetry()) {
        return tx;
    }

    setFlag(PolkitHot::FlagAnswered, false);
    setFlag(PolkitHot::FlagSawError, false);
    (void)nextNonZeroGeneration(m_hot.sessionGeneration);
    m_hot.phase = PolkitPhase::Starting;
    tx.accepted = true;
    tx.stateChanged = true;
    tx.startSession = true;
    tx.identityIndex = m_hot.selectedIdentity;
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

uint64_t PolkitStore::stopSession() noexcept
{
    setFlag(PolkitHot::FlagHasActiveSession, false);
    setFlag(PolkitHot::FlagAnswered, false);
    setFlag(PolkitHot::FlagSawError, false);
    return nextNonZeroGeneration(m_hot.sessionGeneration);
}

PolkitTransition PolkitStore::settleActive(PolkitPhase outcome)
{
    PolkitTransition tx;
    if (!hasActiveRequest() || !isTerminalOutcome(outcome)) {
        return tx;
    }

    const bool hadSession = hasActiveSession();
    (void)stopSession();
    clearActiveRequestFields();

    const PolkitPhase oldPhase = m_hot.phase;
    m_hot.phase = outcome;

    tx.accepted = true;
    tx.stateChanged = (oldPhase != outcome);
    tx.activeRequestChanged = true;
    tx.stopSession = hadSession;
    tx.cancelSession = hadSession;
    tx.emitAuthenticationCancelled = (outcome == PolkitPhase::Cancelled);
    tx.emitAuthenticationCompleted = (outcome != PolkitPhase::Cancelled);
    tx.gainedAuthorization = (outcome == PolkitPhase::Success);
    tx.requestGeneration = m_hot.requestGeneration;
    tx.sessionGeneration = m_hot.sessionGeneration;
    return tx;
}

} // namespace PhosphorServicePolkit
