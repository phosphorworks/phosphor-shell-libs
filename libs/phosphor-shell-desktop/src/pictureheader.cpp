// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "pictureheader.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QIODevice>
#include <QImageIOHandler>
#include <QImageReader>
#include <QMimeDatabase>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <new>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace PhosphorShellDesktop {

namespace {

/// The start of the file, which is in the memory before Qt looks for the format. Most formats show themselves there.
constexpr qint64 kStartBytes = 64 * 1024;

/// A file that gives only so many bytes. It can seek, because some formats have their header at the end.
class HeaderFile : public QIODevice
{
public:
    HeaderFile(const QString& path, qint64 maxBytes, const std::function<bool()>& shouldStop)
        : m_file(::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC))
        , m_left(maxBytes)
        , m_shouldStop(shouldStop)
    {
        struct stat info{};
        if (m_file < 0 || ::fstat(m_file, &info) != 0 || !S_ISREG(info.st_mode)) {
            return;
        }
        m_size = info.st_size;
        QByteArray start(std::min(m_size, kStartBytes), Qt::Uninitialized);
        if (!start.isEmpty() && readAt(0, start.data(), start.size()) != start.size()) {
            return;
        }
        m_start = start;
        // With no buffer, which would read more than the reader asks for.
        QIODevice::open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    Q_DISABLE_COPY_MOVE(HeaderFile)
    ~HeaderFile() override
    {
        if (m_file >= 0) {
            ::close(m_file);
        }
    }

    [[nodiscard]] bool isSequential() const override
    {
        return false;
    }
    [[nodiscard]] qint64 size() const override
    {
        return m_size;
    }
    bool seek(qint64 place) override
    {
        if (!QIODevice::seek(place)) {
            return false;
        }
        m_place = place;
        return true;
    }
    /// Now it reads from the disk too. Until then, the file ends after its start.
    void allowDisk()
    {
        m_canUseDisk = true;
    }
    /// The reader wanted bytes of the file that it did not get, so what it says is not sure.
    [[nodiscard]] bool isIncomplete() const
    {
        return m_isIncomplete;
    }

protected:
    qint64 readData(char* data, qint64 count) override
    {
        if (count <= 0) {
            return 0; // then there can be no target
        }
        qint64 got = 0;
        if (m_place < m_start.size()) {
            got = std::min(count, m_start.size() - m_place);
            std::memcpy(data, m_start.constData() + m_place, std::size_t(got));
        }
        // All in one call, because a reader takes a short answer for the end of the file.
        if (got < count && m_canUseDisk) {
            const qint64 more = readAt(m_place + got, data + got, count - got);
            got = more < 0 && got == 0 ? -1 : got + std::max(qint64(0), more);
        }
        m_place += std::max(qint64(0), got);
        return got;
    }
    qint64 writeData(const char*, qint64) override
    {
        return -1;
    }

private:
    /// Gives fewer bytes only at the end of the file, or else it is incomplete.
    qint64 readAt(qint64 place, char* data, qint64 count)
    {
        const qint64 wanted = std::min(count, m_size - place);
        if (wanted <= 0) {
            return 0;
        }
        qint64 used = 0;
        bool isStopped = m_shouldStop();
        while (!isStopped && used < wanted && m_left > 0) {
            const ssize_t got =
                ::pread(m_file, data + used, std::size_t(std::min(wanted - used, m_left)), place + used);
            const int error = errno;
            // Also after the read, because a disk can hang until long after the stop.
            isStopped = m_shouldStop();
            if (got < 0 && error == EINTR) {
                continue;
            }
            if (got <= 0) {
                break;
            }
            used += got;
            m_left -= got;
        }
        m_isIncomplete = m_isIncomplete || isStopped || used < wanted;
        return used > 0 && !isStopped ? used : -1;
    }

    const int m_file;
    qint64 m_size = 0;
    QByteArray m_start;
    bool m_canUseDisk = false;
    qint64 m_place = 0;
    qint64 m_left;
    bool m_isIncomplete = false;
    const std::function<bool()>& m_shouldStop;
};

/// A drawing has no pixels. Its reader would give another unit, or would read all of it.
bool isDrawing(const QByteArray& format)
{
    static constexpr std::array<QByteArrayView, 6> formats{"svg", "svgz", "pdf", "eps", "epsf", "epsi"};
    return std::ranges::contains(formats, QByteArrayView(format));
}

/// The photo of a camera can be a TIFF file whose first picture is a small preview. Its reader then gives the size of
/// that one. The name alone decides here, so this reads nothing of the file.
bool isPreview(const QByteArray& format, const QString& path)
{
    return format == "tiff"
        && QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).inherits(u"image/x-dcraw"_s);
}

QSize readSize(const QString& path, qint64 maxBytes, const std::function<bool()>& shouldStop)
{
    HeaderFile file(path, maxBytes, shouldStop);
    if (!file.isOpen()) {
        return {};
    }
    // The content decides the format, and not the name.
    QImageReader reader(&file);
    // Qt looks for the format with a lock for the whole program. So a read of a disk that hangs must not happen there,
    // or else each other picture waits, also one of the interface. This call only finds the format.
    if (!reader.supportsOption(QImageIOHandler::Size)) {
        return {};
    }
    file.allowDisk();
    if (!reader.canRead() || isDrawing(reader.format()) || isPreview(reader.format(), path)) {
        return {};
    }
    QSize size = reader.size();
    if (size.isValid() && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
        size.transpose();
    }
    return file.isIncomplete() || size.isEmpty() ? QSize() : size;
}

} // namespace

QSize sizeOfPicture(const QString& path, qint64 maxBytes, const std::function<bool()>& shouldStop)
{
    try {
        return readSize(path, maxBytes, shouldStop);
    } catch (const std::bad_alloc&) {
        // A reader can ask for the memory of a whole file, and a file with holes can be larger than each memory.
        return {};
    }
}

} // namespace PhosphorShellDesktop
