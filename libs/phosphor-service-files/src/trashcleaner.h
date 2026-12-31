// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "trashfolder.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QObject>

#include <atomic>
#include <expected>
#include <memory>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// One call that lists or empties the trash.
struct CleanRequest
{
    quint64 id = 0;
    /// `ListTrash` or `EmptyTrash`.
    FileAction action = FileAction::ListTrash;
    TrashEnvironment environment;
    /// The call that made the list, for `EmptyTrash`.
    quint64 list = 0;
    /// `FileActions::cancel()` sets it.
    std::shared_ptr<const std::atomic<bool>> stop;
};

/// What the user saw in the trash. It keeps no folder open, so that the disk can
/// be unmounted.
struct TrashList
{
    struct Entry
    {
        QByteArray name;
        NodeId id;
        /// The info file. An entry that comes to the trash again has a new one.
        std::optional<NodeId> info;
        bool isFolder = false;
    };
    struct Trash
    {
        TrashPlace place;
        /// The folder with the entries.
        NodeId files;
        std::vector<Entry> entries;
    };

    /// The id of the call.
    quint64 id = 0;
    std::vector<Trash> trashes;
};

/// Lists the trash and empties it, in a thread of its own. A large trash takes
/// long, and the other actions go on.
///
/// Each entry gets a private name before its removal. Then no other program
/// and no undo finds it at its name while a part of it is gone already, and an
/// entry that takes the name after that stays. Its info file goes last, so
/// an end of the process leaves no entry without its origin.
///
/// A name takes space on some disks. When the disk is full, an entry goes
/// without a private name, and `Removals` stops an undo of it.
///
/// An entry that an undo of a "Replace" works on has its turn at the end. It is
/// never deleted: the undo brings it back, or it stays in the trash.
class TrashCleaner : public QObject
{
    Q_OBJECT

public:
    explicit TrashCleaner(std::shared_ptr<const std::atomic<bool>> canceled);

    void run(const CleanRequest& request);

Q_SIGNALS:
    void progress(quint64 id, quint64 done, quint64 total);
    void finished(const PhosphorServiceFiles::FileActionResult& result);

private:
    enum class Later : quint8 {
        No,
        /// The private name found no space. Nothing has changed.
        NeedsSpace,
        /// An undo has the entry. Nothing has changed.
        HasUndo,
    };
    /// Why an entry is still there.
    struct Refusal
    {
        ActionProblem problem;
        Later later = Later::No;
    };
    using Removed = std::expected<void, Refusal>;

    [[nodiscard]] FileActionResult list(const CleanRequest& request);
    [[nodiscard]] FileActionResult empty(const CleanRequest& request);
    [[nodiscard]] Removed removeAside(const TrashFolder& trash, const TrashList::Entry& entry,
                                      const CleanRequest& request) const;
    [[nodiscard]] Removed removeDirectly(const TrashFolder& trash, const TrashList::Entry& entry,
                                         const CleanRequest& request) const;
    /// For an entry that an undo had. It never deletes anything.
    [[nodiscard]] Removed lookAfterUndo(const TrashFolder& trash, const TrashList::Entry& entry,
                                        const CleanRequest& request) const;
    [[nodiscard]] bool shouldStop(const CleanRequest& request) const;

    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    /// The newest list. A call that empties the trash uses it up.
    std::optional<TrashList> m_list;
};

} // namespace PhosphorServiceFiles
