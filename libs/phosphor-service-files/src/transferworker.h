// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "actionrunner.h"
#include "entrycopy.h"

#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileTransfer.h>

#include <QElapsedTimer>
#include <QObject>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// One call that copies entries.
struct TransferRequest
{
    quint64 id = 0;
    /// `Copy` or `Duplicate`.
    FileAction action = FileAction::Copy;
    /// The folder of the `FileActions`.
    QString folder;
    QString home;
    /// The path of the target, or nothing when it is `folder`.
    std::optional<QByteArray> target;
    /// Names of entries in `folder`, or absolute paths when `arePaths` is true.
    QByteArrayList entries;
    bool arePaths = false;
};

/// Does one call that copies entries, in a thread of its own.
///
/// It does not block the thread at a question. `run()` returns to the event loop
/// then, and `answer()` goes on. So the destructor and the exit of the program
/// find it idle.
class TransferWorker : public QObject
{
    Q_OBJECT

public:
    /// `canceled` ends the work with no result. `stop` ends it with `Canceled`.
    TransferWorker(TransferRequest request, std::shared_ptr<const std::atomic<bool>> canceled,
                   std::shared_ptr<const std::atomic<bool>> stop);

    void run();
    void answer(quint64 question, FileConflictAnswer answer, bool forAll);
    /// Looks at `stop` when the work waits for an answer.
    void wake();

Q_SIGNALS:
    void conflict(const PhosphorServiceFiles::FileConflict& conflict);
    void progress(const PhosphorServiceFiles::FileTransferProgress& progress);
    /// The step has the action `NoAction` when nothing was copied.
    void ended(const PhosphorServiceFiles::FileActionResult& result, const PhosphorServiceFiles::UndoStep& step);

private:
    struct Entry
    {
        /// What the call gave.
        QByteArray given;
        QByteArray folder;
        QByteArray name;
        /// What the count found.
        quint64 bytes = 0;
        quint64 files = 0;
        /// Why it cannot be copied. Nothing of it is tried then.
        std::optional<ActionProblem> problem = {};
    };
    enum class Outcome : quint8 {
        Done,
        Waits,
    };

    [[nodiscard]] bool shouldStop() const;
    [[nodiscard]] std::expected<void, ActionProblem> openFolders();
    void addEntries();
    void countAll();
    /// False when it could not count each file.
    [[nodiscard]] bool count(Entry& entry);
    void goOn();
    [[nodiscard]] Outcome copyNext(const Entry& entry);
    void copy(const Entry& entry, const Descriptor& folder, int first);
    void failCopy(const Entry& entry, const CopyFailure& failure);
    void ask(const Entry& entry, const Node& existing, const Node& incoming);
    [[nodiscard]] quint64 countTaken() const;
    void fail(const Entry& entry, ActionProblem problem);
    void failOthers(const ActionProblem& problem);
    void end();
    void tellProgress(bool isLast = false);

    const TransferRequest m_request;
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    const std::shared_ptr<const std::atomic<bool>> m_stop;

    QByteArray m_targetPath;
    Descriptor m_target;
    Node m_targetNode;
    std::vector<Entry> m_entries;
    std::size_t m_next = 0;

    /// The question that waits for its answer, or 0.
    quint64 m_question = 0;
    /// The answer for the entry at `m_next`, or for all that follow.
    std::optional<FileConflictAnswer> m_answer;
    bool m_isForAll = false;

    std::vector<CopiedEntry> m_copied;
    /// What the result tells about copies that worked.
    QStringList m_notes;
    FileActionResult m_result;
    FileTransferProgress m_progress;
    QElapsedTimer m_sinceSignal;
};

} // namespace PhosphorServiceFiles
