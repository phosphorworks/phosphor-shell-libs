// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) ISessionLock backed by the foundation
// ext-session-lock-v1 client. The production state machine wires this to the
// compositor; it forwards PhosphorWayland::SessionLock's locked / finished
// signals into the seam and delegates the lock / unlock requests.

#include "isessionlock.h"

namespace PhosphorServiceLock {

/// The session lock of the process, as one lock service sees it.
///
/// The SessionLock below belongs to the process and not to this object. A hot
/// reload destroys the lock service while the session can be locked, and a
/// reload that fails leaves the process without one. The compositor can answer
/// in that time, and it does not repeat `locked` or `finished`. So something
/// must always listen, and the next service then reads the true state.
///
/// One object drives the lock at a time. Another one that exists beside it holds
/// nothing, and its lock() ends with `finished`.
class WaylandSessionLock : public ISessionLock
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WaylandSessionLock)

public:
    explicit WaylandSessionLock(QObject* parent = nullptr);
    ~WaylandSessionLock() override;

    void lock() override;
    void unlockAndDestroy() override;
    [[nodiscard]] bool isLocked() const override;
    [[nodiscard]] bool isHeld() const override;

private:
    const bool m_drivesTheLock;
};

} // namespace PhosphorServiceLock
