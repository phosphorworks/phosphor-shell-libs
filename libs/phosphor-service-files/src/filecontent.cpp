// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filecontent.h"

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

std::expected<Descriptor, int> openToRead(int folder, const QByteArray& name, int flags)
{
    Descriptor file(::openat(folder, name.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY | flags));
    if (!file.isValid()) {
        return std::unexpected(errno);
    }
    return file;
}

std::expected<QByteArray, int> readContent(const Descriptor& file, qint64 maxBytes, Limit limit)
{
    struct stat info{};
    if (::fstat(file.get(), &info) != 0) {
        return std::unexpected(errno);
    }
    if (!S_ISREG(info.st_mode)) {
        return std::unexpected(EINVAL);
    }
    if (limit == Limit::Refuse && info.st_size > maxBytes) {
        return std::unexpected(EFBIG);
    }
    // One byte more shows that the file grew after fstat().
    const qint64 wanted = limit == Limit::Refuse ? maxBytes + 1 : maxBytes;
    QByteArray content(qMin(wanted, qint64(info.st_size) + 1), Qt::Uninitialized);
    qsizetype used = 0;
    while (used < wanted) {
        if (used == content.size()) {
            content.resize(qMin(wanted, qint64(used) * 2));
        }
        const ssize_t count = ::read(file.get(), content.data() + used, size_t(content.size() - used));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(errno);
        }
        if (count == 0) {
            break;
        }
        used += count;
    }
    if (limit == Limit::Refuse && used > maxBytes) {
        return std::unexpected(EFBIG);
    }
    content.truncate(used);
    return content;
}

int writeAll(const Descriptor& file, const QByteArray& content)
{
    for (qsizetype written = 0; written < content.size();) {
        const ssize_t count = ::write(file.get(), content.constData() + written, size_t(content.size() - written));
        if (count < 0 && errno != EINTR) {
            return errno;
        }
        written += qMax(ssize_t(0), count);
    }
    // Some disks tell only here that they are full. EINVAL is the answer of one
    // that cannot do it.
    if (::fsync(file.get()) != 0 && errno != EINVAL) {
        return errno;
    }
    return 0;
}

} // namespace PhosphorServiceFiles
