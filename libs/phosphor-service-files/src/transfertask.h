// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionrunner.h"
#include "clockwait.h"
#include "copyfault.h"
#include "descriptor.h"
#include "entrycopy.h"
#include "entrymove.h"
#include "sourcewalk.h"

#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileTransfer.h>

#include <QElapsedTimer>
#include <QObject>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace PhosphorServiceFiles {

/// How a call is told to end.
struct TransferStop
{
    /// The program ends. There is no result.
    std::shared_ptr<const std::atomic<bool>> isEnding;
    /// The user stopped it. The result is `Canceled`.
    std::shared_ptr<const std::atomic<bool>> isCanceled;
};

/// The base of the calls that have a thread of their own, because they can be
/// long: a copy, a move, a new archive, a file from a template, and the undo of a copy, a move
/// and an archive. It has the progress and the stop.
class TransferTask : public QObject
{
    Q_OBJECT

public:
    TransferTask(quint64 id, TransferStop stop);

    /// The part of the work that does not wait for the earlier actions. `run()` comes after it.
    virtual void prepare();
    virtual void run() = 0;
    virtual void answer(quint64 question, FileConflictAnswer answer, bool forAll);
    /// Looks at the stop when the work waits for an answer.
    virtual void wake();

Q_SIGNALS:
    void conflict(const PhosphorServiceFiles::FileConflict& conflict);
    void progress(const PhosphorServiceFiles::FileTransferProgress& progress);
    /// The step has the action `NoAction` when nothing can be undone.
    void ended(const PhosphorServiceFiles::FileActionResult& result, const PhosphorServiceFiles::UndoStep& step);

protected:
    /// The work of one entry, as the progress shows it.
    struct Load
    {
        quint64 bytes = 0;
        quint64 entries = 0;
        /// False when it could not count each file.
        bool isKnown = true;
        /// Why the entry can never be copied.
        std::optional<CopyFault> fault = {};
    };

    [[nodiscard]] bool isEnding() const;
    [[nodiscard]] bool shouldStop() const;

    /// Begins the progress with its first signal.
    void beginProgress();
    void tellProgress(bool isLast = false);
    /// The fault of an entry that the work can never take, or nothing. `path` is as in `SourceWalk::pathOf()`.
    using Check = std::function<std::optional<CopyFault>(const SourceWalk::Item& item, const QByteArray& path)>;
    /// Goes through an entry before the work, and adds it to the total.
    /// `forbidden` is the target folder.
    [[nodiscard]] Load count(const Descriptor& folder, const QByteArray& name, const NodeId& forbidden,
                             const Check& check = {});
    /// The load of an entry that only gets a new name.
    [[nodiscard]] Load countRename();
    /// The load of an entry in place of an earlier one that does not count any more.
    [[nodiscard]] Load countAgain(const Load& before, const Descriptor& folder, const QByteArray& name,
                                  const NodeId& forbidden);
    [[nodiscard]] CopyProgress copyProgress();
    /// Sets what is done to the state before an entry, plus `load`. A file can
    /// have another size since the count, or the entry was skipped.
    void setDone(const FileTransferProgress& before, const Load& load);

    FileTransferProgress m_progress;
    StillClocks m_stillClocks;

private:
    const TransferStop m_stop;
    QElapsedTimer m_sinceSignal;
};

} // namespace PhosphorServiceFiles
