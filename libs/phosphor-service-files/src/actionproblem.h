// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <PhosphorServiceFiles/FileEntry.h>

#include <QByteArray>
#include <QString>

namespace PhosphorServiceFiles {

struct ActionProblem
{
    FileActionError error = FileActionError::OtherError;
    QString reason;
    FileNameError nameError = FileNameError::Empty;
    FolderState folderState = FolderState::Ready;
    /// The name that the entry has now, when the failure left it at a new one.
    QByteArray leftAt = {};
    /// Files of the entry are gone.
    bool isPartial = false;
};

/// What an `errno` value means for the user.
[[nodiscard]] FileActionError errorOf(int error);

/// The problem of a call that failed in the folder. `what` is a sentence with
/// no end, such as `Cannot rename "a" to "b"`.
[[nodiscard]] ActionProblem systemProblem(const Descriptor& folder, int error, const QString& what);

/// Another program changed or replaced the entry.
[[nodiscard]] ActionProblem changedProblem(const QString& what);

} // namespace PhosphorServiceFiles
