// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mountwatch.h"

#include <fcntl.h>
#include <poll.h>

namespace PhosphorServiceFiles {

MountWatch::MountWatch()
    : m_table(::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC))
{
}

bool MountWatch::haveChanged()
{
    // The kernel tells each change only once for an open file.
    pollfd table{.fd = m_table.get(), .events = POLLPRI, .revents = 0};
    m_haveChanged = m_haveChanged || !m_table.isValid() || ::poll(&table, 1, 0) != 0;
    return m_haveChanged;
}

} // namespace PhosphorServiceFiles
