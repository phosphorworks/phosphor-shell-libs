// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSession/SessionStore.h>

namespace PhosphorServiceSession {

namespace {

constexpr std::array<SessionActionSpec, kSessionActionCount> kActionSpecs = {{
    {SessionAction::PowerOff, "CanPowerOff", "PowerOff", "PowerOff"},
    {SessionAction::Reboot, "CanReboot", "Reboot", "Reboot"},
    {SessionAction::Halt, "CanHalt", "Halt", "Halt"},
    {SessionAction::Suspend, "CanSuspend", "Suspend", "Suspend"},
    {SessionAction::Hibernate, "CanHibernate", "Hibernate", "Hibernate"},
    {SessionAction::HybridSleep, "CanHybridSleep", "HybridSleep", "HybridSleep"},
    {SessionAction::SuspendThenHibernate, "CanSuspendThenHibernate", "SuspendThenHibernate", "SuspendThenHibernate"},
}};

[[nodiscard]] constexpr uint32_t nextNonZeroGeneration(uint32_t current) noexcept
{
    const uint32_t next = current + 1u;
    return next == 0u ? 1u : next;
}

} // namespace

SessionAvailability SessionStore::parseAvailability(QStringView value) noexcept
{
    switch (value.size()) {
    case 2:
        if (value == QLatin1String("no")) {
            return SessionAvailability::No;
        }
        if (value == QLatin1String("na")) {
            return SessionAvailability::NotApplicable;
        }
        return SessionAvailability::Unknown;
    case 3:
        return value == QLatin1String("yes") ? SessionAvailability::Yes : SessionAvailability::Unknown;
    default:
        if (value == QLatin1String("challenge")) {
            return SessionAvailability::Challenge;
        }
        // A program blocks the action. The words tell what the policy lets the user do about it. systemd 256 and 257 do
        // not have them. They answer "challenge" when a password can go past the block, and "no" when nothing can.
        if (value == QLatin1String("inhibited") || value == QLatin1String("inhibitor-blocked")
            || value == QLatin1String("challenge-inhibitor-blocked")) {
            return SessionAvailability::Blocked;
        }
        return SessionAvailability::Unknown;
    }
}

const SessionActionSpec& SessionStore::actionSpec(SessionAction action) noexcept
{
    const auto idx = static_cast<std::size_t>(action);
    return kActionSpecs[idx < kSessionActionCount ? idx : 0];
}

std::span<const SessionActionSpec> SessionStore::allActions() noexcept
{
    return kActionSpecs;
}

bool SessionStore::setInteractive(bool value) noexcept
{
    const bool current = interactive();
    if (current == value) {
        return false;
    }
    if (value) {
        m_hot.flags |= SessionHot::FlagInteractive;
    } else {
        m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagInteractive);
    }
    return true;
}

uint32_t SessionStore::beginCapabilityRefresh() noexcept
{
    m_hot.refreshEpoch = nextNonZeroGeneration(m_hot.refreshEpoch);
    return m_hot.refreshEpoch;
}

bool SessionStore::applyCapabilityReply(uint32_t epoch, SessionAction action, SessionAvailability value) noexcept
{
    if (epoch == 0 || epoch != m_hot.refreshEpoch) {
        return false;
    }
    const auto idx = static_cast<std::size_t>(action);
    if (idx >= kSessionActionCount) {
        return false;
    }
    if (m_hot.capabilities[idx] == value) {
        return false;
    }
    m_hot.capabilities[idx] = value;
    return true;
}

bool SessionStore::applyCapabilities(std::span<const SessionAvailability, kSessionActionCount> values) noexcept
{
    // Advance refreshEpoch so stale in-flight async Can* replies cannot overwrite batch-applied values.
    m_hot.refreshEpoch = nextNonZeroGeneration(m_hot.refreshEpoch);
    bool changed = false;
    for (std::size_t i = 0; i < kSessionActionCount; ++i) {
        if (m_hot.capabilities[i] != values[i]) {
            m_hot.capabilities[i] = values[i];
            changed = true;
        }
    }
    return changed;
}

bool SessionStore::setSessionPath(const QString& path)
{
    if (m_cold.sessionPath == path) {
        return false;
    }
    m_cold.sessionPath = path;
    if (path.isEmpty()) {
        m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagSessionResolved);
    } else {
        m_hot.flags |= SessionHot::FlagSessionResolved;
    }
    return true;
}

uint32_t SessionStore::beginSleepInhibitorRequest() noexcept
{
    if ((m_hot.flags & (SessionHot::FlagSleepInhibitorHeld | SessionHot::FlagSleepInhibitorInFlight)) != 0) {
        return 0;
    }
    m_hot.sleepInhibitorGeneration = nextNonZeroGeneration(m_hot.sleepInhibitorGeneration);
    m_hot.flags |= SessionHot::FlagSleepInhibitorInFlight;
    return m_hot.sleepInhibitorGeneration;
}

bool SessionStore::completeSleepInhibitorRequest(uint32_t generation, bool acquired) noexcept
{
    if ((m_hot.flags & SessionHot::FlagSleepInhibitorInFlight) == 0 || generation == 0
        || generation != m_hot.sleepInhibitorGeneration) {
        return false;
    }
    m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagSleepInhibitorInFlight);
    if (acquired) {
        m_hot.flags |= SessionHot::FlagSleepInhibitorHeld;
        return true;
    }
    m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagSleepInhibitorHeld);
    return false;
}

bool SessionStore::beginKeyInhibitorRequest() noexcept
{
    if ((m_hot.flags & (SessionHot::FlagKeyInhibitorHeld | SessionHot::FlagKeyInhibitorInFlight)) != 0) {
        return false;
    }
    m_hot.flags |= SessionHot::FlagKeyInhibitorInFlight;
    return true;
}

void SessionStore::completeKeyInhibitorRequest(bool acquired) noexcept
{
    if ((m_hot.flags & SessionHot::FlagKeyInhibitorInFlight) == 0) {
        return;
    }
    m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagKeyInhibitorInFlight);
    if (acquired) {
        m_hot.flags |= SessionHot::FlagKeyInhibitorHeld;
    } else {
        m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagKeyInhibitorHeld);
    }
}

SleepTransition SessionStore::onPrepareForSleep(bool beforeSleep) noexcept
{
    SleepTransition tx;
    tx.emitPrepareForSleep = true;
    tx.beforeSleep = beforeSleep;

    if (beforeSleep) {
        if (!isSleepInhibitorHeld()) {
            tx.warnMissingInhibitor = true;
            return tx;
        }
        if (isSleepHandshakePending()) {
            // A handshake is already active; do not re-emit aboutToSleep() or extend
            // the safety timer past logind's InhibitDelayMaxSec bound.
            return tx;
        }
        m_hot.flags |= SessionHot::FlagSleepHandshakePending;
        tx.emitAboutToSleep = true;
        tx.startSleepTimer = true;
        return tx;
    }

    m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagSleepHandshakePending);
    tx.stopSleepTimer = true;
    if ((m_hot.flags & (SessionHot::FlagSleepInhibitorHeld | SessionHot::FlagSleepInhibitorInFlight)) == 0) {
        tx.retakeSleepInhibitor = true;
    }
    return tx;
}

SleepTransition SessionStore::onAllowSleep() noexcept
{
    SleepTransition tx;
    m_hot.flags &= static_cast<uint8_t>(~SessionHot::FlagSleepHandshakePending);
    tx.stopSleepTimer = true;
    // Bump generation so any stale in-flight sleep inhibitor reply cannot re-arm
    // after an explicit allowSleep() release.
    if ((m_hot.flags & (SessionHot::FlagSleepInhibitorHeld | SessionHot::FlagSleepInhibitorInFlight)) != 0) {
        m_hot.flags &=
            static_cast<uint8_t>(~(SessionHot::FlagSleepInhibitorHeld | SessionHot::FlagSleepInhibitorInFlight));
        m_hot.sleepInhibitorGeneration = nextNonZeroGeneration(m_hot.sleepInhibitorGeneration);
        tx.releaseSleepInhibitor = true;
    }
    return tx;
}

SleepTransition SessionStore::onSleepTimeout() noexcept
{
    return onAllowSleep();
}

} // namespace PhosphorServiceSession
