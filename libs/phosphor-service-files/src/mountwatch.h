// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

namespace PhosphorServiceFiles {

/// Tells if something was mounted or unmounted since its start.
class MountWatch
{
public:
    MountWatch();

    /// True from the first change on, and also when the system does not tell it.
    [[nodiscard]] bool haveChanged();

private:
    Descriptor m_table;
    bool m_haveChanged = false;
};

} // namespace PhosphorServiceFiles
