// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QThread>

#include <memory>

namespace PhosphorServiceFiles {

struct FolderMailbox;

/// How long the destructor of a model waits for its thread, and how long the
/// exit of the program waits for all threads together. A call into a dead
/// network folder can hang, and the program must not hang with it.
inline constexpr int kThreadGraceMs = 500;

/// Starts a thread and keeps it until it has finished. False, with no start,
/// when the exit of the program has stopped the threads already.
///
/// `std::exit()` destroys the static objects of Qt, also while a model lives.
/// A thread that then works on crashes the program. So an exit handler cancels
/// the work of each thread that is kept here, and waits for its end.
[[nodiscard]] bool startThread(const std::shared_ptr<QThread>& thread, const std::shared_ptr<FolderMailbox>& mailbox);

/// Drops each thread that has finished. One that hangs in the file system
/// stays until a later call.
void dropFinishedThreads();

} // namespace PhosphorServiceFiles
