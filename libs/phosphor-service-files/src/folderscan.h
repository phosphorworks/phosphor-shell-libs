// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>

#include <QByteArray>
#include <QList>
#include <QString>

#include <atomic>
#include <expected>
#include <utility>
#include <vector>

namespace PhosphorServiceFiles {

/// A file descriptor that closes itself.
class Descriptor
{
public:
    explicit Descriptor(int fd = -1)
        : m_fd(fd)
    {
    }
    Descriptor(Descriptor&& other) noexcept
        : m_fd(std::exchange(other.m_fd, -1))
    {
    }
    Descriptor& operator=(Descriptor&& other) noexcept
    {
        std::swap(m_fd, other.m_fd);
        return *this;
    }
    Q_DISABLE_COPY(Descriptor)
    ~Descriptor();

    [[nodiscard]] int get() const
    {
        return m_fd;
    }
    [[nodiscard]] bool isValid() const
    {
        return m_fd >= 0;
    }

private:
    int m_fd = -1;
};

/// Why a folder has no entries to show.
struct FolderProblem
{
    FolderState state = FolderState::Missing;
    QString reason;
};

/// Two equal stamps are of the same file with the same content.
struct NodeStamp
{
    quint64 device = 0;
    quint64 inode = 0;
    qint64 size = 0;
    qint64 modified = 0;
    qint64 changed = 0;

    [[nodiscard]] bool operator==(const NodeStamp&) const = default;
};

/// The stamp of what a path names, through a link too, or an empty one.
[[nodiscard]] NodeStamp stampOfPath(const QString& path);
[[nodiscard]] NodeStamp stampOfDescriptor(const Descriptor& descriptor);

/// An entry, and what tells the next scan that it need not open the file.
struct ScanRecord
{
    FileEntry entry;
    NodeStamp node;
    NodeStamp target;
    /// The file was old enough at the scan. A file that changes again within
    /// one tick of the clock of the file system keeps its stamp.
    bool settled = false;
};

/// The largest `.desktop` file that the scan reads.
inline constexpr qint64 kMaxDesktopFileBytes = 1024 * 1024;

/// Opens the folder for a scan. The home folder is a problem, also through a
/// link.
[[nodiscard]] std::expected<Descriptor, FolderProblem> openFolder(const QString& folder, const QString& home);

/// Reads the entries of the open folder. `previous` are the records of the
/// last scan. A file with the same stamp is not opened again. A file that goes
/// away during the scan is left out. The scan ends early when `cancel` is
/// true, and the result then has no meaning.
[[nodiscard]] std::expected<std::vector<ScanRecord>, FolderProblem>
scanFolder(const Descriptor& descriptor, const QString& folder, const std::vector<ScanRecord>& previous,
           const QList<QByteArray>& languages, const std::atomic<bool>& cancel);

} // namespace PhosphorServiceFiles
