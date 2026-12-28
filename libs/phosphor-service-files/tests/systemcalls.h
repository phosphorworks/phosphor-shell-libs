// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>

#include <functional>

#include <sys/types.h>

/// Fakes of the calls of the C library that tell who can change a file. A test
/// cannot make a file of root, so it says that it is one.
///
/// Each file belongs to root while the fakes are on, and only root can write
/// it. `setRights()` makes an exception for one file.
///
/// They also refuse the start of each program that is not in the test folder.
namespace SystemCalls {

struct Rights
{
    uid_t owner = 0;
    /// The bits that the mode has on top of 0755.
    mode_t extraMode = 0;
    /// What access() says about the right to write: an `errno` value, or 0 when
    /// the user can write.
    int writeError = 13; // EACCES
    /// The system gives no data about the file.
    bool isUnknown = false;
};

/// Turns the fakes off, and forgets all that a test set.
void reset();
void playRoot();
void setRights(const QByteArray& path, const Rights& rights);
/// The user of the program, for geteuid().
/// The files of the real user then belong to this one, for fstat().
void setUser(uid_t user);
/// The owner of each file that fstat() gives.
void setFileOwner(uid_t owner);
/// Each write into a regular file by a thread of the library fails.
void setWriteError(int error);
/// Each fsync() by a thread of the library fails.
void setSyncError(int error);
/// The library cannot open a file with this name. Root can open a file with no
/// rights, so a mode is not enough for that.
void setOpenError(const QByteArray& name, int error);
/// Runs one time, when the library looks whether it may execute a program.
/// The app link has been read and checked then.
void setBeforeStart(std::function<void()> act);
/// Runs one time, after a thread of the library opened a file with this name.
void setAfterOpen(const QByteArray& name, std::function<void()> act);

/// The programs that started since `reset()`. The count is right as soon as the
/// library knows the result of a start.
[[nodiscard]] int startCount();

/// Only programs below this folder can start.
void setProgramFolder(const QByteArray& folder);

} // namespace SystemCalls
