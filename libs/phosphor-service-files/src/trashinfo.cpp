// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashinfo.h"

#include "nametext.h"
#include "trashfolder.h"

#include <QDateTime>

#include <cerrno>
#include <tuple>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The largest info file that is copied. A real one has a path of 4 KiB at
/// most, and each byte can take 3.
constexpr qsizetype kMaxInfoBytes = 64 * 1024;

const QByteArray kUnsureLine = QByteArrayLiteral("X-Phosphor-Unsure=true");

std::expected<void, int> writeAll(int file, const QByteArray& text)
{
    qsizetype done = 0;
    while (done < text.size()) {
        const ssize_t count = ::write(file, text.constData() + done, size_t(text.size() - done));
        if (count < 0 && errno != EINTR) {
            return std::unexpected(errno);
        }
        done += qMax(ssize_t(0), count);
    }
    return {};
}

struct InfoContent
{
    NodeId id;
    QByteArray text;
};

std::expected<InfoContent, int> readInfo(const Descriptor& info, const QByteArray& entry)
{
    const Descriptor file(
        ::openat(info.get(), infoName(entry).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
    if (!file.isValid()) {
        return std::unexpected(errno);
    }
    const auto node = nodeOf(file.get());
    if (!node) {
        return std::unexpected(node.error());
    }
    QByteArray text(kMaxInfoBytes + 1, Qt::Uninitialized);
    qsizetype used = 0;
    while (used < text.size()) {
        const ssize_t count = ::read(file.get(), text.data() + used, size_t(text.size() - used));
        if (count < 0 && errno != EINTR) {
            return std::unexpected(errno);
        }
        if (count == 0) {
            text.truncate(used);
            return InfoContent{node->id, std::move(text)};
        }
        used += qMax(ssize_t(0), count);
    }
    return std::unexpected(EFBIG);
}

} // namespace

QByteArray infoName(const QByteArray& entry)
{
    return entry + kInfoSuffix;
}

QByteArray infoText(const QByteArray& path)
{
    return "[Trash Info]\nPath=" + path.toPercentEncoding("/") + "\nDeletionDate="
        + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")).toLatin1() + '\n';
}

void tellLeft(ActionProblem& problem, const QByteArray& left)
{
    if (!left.isEmpty()) {
        problem.leftText = QLatin1String("An info file with the name ") + quotedName(left) + QLatin1String(" stays");
        problem.reason += QLatin1String(". ") + problem.leftText;
    }
}

std::expected<OwnInfo, InfoFault> writeInfo(const Descriptor& info, const QByteArray& entry, const QByteArray& text)
{
    const QByteArray name = infoName(entry);
    Descriptor file(::openat(info.get(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return std::unexpected(InfoFault{errno});
    }
    // It shows after the end of the writing which file is the own one.
    Descriptor own(::fcntl(file.get(), F_DUPFD_CLOEXEC, 0));
    const auto node = nodeOf(file.get());
    auto written = writeAll(file.get(), text);
    // Some disks tell only at the end that they are full.
    if (::close(file.release()) != 0 && written) {
        written = std::unexpected(errno);
    }
    if (!node || !written) {
        // With no descriptor left, only the number tells which file it is.
        const bool isGone =
            own.isValid() ? removeOwnFile(info.get(), name, own.get()) : node && removeInfo(info, entry, node->id);
        return std::unexpected(InfoFault{node ? written.error() : node.error(), isGone ? QByteArray() : name});
    }
    return OwnInfo{node->id, std::move(own), text.size(), text.size()};
}

std::expected<OwnInfo, InfoFault> writeInfoUnsure(const Descriptor& info, const QByteArray& entry,
                                                  const QByteArray& text)
{
    auto written = writeInfo(info, entry, text + (text.endsWith('\n') ? "" : "\n") + kUnsureLine + '\n');
    if (written) {
        written->sureSize = text.size();
    }
    return written;
}

void confirmInfo(const OwnInfo& own)
{
    const auto node = nodeOf(own.file.get());
    // Another program can have written to it.
    if (node && node->size == quint64(own.size)) {
        std::ignore = ::ftruncate(own.file.get(), own.sureSize);
    }
}

std::expected<bool, int> isUnsure(const Descriptor& info, const QByteArray& entry, const NodeId& id)
{
    const auto present = readInfo(info, entry);
    if (!present) {
        return std::unexpected(present.error() == ENOENT ? ESTALE : present.error());
    }
    if (present->id != id) {
        return std::unexpected(ESTALE);
    }
    return present->text.split('\n').contains(kUnsureLine);
}

bool removeInfo(const Descriptor& info, const QByteArray& entry, const NodeId& id)
{
    return removeInfo(info, entry, OwnInfo{id, Descriptor()});
}

bool removeInfo(const Descriptor& info, const QByteArray& entry, OwnInfo own)
{
    const QByteArray name = infoName(entry);
    const auto node = freshNodeAt(info.get(), name);
    if (!node) {
        return node.error() == ENOENT;
    }
    if (node->id != own.id) {
        return false;
    }
    own.file = Descriptor();
    if (::unlinkat(info.get(), name.constData(), 0) == 0) {
        return true;
    }
    // A disk can delete it and report an error.
    const auto left = freshNodeAt(info.get(), name);
    return !left && left.error() == ENOENT;
}

std::expected<std::optional<NodeId>, int> infoOf(const Descriptor& info, const QByteArray& entry)
{
    // A longer name leaves no place for the end of the name of an info file.
    if (!info.isValid() || entry.size() > kMaxTrashNameBytes) {
        return std::nullopt;
    }
    const auto node = nodeAt(info.get(), infoName(entry));
    if (!node && node.error() != ENOENT) {
        return std::unexpected(node.error());
    }
    return node && S_ISREG(node->mode) ? std::optional(node->id) : std::nullopt;
}

std::expected<OwnInfo, InfoFault> copyInfo(const Descriptor& info, const QByteArray& from, const NodeId& id,
                                           const QByteArray& to)
{
    const QByteArray oldName = infoName(from);
    const QByteArray newName = infoName(to);
    const int error = ::linkat(info.get(), oldName.constData(), info.get(), newName.constData(), 0) == 0 ? 0 : errno;
    // A disk can make the link and report an error, also that the name is taken.
    const auto linked = error != 0 ? freshNodeAt(info.get(), newName) : std::unexpected(0);
    if (error != 0 && !(linked && linked->id == id)) {
        if (error == ENOENT || error == EEXIST) {
            return std::unexpected(InfoFault{error});
        }
        if (!linked && linked.error() != ENOENT) {
            return std::unexpected(InfoFault{error, newName});
        }
        // FAT has no links.
        const auto present = readInfo(info, from);
        if (!present || present->id != id) {
            return std::unexpected(InfoFault{present ? ESTALE : present.error()});
        }
        return writeInfo(info, to, present->text);
    }
    // It comes first, so that the disk keeps the number that the look gives.
    Descriptor file(::openat(info.get(), newName.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
    const auto made = freshNodeAt(info.get(), newName);
    if (!made) {
        return std::unexpected(InfoFault{made.error(), made.error() == ENOENT ? QByteArray() : newName});
    }
    if (made->id == id) {
        return OwnInfo{id, std::move(file)};
    }
    const auto present = freshNodeAt(info.get(), oldName);
    if (present && present->id == made->id) {
        // Another file came to the old name before the link. It keeps that name.
        const bool isGone = removeInfo(info, to, made->id);
        return std::unexpected(InfoFault{ESTALE, isGone ? QByteArray() : newName});
    }
    // Some disks give each link a number of its own. Then only the content tells
    // that it is the same file.
    const auto before = readInfo(info, from);
    const auto after = readInfo(info, to);
    if (before && after && before->id == id && before->text == after->text) {
        return OwnInfo{after->id, std::move(file)};
    }
    return std::unexpected(InfoFault{ESTALE, newName});
}

std::expected<OwnInfo, InfoFault> copyInfoUnsure(const Descriptor& info, const QByteArray& from, const NodeId& id,
                                                 const QByteArray& to)
{
    const auto present = readInfo(info, from);
    if (!present || present->id != id) {
        return std::unexpected(InfoFault{present ? ESTALE : present.error()});
    }
    return writeInfoUnsure(info, to, present->text);
}

} // namespace PhosphorServiceFiles
