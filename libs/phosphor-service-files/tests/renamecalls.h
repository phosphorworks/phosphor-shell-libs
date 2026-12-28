// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <functional>

/// Fakes of `renameat2()`, `fchown()` and `fsync()`, for a save that another program disturbs.
namespace RenameCalls {

void reset();
/// Runs one time, directly before the library changes the names.
void setBefore(std::function<void()> act);
/// Runs one time, directly after the library changed the names.
void setAfter(std::function<void()> act);
/// Each call with a flag gives this `errno` value, as a disk that knows none.
void setFlagError(int error);
/// Each `fchown()` gives this `errno` value.
void setOwnerError(int error);
/// Each `fsync()` gives this `errno` value.
void setSyncError(int error);
/// The calls of `fsync()` since the last `reset()`.
[[nodiscard]] int syncCount();

} // namespace RenameCalls
