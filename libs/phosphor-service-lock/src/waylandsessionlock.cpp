// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "waylandsessionlock.h"

#include <PhosphorWayland/SessionLock.h>

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcWaylandSessionLock, "phosphorservicelock.session")

namespace PhosphorServiceLock {

namespace {

// The object that drives the lock. GUI thread only, like SessionLock.
const WaylandSessionLock* s_driver = nullptr;

// Made at the first use and never destroyed. The compositor ends the lock object
// when the connection closes. A destructor at exit would run after the platform
// integration that it reads.
PhosphorWayland::SessionLock& processLock()
{
    static auto* const lock = new PhosphorWayland::SessionLock;
    return *lock;
}

} // namespace

WaylandSessionLock::WaylandSessionLock(QObject* parent)
    : ISessionLock(parent)
    , m_drivesTheLock(s_driver == nullptr)
{
    if (!m_drivesTheLock) {
        qCWarning(lcWaylandSessionLock) << "Another lock service exists in this process, so this one cannot lock";
        return;
    }
    s_driver = this;
    // The device's signals carry the same (empty) payloads as the seam's, so
    // forward them directly rather than through relay lambdas.
    connect(&processLock(), &PhosphorWayland::SessionLock::locked, this, &ISessionLock::locked);
    connect(&processLock(), &PhosphorWayland::SessionLock::finished, this, &ISessionLock::finished);
}

WaylandSessionLock::~WaylandSessionLock()
{
    if (m_drivesTheLock) {
        s_driver = nullptr;
    }
}

void WaylandSessionLock::lock()
{
    if (m_drivesTheLock) {
        processLock().lock();
        return;
    }
    // The caller waits for one answer. Queued, as SessionLock does it.
    QMetaObject::invokeMethod(this, &ISessionLock::finished, Qt::QueuedConnection);
}

void WaylandSessionLock::unlockAndDestroy()
{
    if (m_drivesTheLock) {
        processLock().unlockAndDestroy();
    }
}

bool WaylandSessionLock::isLocked() const
{
    return m_drivesTheLock && processLock().isLocked();
}

bool WaylandSessionLock::isHeld() const
{
    return m_drivesTheLock && PhosphorWayland::SessionLock::canCreateSurfaces();
}

} // namespace PhosphorServiceLock
