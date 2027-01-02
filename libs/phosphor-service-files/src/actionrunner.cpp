// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionrunner.h"

#include "actionfolder.h"
#include "appcatalog.h"
#include "filecontent.h"
#include "folderscan.h"
#include "mimeappsfile.h"
#include "nametext.h"
#include "removalend.h"
#include "transferundo.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QFile>

#include <cerrno>
#include <climits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Done = std::expected<void, ActionProblem>;

QByteArray readLink(const Descriptor& folder, const QByteArray& name)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    const ssize_t length = ::readlinkat(folder.get(), name.constData(), text.data(), size_t(text.size()));
    text.truncate(qMax(ssize_t(0), length));
    return text;
}

std::expected<Node, int> makeFolder(const Descriptor& folder, const QByteArray& name)
{
    if (::mkdirat(folder.get(), name.constData(), 0777) != 0) {
        return std::unexpected(errno);
    }
    // When another program took it away already, the undo finds no node.
    return nodeAt(folder.get(), name).value_or(Node{});
}

std::expected<Node, int> makeTextFile(const Descriptor& folder, const QByteArray& name)
{
    const Descriptor file(
        ::openat(folder.get(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666));
    if (!file.isValid()) {
        return std::unexpected(errno);
    }
    return nodeOf(file.get()).value_or(Node{});
}

std::expected<Node, int> makeLink(const Descriptor& folder, const QByteArray& name, const QByteArray& target)
{
    if (::symlinkat(target.constData(), folder.get(), name.constData()) != 0) {
        // EPERM: the disk has no links. No right to write is EACCES.
        return std::unexpected(errno == EPERM ? EOPNOTSUPP : errno);
    }
    return nodeAt(folder.get(), name).value_or(Node{});
}

struct LinkSource
{
    QByteArray target;
    bool isFolder = false;
};

std::expected<LinkSource, ActionProblem> linkSource(const ActionRequest& request, const Descriptor& folder)
{
    const QByteArray& entryName = request.entries.constFirst();
    const QString what = QLatin1String("Cannot make a link to ") + quotedName(entryName);
    const auto entry = nodeAt(folder.get(), entryName);
    if (!entry) {
        return std::unexpected(systemProblem(folder, entry.error(), what));
    }
    const auto target = nodeAt(folder.get(), entryName, Links::Follow);
    if (!target) {
        const int error = target.error();
        if (error == ENOENT || error == ENOTDIR || error == ELOOP) {
            return std::unexpected(ActionProblem{.error = FileActionError::DanglingTarget,
                                                 .reason = what + QLatin1String(": it is a link with no target")});
        }
        return std::unexpected(systemProblem(folder, error, what));
    }
    QByteArray path = QFile::encodeName(request.folder);
    if (!path.endsWith('/')) {
        path += '/';
    }
    path += entryName;
    if (path.size() >= PATH_MAX) {
        return std::unexpected(ActionProblem{.error = FileActionError::NotSupported,
                                             .reason = what + QLatin1String(": its path is too long")});
    }
    return LinkSource{path, S_ISDIR(target->mode)};
}

/// True while the entry is what the action made. A folder must be empty, and a
/// file must have no write since then.
bool isAsMade(const Descriptor& folder, const QByteArray& name, const Node& now, const MadeEntry& made)
{
    if (now.id != made.node.id || (now.mode & S_IFMT) != (made.node.mode & S_IFMT)) {
        return false;
    }
    if (S_ISDIR(now.mode)) {
        const Listing listing = openListing(folder.get(), name.constData());
        return !listing || !nextName(listing); // the rmdir decides
    }
    if (S_ISLNK(now.mode)) {
        return readLink(folder, name) == made.linkTarget;
    }
    return now.size == made.node.size && now.modified == made.node.modified;
}

ActionProblem moveProblem(const Descriptor& folder, const MoveProblem& move, const QByteArray& name,
                          const QString& what)
{
    ActionProblem problem = renameProblem(folder, move.error, what);
    tellNewName(problem, folder, move.leftAt, name);
    return problem;
}

/// Removes a folder or a link that has a private name, when it is still as the
/// action made it. No call here can remove a file with content.
Done removeAside(const Descriptor& folder, const QByteArray& aside, const MadeEntry& made, const QString& what)
{
    const Held held = holdEntry(folder, aside);
    const auto now = freshNodeAt(folder.get(), aside);
    if (!now || !isAsMade(folder, aside, *now, made)) {
        return std::unexpected(changedProblem(what));
    }
    if (::unlinkat(folder.get(), aside.constData(), S_ISDIR(now->mode) ? AT_REMOVEDIR : 0) != 0) {
        const int error = errno;
        if (error == ENOTEMPTY || error == EEXIST) {
            return std::unexpected(changedProblem(what)); // another program put something in it
        }
        const auto end = endOf(folder, aside, held, now->id, {error});
        const bool isUnknown = !end && end.error().isUnknown;
        const auto left = freshNodeAt(folder.get(), aside);
        // Nobody else knows the hidden name, so a free one is enough for an entry with no content.
        if (end || (isUnknown && !left && left.error() == ENOENT)) {
            return {};
        }
        if (isUnknown && (!left || left->id != now->id)) {
            return std::unexpected(unknownEnd(error, what));
        }
        if (left ? left->id != now->id : left.error() == ENOENT) {
            return std::unexpected(changedProblem(what)); // another program moved it away
        }
        // The entry is there, so an error such as "missing" is not true.
        ActionProblem problem = systemProblem(folder, error, what);
        if (problem.error == FileActionError::SourceMissing || problem.error == FileActionError::FolderUnusable) {
            problem = {.error = FileActionError::OtherError,
                       .reason = what + QLatin1String(": the disk did not remove it")};
        }
        return std::unexpected(std::move(problem));
    }
    return {};
}

QString removalText(const MadeEntry& made)
{
    return QLatin1String("Cannot remove ") + quotedName(made.name) + QLatin1String(" again");
}

/// The entry while it is still as the action made it.
std::expected<Node, ActionProblem> findMade(const Descriptor& folder, const MadeEntry& made)
{
    const auto node = nodeAt(folder.get(), made.name);
    if (!node) {
        return std::unexpected(systemProblem(folder, node.error(), removalText(made)));
    }
    if (!isAsMade(folder, made.name, *node, made)) {
        return std::unexpected(changedProblem(removalText(made)));
    }
    return *node;
}

/// Undoes a new folder or a new link. The entry leaves its name first. Then no
/// other program can put a file between the second check and the removal.
std::expected<QByteArray, ActionProblem> undoChange(const Descriptor& folder, const MadeEntry& made)
{
    const QString what = removalText(made);
    if (const auto before = findMade(folder, made); !before) {
        return std::unexpected(before.error());
    }
    const QByteArray aside = privateName();
    if (const auto moved = moveKnown(folder.get(), made.name, folder.get(), aside, made.node.id); !moved) {
        ActionProblem problem = renameProblem(folder, moved.error(), what);
        if (const QByteArray left = takeBack(folder.get(), aside, made.name); !left.isEmpty()) {
            tellNewName(problem, folder, left, made.name);
        }
        return std::unexpected(std::move(problem));
    }
    Done removed = removeAside(folder, aside, made, what);
    if (removed) {
        return made.name;
    }
    if (const QByteArray left = putBack(folder.get(), aside, made.name); canBeThere(folder.get(), left)) {
        tellNewName(removed.error(), folder, left, made.name);
    }
    return std::unexpected(std::move(removed.error()));
}

/// Renames the entry only while it is the one with this id. When another program
/// replaces it at that moment, its entry goes back. Gives the id at the new name. It is
/// another one on a disk that gives each name its own number.
std::expected<NodeId, ActionProblem> renameEntry(const Descriptor& folder, const RenamedEntry& entry,
                                                 const QString& what)
{
    const HeldEntry held(folder.get(), entry.from);
    const auto& before = held.node();
    if (!before) {
        return std::unexpected(systemProblem(folder, before.error(), what));
    }
    if (before->id != entry.id) {
        return std::unexpected(changedProblem(what));
    }
    if (const auto moved = moveEntry(folder.get(), entry.from, entry.to, entry.id); !moved) {
        const auto [error, leftAt] = moved.error();
        ActionProblem problem = moveProblem(folder, moved.error(), entry.from, what);
        const auto there = freshNodeAt(folder.get(), entry.to);
        const auto old = freshNodeAt(folder.get(), entry.from);
        if (leftAt != entry.from || old || (!there && there.error() == ENOENT)) {
            return std::unexpected(std::move(problem));
        }
        const bool isOldGone = old.error() == ENOENT;
        const bool isOwn = there && held.is(*there);
        const QString canHave = QLatin1String(". It can have the name ") + quotedName(entry.to) + QLatin1String(" now");
        // The disk did it, with this entry or with one that another program saved just before.
        if (isOwn && isOldGone) {
            return there->id;
        }
        // The entry there can be older than the rename.
        if (there && !isOwn && (!isOldGone || error == ENOENT || error == EEXIST)) {
            if (isOldGone) {
                problem.reason += canHave;
            }
            return std::unexpected(std::move(problem));
        }
        if (there) {
            tellNewName(problem, folder, entry.to, entry.from);
        } else {
            // A later look can find an older file there.
            problem.leftAt = entry.to;
            problem.reason += canHave;
        }
        return std::unexpected(std::move(problem));
    }
    // Another program can replace the entry between the check and the rename.
    // Its file goes back.
    const auto after = freshNodeAt(folder.get(), entry.to);
    if (after && !held.is(*after)) {
        ActionProblem problem = changedProblem(what);
        const auto back = moveEntry(folder.get(), entry.to, entry.from, after->id);
        // Another program can have taken it away.
        if (!back && canBeThere(folder.get(), back.error().leftAt)) {
            tellNewName(problem, folder, back.error().leftAt, entry.from);
        }
        return std::unexpected(std::move(problem));
    }
    return after ? after->id : entry.id;
}

/// Gives the id at the old name.
std::expected<NodeId, ActionProblem> undoRename(const Descriptor& folder, const RenamedEntry& renamed)
{
    const QString what =
        QStringLiteral("Cannot rename %1 to %2 again").arg(quotedName(renamed.to), quotedName(renamed.from));
    return renameEntry(folder, {renamed.to, renamed.from, renamed.id}, what);
}

/// What a link to the app has. Nothing when the app is not installed.
std::optional<AppKey> keyOfApp(const AppFilter& filter, const std::atomic<bool>& canceled)
{
    AppCatalog catalog;
    catalog.refresh(appFolderList(filter.folders), filter.languages, canceled);
    const InstalledApp* const app = catalog.find(filter.appId);
    return app && app->file && !app->file->isHidden ? std::optional(keyOf(*app->file)) : std::nullopt;
}

/// `node` is the entry that goes to the trash after this.
Done checkAppLink(const Descriptor& folder, const QByteArray& name, const Node& node, const AppFilter& filter,
                  const std::optional<AppKey>& wanted, const QString& what)
{
    const auto stays = [&what](const QString& why) {
        return std::unexpected(
            ActionProblem{.error = FileActionError::ChangedSince, .reason = what + QLatin1String(": ") + why});
    };
    if (!wanted) {
        return stays(QStringLiteral("the app %1 is not installed").arg(quotedName(filter.appId)));
    }
    const auto isLink = [&] {
        const auto file = name.endsWith(".desktop") ? openToRead(folder.get(), name) : std::unexpected(EINVAL);
        // The file of a symbolic link is its target.
        if (!file || (!S_ISLNK(node.mode) && nodeOf(file->get()).value_or(Node{}).id != node.id)) {
            return false;
        }
        const auto content = readContent(*file, kMaxDesktopFileBytes, Limit::Refuse);
        const auto app =
            content ? parseAppFile(*content, filter.languages) : std::unexpected(DesktopFileError::NoEntryGroup);
        return app && keyOf(*app) == *wanted;
    };
    if (!isLink()) {
        return stays(QStringLiteral("it is no link to the app %1 now").arg(quotedName(filter.appId)));
    }
    return {};
}

} // namespace

ActionRunner::ActionRunner(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

FileAction ActionRunner::nextUndo() const
{
    return m_steps.empty() ? FileAction::NoAction : m_steps.back().action;
}

void ActionRunner::remember(UndoStep step)
{
    m_steps.push_back(std::move(step));
    if (m_steps.size() > kMaxUndoSteps) {
        m_steps.pop_front();
    }
}

FileActionResult ActionRunner::run(const ActionRequest& request)
{
    FileActionResult result;
    result.id = request.id;
    result.action = request.action;
    return resultOf(std::move(result), act(request));
}

std::optional<UndoStep> ActionRunner::takeStep()
{
    if (m_steps.empty()) {
        return std::nullopt;
    }
    UndoStep step = std::move(m_steps.back());
    m_steps.pop_back();
    return step;
}

namespace {

/// The names for `FileActionResult::undoNames`. `UndoTask` has those of a copy and a move.
QByteArrayList namesOf(const UndoStep& step)
{
    QByteArrayList names;
    if (const auto* const made = std::get_if<MadeEntry>(&step.change)) {
        names.append(made->name);
    } else if (const auto* const renamed = std::get_if<RenamedEntry>(&step.change)) {
        names.append(renamed->to);
    } else if (const auto* const several = std::get_if<RenameUndo>(&step.change)) {
        for (const RenamedEntry& entry : several->entries) {
            names.append(entry.to);
        }
    } else if (const auto* const trashed = std::get_if<std::vector<TrashedEntry>>(&step.change)) {
        for (const TrashedEntry& entry : *trashed) {
            names.append(entry.name);
        }
    }
    return names;
}

} // namespace

FileActionResult ActionRunner::undo(const ActionRequest& request, const std::optional<UndoStep>& step)
{
    FileActionResult result;
    result.id = request.id;
    result.isUndo = true;
    result.action = step ? step->action : FileAction::NoAction;
    if (step) {
        result.undoNames = namesOf(*step);
    }
    return resultOf(std::move(result), undoStep(request, step));
}

FileActionResult ActionRunner::resultOf(FileActionResult result, Outcome outcome)
{
    if (outcome) {
        result.fileName = std::move(outcome->name);
        result.fileNames = std::move(outcome->names);
        result.oldNames = std::move(outcome->oldNames);
        result.fileIds = std::move(outcome->ids);
        result.failures = std::move(outcome->failures);
        if (!result.failures.isEmpty()) {
            result.error = result.failures.constFirst().error;
            result.reason = result.failures.constFirst().reason;
            result.nameError = outcome->nameError;
            if (result.error == FileActionError::FolderUnusable) {
                result.folderState = FolderState::Missing; // it went away during the action
            }
        }
        return result;
    }
    ActionProblem& problem = outcome.error();
    result.error = problem.error;
    result.nameError = problem.nameError;
    result.folderState = problem.folderState;
    result.reason = std::move(problem.reason);
    result.fileName = std::move(problem.leftAt);
    result.canBeInTrash = problem.canBeInTrash;
    return result;
}

ActionRunner::Outcome ActionRunner::act(const ActionRequest& request)
{
    const auto folder = openActionFolder(request.folder, request.home);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    switch (request.action) {
    case FileAction::Rename:
        return request.isNumbered ? renameAll(request, *folder) : rename(request, *folder);
    case FileAction::MoveToTrash:
        return moveToTrash(request, *folder);
    default:
        return make(request, *folder);
    }
}

ActionRunner::Outcome ActionRunner::undoStep(const ActionRequest& request, const std::optional<UndoStep>& taken)
{
    if (!taken) {
        return std::unexpected(ActionProblem{.error = FileActionError::NothingToUndo,
                                             .reason = QStringLiteral("There is no action to undo")});
    }
    const UndoStep& step = *taken;
    const auto folder = openActionFolder(step.folder, request.home);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    if (const auto* const entries = std::get_if<std::vector<TrashedEntry>>(&step.change)) {
        Success success;
        for (const TrashedEntry& entry : *entries) {
            BroughtBack back = bringBack(*folder, entry);
            if (back.isBack) {
                success.names.append(entry.name);
            }
            if (back.failure) {
                success.failures.append(std::move(*back.failure));
            }
        }
        return success;
    }
    if (const auto* const entries = std::get_if<RenameUndo>(&step.change)) {
        return successOf(renameBack(*folder, *entries));
    }
    if (const auto* const renamed = std::get_if<RenamedEntry>(&step.change)) {
        auto id = undoRename(*folder, *renamed);
        if (!id) {
            return std::unexpected(std::move(id.error()));
        }
        return Success{.name = renamed->from, .oldNames = {renamed->to}, .ids = {toText(*id)}};
    }
    const auto& made = std::get<MadeEntry>(step.change);
    if (S_ISREG(made.node.mode)) {
        return undoTextFile(request, *folder, made);
    }
    auto name = undoChange(*folder, made);
    if (!name) {
        return std::unexpected(std::move(name.error()));
    }
    return Success{std::move(*name)};
}

/// The file goes to the trash and is not deleted. A program can have begun to
/// open it, and no check can see that. Its text is then in the trash.
ActionRunner::Outcome ActionRunner::undoTextFile(const ActionRequest& request, const Descriptor& folder,
                                                 const MadeEntry& made)
{
    const auto node = findMade(folder, made);
    if (!node) {
        return std::unexpected(node.error());
    }
    TrashMove trash(folder, request.trash);
    if (auto moved = undoToTrash(trash, folder, made.name, *node, Compare::Content); !moved) {
        return std::unexpected(std::move(moved.error()));
    }
    return Success{made.name};
}

ActionRunner::Outcome ActionRunner::moveToTrash(const ActionRequest& request, const Descriptor& folder)
{
    TrashMove trash(folder, request.trash);
    std::vector<TrashedEntry> entries;
    Success success;
    const std::optional<AppKey> wanted =
        request.onlyLinksTo ? keyOfApp(*request.onlyLinksTo, *m_canceled) : std::nullopt;
    if (request.onlyLinksTo && *m_canceled) {
        return success; // nobody waits for the result
    }
    for (const QByteArray& name : request.entries) {
        const auto fail = [&](ActionProblem problem) {
            if (success.failures.isEmpty()) {
                success.nameError = problem.nameError;
            }
            success.failures.append(failureOf(name, std::move(problem)));
        };
        if (auto valid = checkEntryName(name); !valid) {
            fail(std::move(valid.error()));
            continue;
        }
        const QString what = QLatin1String("Cannot move ") + quotedName(name) + QLatin1String(" to the trash");
        const auto node = nodeAt(folder.get(), name);
        if (!node) {
            fail(systemProblem(folder, node.error(), what));
            continue;
        }
        if (auto other = checkId(request.ids, name, *node, what)) {
            fail(std::move(*other));
            continue;
        }
        if (request.onlyLinksTo) {
            if (auto isLink = checkAppLink(folder, name, *node, *request.onlyLinksTo, wanted, what); !isLink) {
                fail(std::move(isLink.error()));
                continue;
            }
        }
        // A write after the check of an app link makes it another file.
        auto moved = trash.move(name, *node, request.onlyLinksTo ? Compare::Content : Compare::Identity);
        if (!moved) {
            forgetReplaced(moved.error());
            fail(std::move(moved.error()));
            continue;
        }
        entries.push_back(std::move(*moved));
        success.names.append(name);
    }
    if (!entries.empty()) {
        remember({FileAction::MoveToTrash, request.folder, std::move(entries)});
    }
    return success;
}

ActionRunner::Outcome ActionRunner::make(const ActionRequest& request, const Descriptor& folder)
{
    const QByteArray base = request.name.toUtf8();
    // A name that is too long gets shorter.
    if (const auto valid = checkFileName(request.name); !valid && valid.error() != FileNameError::TooLong) {
        return std::unexpected(nameProblem(valid.error(), base));
    }
    MadeEntry made;
    bool isFolder = request.action == FileAction::NewFolder;
    if (request.action == FileAction::MakeLink) {
        if (const auto valid = checkEntryName(request.entries.constFirst()); !valid) {
            return std::unexpected(valid.error());
        }
        auto source = linkSource(request, folder);
        if (!source) {
            return std::unexpected(std::move(source.error()));
        }
        made.linkTarget = std::move(source->target);
        isFolder = source->isFolder;
    }

    // The call that makes the entry also tells that the name is taken. So no
    // other program can take it between two calls.
    const NumberedName numbered = numberedName(base, isFolder);
    std::expected<Node, int> node = std::unexpected(EEXIST);
    for (int number = 1; number <= kMaxNumber && !node && node.error() == EEXIST; ++number) {
        made.name = numbered.withNumber(number);
        switch (request.action) {
        case FileAction::NewFolder:
            node = makeFolder(folder, made.name);
            break;
        case FileAction::NewTextFile:
            node = makeTextFile(folder, made.name);
            break;
        case FileAction::MakeLink:
            node = makeLink(folder, made.name, made.linkTarget);
            break;
        default:
            Q_UNREACHABLE();
        }
    }
    if (!node) {
        const QString what = QLatin1String("Cannot make ") + quotedName(made.name);
        ActionProblem problem = systemProblem(folder, node.error(), what);
        if (node.error() == EINVAL && request.action != FileAction::MakeLink) {
            problem.error = FileActionError::InvalidName;
            problem.nameError = FileNameError::RefusedByDisk;
        }
        return std::unexpected(std::move(problem));
    }
    made.node = *node;
    Success success{.name = made.name, .ids = {toText(node->id)}};
    remember({request.action, request.folder, std::move(made)});
    return success;
}

ActionRunner::Outcome ActionRunner::rename(const ActionRequest& request, const Descriptor& folder)
{
    const QByteArray& from = request.entries.constFirst();
    if (const auto valid = checkEntryName(from); !valid) {
        return std::unexpected(valid.error());
    }
    const QByteArray to = request.name.toUtf8();
    if (const auto valid = checkFileName(request.name); !valid) {
        return std::unexpected(nameProblem(valid.error(), to));
    }
    const QString what = QStringLiteral("Cannot rename %1 to %2").arg(quotedName(from), quotedName(to));
    const auto node = nodeAt(folder.get(), from);
    if (!node) {
        return std::unexpected(systemProblem(folder, node.error(), what));
    }
    // A name that is not UTF-8 comes back from the user as the text that the
    // view showed. When the user did not change it, the bytes must stay.
    if (to == from || request.name == decodeUtf8(from)) {
        return Success{.name = from, .oldNames = {from}, .ids = {toText(node->id)}};
    }
    if (auto other = checkId(request.ids, from, *node, what)) {
        return std::unexpected(std::move(*other));
    }
    RenamedEntry entry{from, to, node->id};
    auto renamed = renameEntry(folder, entry, what);
    if (!renamed) {
        return std::unexpected(std::move(renamed.error()));
    }
    entry.id = *renamed;
    remember({FileAction::Rename, request.folder, std::move(entry)});
    return Success{.name = to, .oldNames = {from}, .ids = {toText(*renamed)}};
}

ActionRunner::Success ActionRunner::successOf(RenamedEntries renamed)
{
    Success success{.name = {}, .failures = std::move(renamed.failures), .nameError = renamed.nameError};
    for (const RenamedEntry& entry : renamed.entries) {
        success.oldNames.append(entry.from);
        success.names.append(entry.to);
        success.ids.append(toText(entry.id));
    }
    return success;
}

ActionRunner::Outcome ActionRunner::renameAll(const ActionRequest& request, const Descriptor& folder)
{
    auto renamed = renameNumbered(folder, request.entries, request.ids, request.name);
    if (!renamed) {
        return std::unexpected(std::move(renamed.error()));
    }
    // When no name changed, the step before stays the next one to undo.
    if (!renamed->undo.entries.empty()) {
        remember({FileAction::Rename, request.folder, std::move(renamed->undo)});
    }
    return successOf(std::move(*renamed));
}

} // namespace PhosphorServiceFiles
