// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QByteArrayList>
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
    /// What is where after a copy or a move. `reason` has the same as text.
    FileOutcome outcome = FileOutcome::Unchanged;
    bool isNewComplete = false;
    QByteArrayList hiddenNames = {};
    /// The name of the new entry, when it is there and has no hidden one.
    QByteArray newName = {};
    TargetFolder targetFolder = TargetFolder::AtItsPlace;
    /// See `FileActionFailure::refusedName`.
    QByteArray refusedName = {};
    /// See `FileActionFailure::writeError`.
    FileActionError writeError = FileActionError::NoError;
    /// See `FileActionFailure::canBeInTrash`.
    bool canBeInTrash = false;
    /// See `FileActionFailure::isUnsure`.
    bool isUnsure = false;
    /// See `FileActionFailure::canOriginalBeThere`, `hasHiddenCopy` and `isOriginalHidden`.
    bool canOriginalBeThere = false;
    bool hasHiddenCopy = false;
    bool isOriginalHidden = false;
    /// See `FileActionFailure::replacedAt`.
    QByteArray replacedAt = {};
    /// See `FileActionFailure::replacedState`.
    ReplacedState replacedState = ReplacedState::NotTold;
    /// The entry left its name for the trash, and nobody saw it come back. So nobody must ask for
    /// it again.
    bool isAway = false;
    /// The sentence of `reason` about an info file that stays in the trash.
    QString leftText = {};
};

/// What an `errno` value means for the user.
[[nodiscard]] FileActionError errorOf(int error);

/// The problem of a call that failed in the folder. `what` is a sentence with
/// no end, such as `Cannot rename "a" to "b"`.
[[nodiscard]] ActionProblem systemProblem(const Descriptor& folder, int error, const QString& what);

/// The end of a sentence that says what is where.
[[nodiscard]] QString outcomeText(FileOutcome outcome, bool isNewComplete);

/// As the user of the library gets it. `name` is the entry.
[[nodiscard]] FileActionFailure failureOf(const QByteArray& name, ActionProblem problem);

/// Tells that an entry with a hidden name stays. Does nothing for an empty name.
void tellHidden(ActionProblem& problem, const QByteArray& name);

/// The old entry of a "Replace", at the start of a sentence.
[[nodiscard]] inline QString replacedText()
{
    return QStringLiteral("The entry that it replaced");
}

/// Another program changed or replaced the entry.
[[nodiscard]] ActionProblem changedProblem(const QString& what);

} // namespace PhosphorServiceFiles
