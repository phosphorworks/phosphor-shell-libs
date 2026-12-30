// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "appkey.h"
#include "descriptor.h"
#include "entrymove.h"
#include "knownids.h"
#include "renaming.h"
#include "systemapps.h"
#include "transferstep.h"
#include "trashfolder.h"
#include "trashmove.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <deque>
#include <expected>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace PhosphorServiceFiles {

/// Only the links to this installed app go to the trash.
struct AppFilter
{
    QByteArray appId;
    AppFolders folders;
    QList<QByteArray> languages;
};

/// One call of the program. It holds all that the worker needs.
struct ActionRequest
{
    quint64 id = 0;
    FileAction action = FileAction::NoAction;
    /// Undo the last action. Only `id`, `home` and `trash` count then.
    bool isUndo = false;
    QString folder;
    QString home;
    TrashEnvironment trash;
    /// The entries that the action works on. Only `MoveToTrash`, and `Rename` with
    /// `isNumbered`, take more than one.
    QByteArrayList entries;
    /// The new name, or the base of it.
    QString name;
    /// The files that the user saw. Nothing for an action that takes no ids.
    std::optional<KnownIds> ids = {};
    /// Only for `MoveToTrash`.
    std::optional<AppFilter> onlyLinksTo = {};
    /// Only for `Rename`: each entry gets the new name with a number.
    bool isNumbered = false;
};

/// An entry that an action made. Its undo removes an empty folder or a link,
/// and moves a text file to the trash.
struct MadeEntry
{
    QByteArray name;
    Node node;
    /// The text of a link.
    QByteArray linkTarget;
};

struct UndoStep
{
    FileAction action = FileAction::NoAction;
    /// The undo works here, also when the program has another folder now.
    /// `Transfers` has its own folder.
    QString folder;
    std::variant<MadeEntry, RenamedEntry, RenameUndo, std::vector<TrashedEntry>, Transfers> change;
};

/// The most steps that can be undone.
inline constexpr std::size_t kMaxUndoSteps = 50;

/// Does the actions, one after the other, and keeps what undo needs. It has no
/// thread and no signals.
class ActionRunner
{
public:
    /// `canceled` stops only what comes before the first change.
    explicit ActionRunner(std::shared_ptr<const std::atomic<bool>> canceled);

    /// Does an action, but no undo.
    [[nodiscard]] FileActionResult run(const ActionRequest& request);
    /// Takes the last step away. It is gone in each case, because one that failed
    /// would stop the steps below it.
    [[nodiscard]] std::optional<UndoStep> takeStep();
    /// Takes a step back. An empty one gives `NothingToUndo`. `Transfers` can be
    /// long, so `UndoTask` does them.
    [[nodiscard]] FileActionResult undo(const ActionRequest& request, const std::optional<UndoStep>& step);
    /// The action that the next undo takes back.
    [[nodiscard]] FileAction nextUndo() const;
    /// Adds an action that the next undo takes back.
    void remember(UndoStep step);

private:
    /// What an action did.
    struct Success
    {
        /// The name that the entry has after an action on one entry.
        QByteArray name;
        /// After an action on several entries.
        QByteArrayList names = {};
        QList<FileActionFailure> failures = {};
        /// Of a rename: the name before it, of `name` or of each of `names`.
        QByteArrayList oldNames = {};
        /// The id of each entry that got a name, also of only one.
        QStringList ids = {};
        /// Of the first of `failures`.
        FileNameError nameError = FileNameError::Empty;
    };
    using Outcome = std::expected<Success, ActionProblem>;

    [[nodiscard]] Outcome act(const ActionRequest& request);
    [[nodiscard]] Outcome make(const ActionRequest& request, const Descriptor& folder);
    [[nodiscard]] Outcome rename(const ActionRequest& request, const Descriptor& folder);
    [[nodiscard]] Outcome renameAll(const ActionRequest& request, const Descriptor& folder);
    [[nodiscard]] static Success successOf(RenamedEntries renamed);
    [[nodiscard]] Outcome moveToTrash(const ActionRequest& request, const Descriptor& folder);
    [[nodiscard]] static FileActionResult resultOf(FileActionResult result, Outcome outcome);
    [[nodiscard]] Outcome undoStep(const ActionRequest& request, const std::optional<UndoStep>& step);
    [[nodiscard]] Outcome undoTextFile(const ActionRequest& request, const Descriptor& folder, const MadeEntry& made);

    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    std::deque<UndoStep> m_steps;
};

} // namespace PhosphorServiceFiles
