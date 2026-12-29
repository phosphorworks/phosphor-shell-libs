// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrycopy.h"
#include "treerecord.h"

#include <functional>
#include <optional>

namespace PhosphorServiceFiles {

/// The one place that removes the source of a move to another disk, after its
/// copy has its name in `target`.
///
/// `before` is the source from before the copy. The source stays as a whole when the
/// folder of the copy cannot be written to the disk, when the target folder is not at
/// its path, when the copy is not surely there, when anything in the source is
/// different now, or after a stop. The look at the copy comes again directly before the
/// removal, and before each file and folder that goes. Only what is in the record goes.
/// The result tells why something stays and what is where, or is empty when the source
/// is gone.
[[nodiscard]] std::optional<ActionProblem> removeSource(const CopySource& source, const TreeRecord& before,
                                                        const CopyTarget& target, const CopiedEntry& copy,
                                                        const std::function<bool()>& shouldStop,
                                                        const std::function<bool()>& isEnding);

} // namespace PhosphorServiceFiles
