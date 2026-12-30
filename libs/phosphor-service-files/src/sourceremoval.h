// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "clockwait.h"
#include "descriptor.h"
#include "entrycopy.h"
#include "treerecord.h"

#include <functional>
#include <optional>

namespace PhosphorServiceFiles {

/// The source of a move, from before the copy.
struct SourceRecord
{
    TreeRecord tree;
    /// What `waitForLaterTimes()` gave for it.
    ClockWait times;
    /// The copy read exactly what is in the record (`EntryCopy::hasRead()`). Another entry
    /// can have the name during the copy, and the recorded one can be back after it.
    bool isRead = false;
};

/// The one place that removes the source of a move to another disk, after its
/// copy has its name in `target`.
///
/// The source stays as a whole when its disk cannot show a change, when the copy read
/// something else than what is in the record, when the folder of the copy cannot be written
/// to the disk, when the target folder is not at its path, when the copy is not surely there,
/// when anything in the source is different now, or after a stop. The looks at the copy and at
/// the clock come again directly before the removal, and before each file that goes. Only what
/// is in the record goes. The result tells why something stays and what is where, or is empty
/// when the source is gone.
[[nodiscard]] std::optional<ActionProblem> removeSource(const CopySource& source, const SourceRecord& before,
                                                        const CopyTarget& target, const CopiedEntry& copy,
                                                        const std::function<bool()>& shouldStop,
                                                        const std::function<bool()>& isEnding);

} // namespace PhosphorServiceFiles
