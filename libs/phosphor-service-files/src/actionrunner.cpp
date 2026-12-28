// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "actionrunner.h"

#include "folderscan.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QFile>

#include <cerrno>
#include <climits>
#include <csignal>
#include <type_traits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// How many numbers a new name tries.
constexpr int kMaxNumber = 10000;

using Done = std::expected<void, ActionProblem>;

FileActionError errorOf(int error)
{
    switch (error) {
    case EEXIST:
        return FileActionError::Exists;
    case ENOENT:
        return FileActionError::SourceMissing;
    case EACCES:
    case EPERM:
        return FileActionError::NoPermission;
    case EROFS:
        return FileActionError::ReadOnlyDisk;
    case ENOSPC:
    case EDQUOT:
        return FileActionError::DiskFull;
    case ENAMETOOLONG:
        return FileActionError::InvalidName;
    case ESTALE:
        return FileActionError::FolderUnusable;
    case EINVAL:
    case ENOSYS:
    case EOPNOTSUPP:
        return FileActionError::NotSupported;
    default:
        return FileActionError::OtherError;
    }
}

/// `what` is a sentence with no end, such as `Cannot rename "a" to "b"`.
ActionProblem systemProblem(const Descriptor& folder, int error, const QString& what)
{
    ActionProblem problem{.error = errorOf(error), .reason = what + QLatin1String(": ") + errorText(error)};
    if (problem.error == FileActionError::InvalidName) {
        // The limit of this disk is less than 255 bytes.
        problem.nameError = FileNameError::TooLong;
    }
    struct stat info{};
    if (error == ENOENT && ::fstat(folder.get(), &info) == 0 && info.st_nlink == 0) {
        problem.error = FileActionError::FolderUnusable;
        problem.folderState = FolderState::Missing;
        problem.reason = what + QLatin1String(": the folder is gone");
    }
    return problem;
}

ActionProblem nameProblem(FileNameError error, const QByteArray& name)
{
    return {.error = FileActionError::InvalidName,
            .reason = quotedName(name) + QLatin1String(" cannot be the name of a file"),
            .nameError = error};
}

/// The name of an entry can have bytes that are not UTF-8, but a path would
/// lead out of the folder.
Done checkEntryName(const QByteArray& name)
{
    const auto problem = [&name](FileNameError error) {
        return std::unexpected(nameProblem(error, name));
    };
    if (name.isEmpty()) {
        return problem(FileNameError::Empty);
    }
    if (name.contains('/')) {
        return problem(FileNameError::HasSlash);
    }
    if (name.contains('\0')) {
        return problem(FileNameError::HasNul);
    }
    if (name == "." || name == "..") {
        return problem(FileNameError::IsDotOrDotDot);
    }
    if (name.size() > kMaxFileNameBytes) {
        return problem(FileNameError::TooLong);
    }
    return {};
}

std::expected<Descriptor, ActionProblem> openActionFolder(const QString& path, const QString& home)
{
    auto folder = openFolder(path, home);
    if (!folder) {
        return std::unexpected(ActionProblem{.error = FileActionError::FolderUnusable,
                                             .reason = displayText(folder.error().reason),
                                             .folderState = folder.error().state});
    }
    return std::move(*folder);
}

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
    const QString what = QLatin1String("Cannot make a link to ") + quotedName(request.entry);
    const auto entry = nodeAt(folder.get(), request.entry);
    if (!entry) {
        return std::unexpected(systemProblem(folder, entry.error(), what));
    }
    const auto target = nodeAt(folder.get(), request.entry, Links::Follow);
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
    path += request.entry;
    if (path.size() >= PATH_MAX) {
        return std::unexpected(ActionProblem{.error = FileActionError::NotSupported,
                                             .reason = what + QLatin1String(": its path is too long")});
    }
    return LinkSource{path, S_ISDIR(target->mode)};
}

/// True while the entry is what the action made. A folder must be empty, and a
/// text file must be empty with no write since then.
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
    return now.size == 0 && now.modified == made.node.modified;
}

ActionProblem changedProblem(const QString& what)
{
    return {.error = FileActionError::ChangedSince,
            .reason = what + QLatin1String(": another program changed or replaced it")};
}

/// The entry did not get back to the name `expected`.
void tellNewName(ActionProblem& problem, const QByteArray& now, const QByteArray& expected)
{
    if (now != expected) {
        problem.leftAt = now;
        problem.reason += QLatin1String(". It has the name ") + quotedName(now) + QLatin1String(" now");
    }
}

/// The problem of a rename that failed.
ActionProblem moveProblem(const Descriptor& folder, int error, const QString& what)
{
    ActionProblem problem = systemProblem(folder, error, what);
    if (problem.error == FileActionError::NotSupported) {
        problem.reason += QLatin1String(". The disk cannot promise to replace no file");
        if (error == EINVAL) {
            problem.reason += QLatin1String(", or it refuses a character of the name");
        }
    }
    return problem;
}

ActionProblem moveProblem(const Descriptor& folder, const MoveProblem& move, const QByteArray& name,
                          const QString& what)
{
    ActionProblem problem = moveProblem(folder, move.error, what);
    tellNewName(problem, move.leftAt, name);
    return problem;
}

/// Takes a lease. While `file` stays open, no program has the file open to
/// write, and one that wants to open it so waits. Without the lease, nothing
/// tells that no text gets lost.
Done takeLease(const Descriptor& folder, const Descriptor& file, const QString& what)
{
    // A program that opens the file breaks the lease, and the kernel then
    // sends a signal. SIGIO would end the process. SIGURG does nothing.
    if (!file.isValid() || ::fcntl(file.get(), F_SETSIG, SIGURG) != 0) {
        return std::unexpected(systemProblem(folder, errno, what));
    }
    if (::fcntl(file.get(), F_SETLEASE, F_RDLCK) == 0) {
        return {};
    }
    if (errno == EAGAIN) {
        return std::unexpected(ActionProblem{
            .error = FileActionError::ChangedSince,
            .reason = what + QLatin1String(": a program has it open to write, or the server gives no lease")});
    }
    ActionProblem problem = systemProblem(folder, errno, what);
    if (problem.error == FileActionError::NotSupported) {
        problem.reason += QLatin1String(". The disk cannot tell whether a program writes into it");
    }
    return std::unexpected(problem);
}

/// Removes an entry that has a private name, when it is still as the action
/// made it.
Done removeAside(const Descriptor& folder, const QByteArray& aside, const MadeEntry& made, const Descriptor* leased,
                 const QString& what)
{
    const auto now = freshNodeAt(folder.get(), aside);
    if (!now || !isAsMade(folder, aside, *now, made)) {
        return std::unexpected(changedProblem(what));
    }
    // A program that waits in open() for the end of the lease would write into
    // a file with no name.
    if (leased && ::fcntl(leased->get(), F_GETLEASE) != F_RDLCK) {
        return std::unexpected(changedProblem(what));
    }
    if (::unlinkat(folder.get(), aside.constData(), S_ISDIR(now->mode) ? AT_REMOVEDIR : 0) != 0) {
        const bool isFull = errno == ENOTEMPTY || errno == EEXIST;
        return std::unexpected(isFull ? changedProblem(what) : systemProblem(folder, errno, what));
    }
    return {};
}

/// The entry leaves its name first. Then no other program can put a file
/// between the second check and the removal.
std::expected<QByteArray, ActionProblem> undoChange(const Descriptor& folder, const MadeEntry& made)
{
    const QString what = QLatin1String("Cannot remove ") + quotedName(made.name) + QLatin1String(" again");
    const auto before = nodeAt(folder.get(), made.name);
    if (!before) {
        return std::unexpected(systemProblem(folder, before.error(), what));
    }
    if (!isAsMade(folder, made.name, *before, made)) {
        return std::unexpected(changedProblem(what));
    }
    const QByteArray aside = privateName();
    if (const auto moved = moveNoReplace(folder.get(), made.name, aside); !moved) {
        return std::unexpected(moveProblem(folder, moved.error(), what));
    }

    // The lease must live until the file is gone or has its name again.
    Descriptor file;
    Done removed;
    if (S_ISREG(made.node.mode)) {
        file = Descriptor(
            ::openat(folder.get(), aside.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
        removed = takeLease(folder, file, what);
    }
    if (removed) {
        removed = removeAside(folder, aside, made, file.isValid() ? &file : nullptr, what);
    }
    if (removed) {
        return made.name;
    }
    tellNewName(removed.error(), putBack(folder.get(), aside, made.name), made.name);
    return std::unexpected(std::move(removed.error()));
}

std::expected<QByteArray, ActionProblem> undoChange(const Descriptor& folder, const RenamedEntry& renamed)
{
    const QString what =
        QStringLiteral("Cannot rename %1 to %2 again").arg(quotedName(renamed.to), quotedName(renamed.from));
    const auto before = nodeAt(folder.get(), renamed.to);
    if (!before) {
        return std::unexpected(systemProblem(folder, before.error(), what));
    }
    if (before->id != renamed.id) {
        return std::unexpected(changedProblem(what));
    }
    if (const auto moved = moveEntry(folder.get(), renamed.to, renamed.from); !moved) {
        return std::unexpected(moveProblem(folder, moved.error(), renamed.to, what));
    }
    // Another program can replace the entry between the check and the rename.
    // Its file goes back.
    if (const auto after = freshNodeAt(folder.get(), renamed.from); after && after->id != renamed.id) {
        ActionProblem problem = changedProblem(what);
        if (const auto back = moveEntry(folder.get(), renamed.from, renamed.to); !back) {
            tellNewName(problem, back.error().leftAt, renamed.to);
        }
        return std::unexpected(problem);
    }
    return renamed.from;
}

} // namespace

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
    result.isUndo = request.isUndo;
    result.action = request.isUndo ? nextUndo() : request.action;
    Outcome outcome = act(request);
    if (outcome) {
        result.fileName = std::move(*outcome);
        return result;
    }
    ActionProblem& problem = outcome.error();
    result.error = problem.error;
    result.nameError = problem.nameError;
    result.folderState = problem.folderState;
    result.reason = std::move(problem.reason);
    result.fileName = std::move(problem.leftAt);
    return result;
}

ActionRunner::Outcome ActionRunner::act(const ActionRequest& request)
{
    if (request.isUndo) {
        if (m_steps.empty()) {
            return std::unexpected(ActionProblem{.error = FileActionError::NothingToUndo,
                                                 .reason = QStringLiteral("There is no action to undo")});
        }
        // The step goes away in each case. One that failed would stop the
        // steps below it.
        const UndoStep step = std::move(m_steps.back());
        m_steps.pop_back();
        const auto folder = openActionFolder(step.folder, request.home);
        if (!folder) {
            return std::unexpected(folder.error());
        }
        return std::visit(
            [&folder](const auto& change) {
                return undoChange(*folder, change);
            },
            step.change);
    }

    const auto folder = openActionFolder(request.folder, request.home);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    return request.action == FileAction::Rename ? rename(request, *folder) : make(request, *folder);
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
        if (const auto valid = checkEntryName(request.entry); !valid) {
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
        case FileAction::Rename:
        case FileAction::NoAction:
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
    const QByteArray name = made.name;
    remember({request.action, request.folder, std::move(made)});
    return name;
}

ActionRunner::Outcome ActionRunner::rename(const ActionRequest& request, const Descriptor& folder)
{
    const QByteArray& from = request.entry;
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
        return from;
    }
    if (const auto moved = moveEntry(folder.get(), from, to); !moved) {
        return std::unexpected(moveProblem(folder, moved.error(), from, what));
    }
    remember({FileAction::Rename, request.folder, RenamedEntry{from, to, node->id}});
    return to;
}

} // namespace PhosphorServiceFiles
