// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashinfo.h"

#include "trashfolder.h"

#include <QDateTime>

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The largest info file that is copied. A real one has a path of 4 KiB at
/// most, and each byte can take 3.
constexpr qsizetype kMaxInfoBytes = 64 * 1024;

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

std::expected<QByteArray, int> readInfo(const Descriptor& info, const QByteArray& entry)
{
    const Descriptor file(
        ::openat(info.get(), infoName(entry).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC));
    if (!file.isValid()) {
        return std::unexpected(errno);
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
            return text;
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

std::expected<NodeId, int> writeInfo(const Descriptor& info, const QByteArray& entry, const QByteArray& text)
{
    const QByteArray name = infoName(entry);
    Descriptor file(::openat(info.get(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!file.isValid()) {
        return std::unexpected(errno);
    }
    const auto node = nodeOf(file.get());
    auto written = writeAll(file.get(), text);
    // Some disks tell only at the end that they are full.
    if (::close(file.release()) != 0 && written) {
        written = std::unexpected(errno);
    }
    if (!node || !written) {
        ::unlinkat(info.get(), name.constData(), 0);
        return std::unexpected(node ? written.error() : node.error());
    }
    return node->id;
}

void removeInfo(const Descriptor& info, const QByteArray& entry, const NodeId& id)
{
    const QByteArray name = infoName(entry);
    if (const auto node = nodeAt(info.get(), name); node && node->id == id) {
        ::unlinkat(info.get(), name.constData(), 0);
    }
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

std::expected<NodeId, int> copyInfo(const Descriptor& info, const QByteArray& from, const QByteArray& to)
{
    const QByteArray newName = infoName(to);
    if (::linkat(info.get(), infoName(from).constData(), info.get(), newName.constData(), 0) == 0) {
        const auto node = nodeAt(info.get(), newName);
        if (node) {
            return node->id;
        }
        ::unlinkat(info.get(), newName.constData(), 0);
        return std::unexpected(node.error());
    }
    if (errno == ENOENT || errno == EEXIST) {
        return std::unexpected(errno);
    }
    // FAT has no links.
    const auto text = readInfo(info, from);
    return text ? writeInfo(info, to, *text) : std::unexpected(text.error());
}

} // namespace PhosphorServiceFiles
