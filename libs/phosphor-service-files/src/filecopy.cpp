// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filecopy.h"

#include <QByteArray>
#include <QByteArrayList>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// How much one call copies. A stop waits for one part at most.
constexpr quint64 kPartBytes = 1024 * 1024;

/// How much a file with the size 0 can give. Files of the kernel have no size.
constexpr quint64 kMaxUnknownBytes = 64 * 1024 * 1024;

constexpr char kAccessList[] = "system.posix_acl_access";

using Done = std::expected<void, CopyFault>;
using Count = std::expected<quint64, CopyFault>;

std::unexpected<CopyFault> sourceFault(int error)
{
    return std::unexpected(CopyFault{CopyFault::Kind::Source, error});
}

std::unexpected<CopyFault> targetFault(int error)
{
    return std::unexpected(CopyFault{CopyFault::Kind::Target, error});
}

bool isNoRoom(int error)
{
    return error == ENOSPC || error == EDQUOT || error == EFBIG;
}

/// Copies parts of a file.
class PartCopy
{
public:
    PartCopy(const Descriptor& source, const Descriptor& target)
        : m_source(source.get())
        , m_target(target.get())
    {
    }

    /// Copies some bytes, and gives how many. 0 is the end of the source.
    Count copy(quint64 at, quint64 most)
    {
        most = std::min(most, kPartBytes);
        while (m_usesKernel) {
            off64_t from = off64_t(at);
            off64_t to = off64_t(at);
            const ssize_t count = ::copy_file_range(m_source, &from, m_target, &to, size_t(most), 0);
            if (count > 0) {
                return quint64(count);
            }
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count < 0 && isNoRoom(errno)) {
                return targetFault(errno);
            }
            // The disks do not know the call, or one of them failed. Reading and
            // writing then tells which. The kernel also gives 0 for its files.
            m_usesKernel = false;
        }
        return readAndWrite(at, most);
    }

private:
    Count readAndWrite(quint64 at, quint64 most)
    {
        if (!m_buffer) {
            m_buffer = std::make_unique_for_overwrite<char[]>(kPartBytes);
        }
        ssize_t count = 0;
        do {
            count = ::pread(m_source, m_buffer.get(), size_t(most), off_t(at));
        } while (count < 0 && errno == EINTR);
        if (count < 0) {
            return sourceFault(errno);
        }
        for (ssize_t done = 0; done < count;) {
            const ssize_t written =
                ::pwrite(m_target, m_buffer.get() + done, size_t(count - done), off_t(at) + off_t(done));
            if (written > 0) {
                done += written;
            } else if (written == 0 || errno != EINTR) {
                return targetFault(written == 0 ? EIO : errno);
            }
        }
        return quint64(count);
    }

    const int m_source;
    const int m_target;
    bool m_usesKernel = true;
    std::unique_ptr<char[]> m_buffer;
};

/// A file with the size 0 can still have content, as in `/proc`.
Done copyUnknownSize(PartCopy& parts, const CopyMeter& meter)
{
    for (quint64 at = 0;;) {
        if (meter.shouldStop()) {
            return std::unexpected(CopyFault{CopyFault::Kind::Canceled});
        }
        const Count count = parts.copy(at, kPartBytes);
        if (!count) {
            return std::unexpected(count.error());
        }
        if (*count == 0) {
            return {};
        }
        at += *count;
        if (at > kMaxUnknownBytes) {
            return std::unexpected(CopyFault{CopyFault::Kind::Endless});
        }
    }
}

/// The next bytes of a file that are no hole.
struct Stretch
{
    quint64 start = 0;
    quint64 end = 0;
};

Stretch nextStretch(const Descriptor& source, quint64 at, quint64 size)
{
    const off_t data = ::lseek(source.get(), off_t(at), SEEK_DATA);
    if (data < 0) {
        // ENXIO: there are only holes. Each other error: the disk knows no holes.
        return errno == ENXIO ? Stretch{size, size} : Stretch{at, size};
    }
    const quint64 start = std::clamp(quint64(data), at, size);
    const off_t hole = ::lseek(source.get(), off_t(start), SEEK_HOLE);
    return {start, hole > off_t(start) ? std::min(quint64(hole), size) : size};
}

/// Copies the bytes up to the size at the start, so a file that grows has an
/// end.
Done copyKnownSize(PartCopy& parts, const Descriptor& source, quint64 size, const Descriptor& target,
                   const CopyMeter& meter)
{
    for (quint64 at = 0; at < size;) {
        const Stretch stretch = nextStretch(source, at, size);
        meter.onBytes(stretch.start - at);
        at = stretch.start;
        while (at < stretch.end) {
            if (meter.shouldStop()) {
                return std::unexpected(CopyFault{CopyFault::Kind::Canceled});
            }
            const Count count = parts.copy(at, stretch.end - at);
            if (!count) {
                return std::unexpected(count.error());
            }
            if (*count == 0) {
                return std::unexpected(CopyFault{CopyFault::Kind::Changed}); // it got shorter
            }
            at += *count;
            meter.onBytes(*count);
        }
    }
    // The hole at the end.
    if (::ftruncate(target.get(), off_t(size)) != 0) {
        return targetFault(errno);
    }
    return {};
}

} // namespace

Done copyContent(const Descriptor& source, const Node& node, const Descriptor& target, const CopyMeter& meter)
{
    if (meter.shouldStop()) {
        return std::unexpected(CopyFault{CopyFault::Kind::Canceled});
    }
    PartCopy parts(source, target);
    Done done;
    if (node.size == 0) {
        done = copyUnknownSize(parts, meter);
    } else if (::ioctl(target.get(), FICLONE, source.get()) == 0) {
        meter.onBytes(node.size);
    } else {
        done = copyKnownSize(parts, source, node.size, target, meter);
    }
    if (!done) {
        return done;
    }
    const auto now = nodeOf(source.get());
    if (!now) {
        return sourceFault(now.error());
    }
    if (now->size != node.size || now->modified != node.modified) {
        return std::unexpected(CopyFault{CopyFault::Kind::Changed});
    }
    return {};
}

void copyAttributes(const Descriptor& source, const Descriptor& target)
{
    QByteArray list(XATTR_LIST_MAX, Qt::Uninitialized);
    const ssize_t length = ::flistxattr(source.get(), list.data(), size_t(list.size()));
    if (length <= 0) {
        return;
    }
    list.truncate(length);
    QByteArray value(XATTR_SIZE_MAX, Qt::Uninitialized);
    const QByteArrayList names = list.split('\0');
    for (const QByteArray& name : names) {
        if (!name.startsWith("user.")) {
            continue;
        }
        const ssize_t size = ::fgetxattr(source.get(), name.constData(), value.data(), size_t(value.size()));
        if (size >= 0) {
            ::fsetxattr(target.get(), name.constData(), value.constData(), size_t(size), 0);
        }
    }
}

bool hasAccessList(const Descriptor& entry)
{
    return ::fgetxattr(entry.get(), kAccessList, nullptr, 0) > 0;
}

mode_t copyRights(const Descriptor& source, const Node& node, const Descriptor& target)
{
    const bool isFolder = S_ISDIR(node.mode);
    mode_t rights = node.mode & (isFolder ? 01777 : 0777);
    const auto made = nodeOf(target.get());
    if (hasAccessList(source)) {
        // The bits of the group are the most that the list gives to anyone.
        rights &= ~mode_t(S_IRWXG | S_IRWXO);
    } else if (!made || made->group != node.group) {
        const mode_t both = (rights >> 3) & rights & S_IRWXO;
        rights = (rights & ~mode_t(S_IRWXG | S_IRWXO)) | (both << 3) | both;
    }
    if (node.owner != ::geteuid()) {
        rights |= isFolder ? S_IRUSR | S_IXUSR : S_IRUSR; // this user could read it
    }
    // The target folder gives its group to new folders, and that stays.
    if (isFolder && made) {
        rights |= made->mode & S_ISGID;
    }
    return rights;
}

Done finishCopy(const Descriptor& source, const Descriptor& target, mode_t rights, qint64 modified)
{
    const auto now = nodeOf(source.get());
    if (!now) {
        return sourceFault(now.error());
    }
    if (::fchmod(target.get(), rights & copyRights(source, *now, target)) != 0 && errno != EPERM && errno != EOPNOTSUPP
        && errno != ENOSYS) {
        return targetFault(errno);
    }
    ::futimens(target.get(), CopyTimes(modified).values);
    return {};
}

Done closeWritten(Descriptor& file)
{
    if (::close(file.release()) != 0 && errno != EINTR) {
        return targetFault(errno);
    }
    return {};
}

CopyTimes::CopyTimes(qint64 modified)
{
    constexpr qint64 second = 1'000'000'000;
    const qint64 part = ((modified % second) + second) % second;
    values[0] = {.tv_sec = 0, .tv_nsec = UTIME_OMIT};
    values[1] = {.tv_sec = time_t((modified - part) / second), .tv_nsec = long(part)};
}

} // namespace PhosphorServiceFiles
