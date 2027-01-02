// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"
#include "entrytransfer.h"
#include "knownids.h"
#include "mountwatch.h"
#include "transferstep.h"
#include "transfertask.h"
#include "trashfolder.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QString>

#include <expected>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// A folder icon of the folder of the `FileActions`.
struct FolderIcon
{
    QByteArray name;
    /// The one that the user saw. For a link, it is that of the link. Empty when nobody can read it.
    std::optional<NodeId> id;
};

/// One call that copies or moves entries, packs them into an archive, or makes a file from a template.
struct TransferRequest
{
    quint64 id = 0;
    /// `Copy`, `Duplicate`, `Move`, `Pack`, or `NewTextFile` for a template.
    FileAction action = FileAction::Copy;
    /// The folder of the `FileActions`.
    QString folder;
    QString home;
    TrashEnvironment trash;
    /// The path of the target. With no `target` and no `icon`, it is `folder`.
    std::optional<QByteArray> target;
    /// The target, when it is an entry of `folder`.
    std::optional<FolderIcon> icon = {};
    /// Names of entries in `folder`, or absolute paths when `arePaths` is true.
    QByteArrayList entries;
    bool arePaths = false;
    /// The files that the user saw. Nothing for a call that takes no ids.
    std::optional<KnownIds> ids = {};
    /// `prepare()` finds the ids, and the call acts only on these files. For a call that has only paths.
    bool findsIds = false;
    /// The name of the new archive. Only for `Pack`.
    QString name = {};
};

/// Does one call that copies or moves entries, and asks the user.
///
/// It does not block the thread at a question. `run()` returns to the event
/// loop then, and the answer goes on. So the destructor and the exit of the
/// program find it idle.
class TransferWorker : public TransferTask
{
    Q_OBJECT

public:
    TransferWorker(TransferRequest request, TransferStop stop);

    void prepare() override;
    void run() override;
    void answer(quint64 question, FileConflictAnswer answer, bool forAll) override;
    void wake() override;

private:
    /// A folder through one mount. Another mount of it can have other mounts in it.
    struct SeenFolder
    {
        NodeId id;
        quint64 mount = 0;

        bool operator==(const SeenFolder&) const = default;
    };
    struct Entry
    {
        /// What the call gave.
        QByteArray given;
        QByteArray folder;
        QByteArray name;
        Load load = {};
        /// The entry only gets a new name, as far as the count can tell.
        bool isRename = false;
        /// The folder in which a look found it with nothing mounted at it.
        std::optional<SeenFolder> plainIn = {};
        /// Why it cannot be copied. Nothing of it is tried then.
        std::optional<ActionProblem> problem = {};
    };
    /// The entries of the call that have the same folder, as numbers in `m_entries`.
    struct SourceFolder
    {
        QByteArray folder;
        std::vector<std::size_t> entries;
        /// The `plainIn` of its entries, when all have the same one.
        std::optional<SeenFolder> plainIn = {};
    };
    /// An entry with its open folder and what is there now.
    struct Found
    {
        const Descriptor& folder;
        Node holder;
        Node incoming;
        /// The entry that has the name.
        std::optional<Node> existing;
    };
    /// The two entries that a question showed.
    struct Asked
    {
        Node old;
        Node incoming;
    };
    /// What the user said about the entry at `m_next`.
    struct Decision
    {
        std::optional<FileConflictAnswer> answer;
        /// It is for all that follow too.
        bool isForAll = false;
        /// Empty when an answer for all came before.
        std::optional<Asked> seen;
    };
    enum class Outcome : quint8 {
        Done,
        Waits,
    };

    [[nodiscard]] bool isMove() const;
    [[nodiscard]] std::expected<void, ActionProblem> openFolders();
    [[nodiscard]] CopyTarget place() const;
    void addEntries();
    void findIds();
    void countAll();
    void countEntry(Entry& entry);
    [[nodiscard]] std::optional<ActionProblem> problemOf(const Entry& entry,
                                                         const std::optional<CopyFault>& fault) const;

    /// The problem when `now` is not the file that the user saw.
    [[nodiscard]] std::optional<ActionProblem> idProblem(const Entry& entry, const Node& now) const;

    void goOn();
    [[nodiscard]] Outcome next(Entry& entry);
    /// The fault that stops a move or a copy before each question.
    [[nodiscard]] std::optional<CopyFault> findFault(const Found& found) const;
    [[nodiscard]] Outcome replace(Entry& entry, const Found& found);
    /// The fault that stops a "Replace": the source, or a later entry of the call, is
    /// in the old entry, or is that entry. It opens each folder again for each "Replace", because
    /// another program can change it. It looks at an entry only when that can be the old one: in the
    /// target folder, or with something mounted at it.
    [[nodiscard]] std::optional<CopyFault> findNeed(const Entry& entry, const Found& found);
    [[nodiscard]] Outcome transfer(Entry& entry, const Found& found, int firstNumber, const OldEntry* old = nullptr);
    Outcome refuse(const Entry& entry, const CopyFault& fault);
    void keep(const Entry& entry, Transferred done, bool isReplacement);

    void ask(const Entry& entry, const Found& found);
    /// An entry is not what the user saw. So the first question comes again, also when an
    /// answer was for all.
    [[nodiscard]] Outcome askAgain(Entry& entry);
    /// The problem of each "Replace" in the target folder.
    [[nodiscard]] std::expected<void, ActionProblem> checkReplace(const Entry& entry) const;
    /// See `FileConflict::canReplace`.
    [[nodiscard]] bool canReplace(const Entry& entry);
    /// Hidden names that stay when the entry has no failure.
    void noteLeft(const QByteArrayList& names);
    [[nodiscard]] quint64 countTaken() const;

    /// The entry is not done.
    void fail(const Entry& entry, ActionProblem problem);
    /// The entry is done, or not.
    void tell(const Entry& entry, ActionProblem problem);
    void failOthers(const ActionProblem& problem);
    void end();

    const TransferRequest m_request;
    /// Those of the request, or what `findIds()` found. The key is what the call gave.
    std::optional<KnownIds> m_ids;
    bool m_isPrepared = false;

    QByteArray m_targetPath;
    Descriptor m_target;
    Node m_targetNode;
    std::vector<Entry> m_entries;
    std::vector<SourceFolder> m_sources;
    /// Only when the call has later entries.
    std::optional<MountWatch> m_mounts;
    std::size_t m_next = 0;
    /// A cancel ended the work on `m_next`.
    bool m_isStopped = false;

    /// The question that waits for its answer, or 0.
    quint64 m_question = 0;
    Asked m_asked;
    Decision m_decision;

    std::vector<TransferredEntry> m_done;
    /// What the result tells about entries that worked.
    QStringList m_notes;
    FileActionResult m_result;
};

} // namespace PhosphorServiceFiles
