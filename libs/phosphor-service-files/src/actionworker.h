// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionrunner.h"
#include "trashcleaner.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QObject>

#include <atomic>
#include <deque>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

/// Runs the actions in a thread of its own, in the order of the calls.
class ActionWorker : public QObject
{
    Q_OBJECT

public:
    explicit ActionWorker(std::shared_ptr<const std::atomic<bool>> canceled);

    /// Does nothing when the worker is canceled. An action that runs
    /// looks at the flag only before its first change, so nothing cuts it in
    /// half.
    ///
    /// An undo takes its step at once. The undo of a copy or a move has a thread
    /// of its own (`undoReady()`). The next undo waits for its end, because it
    /// can need what that one brings back. The other actions do not wait.
    void run(const ActionRequest& request);
    /// Passes the call on to the cleaner, when each earlier action has ended.
    void passOn(const CleanRequest& request);
    /// The same for a copy.
    void passTransfer(quint64 id);
    /// Adds what a copy did to the actions that can be undone, and passes its
    /// result on.
    void endTransfer(const PhosphorServiceFiles::FileActionResult& result, const PhosphorServiceFiles::UndoStep& step);

Q_SIGNALS:
    /// `nextUndo` is the state after this action.
    void finished(const PhosphorServiceFiles::FileActionResult& result, PhosphorServiceFiles::FileAction nextUndo);
    void cleanReady(const PhosphorServiceFiles::CleanRequest& request);
    void transferReady(quint64 id);
    void undoReady(quint64 id, PhosphorServiceFiles::FileAction action,
                   const PhosphorServiceFiles::Transfers& transfers,
                   const PhosphorServiceFiles::TrashEnvironment& trash);

private:
    struct Undo
    {
        ActionRequest request;
        std::optional<UndoStep> step;
    };
    void runUndos();

    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    ActionRunner m_runner;
    /// In the order of the calls.
    std::deque<Undo> m_undos;
    /// The undo of a copy or a move has not ended.
    bool m_isUndoing = false;
};

} // namespace PhosphorServiceFiles
