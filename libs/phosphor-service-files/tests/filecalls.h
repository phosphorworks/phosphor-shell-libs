// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>

#include <functional>

/// Fakes of the calls of the C library that change a folder. The library under
/// test calls them in place of the real ones. Thus a test can act as another
/// program between two calls, or as a disk that refuses a call.
///
/// They see only the calls of other threads than the main thread, and not the
/// calls of the hook itself. A test sets them while no action runs.
namespace FileCalls {

struct Call
{
    /// Such as "renameat2". For fcntl(), it is the command: "F_SETSIG",
    /// "F_SETLEASE" or "F_GETLEASE".
    QByteArray function;
    /// The name that the call reads or removes. Empty when it has none.
    QByteArray from;
    /// The name that the call makes. Empty when it has none.
    QByteArray to;
    /// The flags of statx(), else 0.
    int flags = 0;
    /// The open file of fcntl(), else -1.
    int file = -1;
};

/// Runs before each call. An `errno` value makes the call fail, and 0 lets it
/// go on.
using Hook = std::function<int(const Call&)>;

/// Call it in the main thread.
void setHook(Hook hook);

/// The disk ignores the case of ASCII letters, and it keeps the case of a name.
void setIgnoresCase(bool ignores);

/// Each entry has the same inode, as when a disk gives the inode of a removed
/// file to the next new one.
void setSameInode(bool isSame);

} // namespace FileCalls
