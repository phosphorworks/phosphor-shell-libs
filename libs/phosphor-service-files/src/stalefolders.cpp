// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "stalefolders.h"

namespace PhosphorServiceFiles {

StaleFolders& StaleFolders::shared()
{
    static auto* const s_shared = new StaleFolders;
    return *s_shared;
}

} // namespace PhosphorServiceFiles
