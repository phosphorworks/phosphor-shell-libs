// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QString>

#include <deque>
#include <expected>
#include <variant>

namespace PhosphorServiceFiles {

/// One call of the program. It holds all that the worker needs.
struct ActionRequest
{
    quint64 id = 0;
    FileAction action = FileAction::NoAction;
    /// Undo the last action. Only `id` and `home` count then.
    bool isUndo = false;
    QString folder;
    QString home;
    /// The entry that the action works on.
    QByteArray entry;
    /// The new name, or the base of it.
    QString name;
};

/// An entry that an action made. Its undo removes the entry.
struct MadeEntry
{
    QByteArray name;
    Node node;
    /// The text of a link.
    QByteArray linkTarget;
};

/// An entry that got a new name. Its undo gives the old name back.
struct RenamedEntry
{
    QByteArray from;
    QByteArray to;
    NodeId id;
};

struct UndoStep
{
    FileAction action = FileAction::NoAction;
    /// The undo works here, also when the program has another folder now.
    QString folder;
    std::variant<MadeEntry, RenamedEntry> change;
};

/// The most steps that can be undone.
inline constexpr std::size_t kMaxUndoSteps = 50;

struct ActionProblem
{
    FileActionError error = FileActionError::OtherError;
    QString reason;
    FileNameError nameError = FileNameError::Empty;
    FolderState folderState = FolderState::Ready;
    /// The name that the entry has now, when the failure left it at a new one.
    QByteArray leftAt = {};
};

/// Does the actions, one after the other, and keeps what undo needs. It has no
/// thread and no signals.
class ActionRunner
{
public:
    [[nodiscard]] FileActionResult run(const ActionRequest& request);
    /// The action that the next undo takes back.
    [[nodiscard]] FileAction nextUndo() const;

private:
    /// The name that the entry has after the action.
    using Outcome = std::expected<QByteArray, ActionProblem>;

    [[nodiscard]] Outcome act(const ActionRequest& request);
    [[nodiscard]] Outcome make(const ActionRequest& request, const Descriptor& folder);
    [[nodiscard]] Outcome rename(const ActionRequest& request, const Descriptor& folder);
    void remember(UndoStep step);

    std::deque<UndoStep> m_steps;
};

} // namespace PhosphorServiceFiles
