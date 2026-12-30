// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <functional>

/// Fakes of the calls of a save, which another program disturbs.
namespace RenameCalls {

void reset();
/// Runs one time, directly before the library changes the names.
void setBefore(std::function<void()> act);
/// Runs one time, directly after the library changed the names.
void setAfter(std::function<void()> act);
/// Runs one time, directly after the next call of "fsync", "linkat" or "openat", or after a
/// "renameat2" that `setFlagError()` refuses.
/// For "openat", only the opening of a hidden file of the library to read it counts.
void setAfterCall(const char* function, std::function<void()> act);
/// Each call with a flag gives this `errno` value, as a disk that knows none.
void setFlagError(int error);
/// Each `fchown()` gives this `errno` value.
void setOwnerError(int error);
/// Each `fsync()` gives this `errno` value.
void setSyncError(int error);
/// One call of "openat", "read" or "statx" gives this `errno` value, after `skip`
/// calls that work.
void setFaultOnce(const char* function, int error, int skip);
/// The `number`th renameat2() or linkat() that works gives this `errno` value after it, as a
/// disk that loses the answer of its server.
void setLateFault(int error, int number);
/// The calls of `fsync()` since the last `reset()`.
[[nodiscard]] int syncCount();

} // namespace RenameCalls
