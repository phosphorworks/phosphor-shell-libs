// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// The thread that looks up an app. Not installed, not exported.

#include <PhosphorShellLauncher/PreparedStart.h>

#include <QFuture>
#include <QString>

#include <expected>
#include <functional>

namespace PhosphorShellLauncher::Private {

using LookUpResult = std::expected<PreparedStart, QString>;

/// How many look-ups can run at a time. A later one fails at once.
inline constexpr int kMaxThreads = 16;

/// Runs `lookUp` in a thread of its own. A disk that does not answer can hold
/// that thread for ever, so nothing waits for it. The future ends with an error
/// when the application quits first, and a later result is dropped. Call it only
/// in the thread of the application object.
[[nodiscard]] QFuture<LookUpResult> runInAThread(std::function<LookUpResult()> lookUp);

} // namespace PhosphorShellLauncher::Private
