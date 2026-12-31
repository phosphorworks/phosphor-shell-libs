// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "zipwriter.h"

#include <algorithm>
#include <cerrno>

#include <archive.h>
#include <archive_entry.h>
#include <locale.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Kind = CopyFault::Kind;
using Done = std::expected<void, CopyFault>;

/// How much one step reads. A stop waits for one part at most.
constexpr std::size_t kPartBytes = 1024 * 1024;
/// How much one call writes.
constexpr int kBlockBytes = 256 * 1024;
constexpr qint64 kSecond = 1'000'000'000;

Done fail(Kind kind, int error = 0)
{
    return std::unexpected(CopyFault{kind, error});
}

struct FreeEntry
{
    void operator()(archive_entry* entry) const
    {
        ::archive_entry_free(entry);
    }
};
using Entry = std::unique_ptr<archive_entry, FreeEntry>;

/// libarchive marks the names as UTF-8 only when the character set of the thread is UTF-8. With
/// that set, it also takes each byte of a name as it is.
class Utf8Thread
{
public:
    Utf8Thread()
        : m_locale(::newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr))
        , m_error(m_locale ? 0 : errno)
        , m_before(m_locale ? ::uselocale(m_locale) : nullptr)
    {
    }
    Q_DISABLE_COPY_MOVE(Utf8Thread)
    ~Utf8Thread()
    {
        if (m_locale) {
            ::uselocale(m_before);
            ::freelocale(m_locale);
        }
    }
    /// An `errno` value, or 0.
    [[nodiscard]] int error() const
    {
        return m_error;
    }

private:
    const locale_t m_locale;
    const int m_error;
    const locale_t m_before;
};

} // namespace

class ZipWriter::Work
{
public:
    explicit Work(const Descriptor& file)
        : m_file(file.get())
        , m_archive(::archive_write_new())
    {
    }
    Q_DISABLE_COPY_MOVE(Work)
    ~Work()
    {
        // libarchive frees the compressor of a file only at the end of that file. So it ends the
        // archive here too, and nothing of that goes to the disk.
        m_isDropped = true;
        ::archive_write_free(m_archive);
    }

    Done begin()
    {
        if (m_utf8.error() != 0 || !m_archive) {
            return fail(Kind::Target, m_utf8.error() != 0 ? m_utf8.error() : ENOMEM);
        }
        if (::archive_write_set_format_zip(m_archive) != ARCHIVE_OK
            || ::archive_write_set_bytes_per_block(m_archive, kBlockBytes) != ARCHIVE_OK
            // Else zeros follow the end of the archive.
            || ::archive_write_set_bytes_in_last_block(m_archive, 1) != ARCHIVE_OK
            || ::archive_write_open2(m_archive, this, nullptr, &Work::write, nullptr, nullptr) != ARCHIVE_OK) {
            return resultOf(false);
        }
        return {};
    }

    Done add(const QByteArray& path, const Node& node, const QByteArray& linkTarget = {})
    {
        const Entry entry(::archive_entry_new());
        if (!entry) {
            return fail(Kind::Target, ENOMEM);
        }
        ::archive_entry_set_pathname(entry.get(), path.constData());
        // No setuid, no setgid and no owner.
        ::archive_entry_set_mode(entry.get(), node.mode & (S_IFMT | 0777));
        const qint64 part = ((node.modified % kSecond) + kSecond) % kSecond;
        ::archive_entry_set_mtime(entry.get(), time_t((node.modified - part) / kSecond), long(part));
        ::archive_entry_set_size(entry.get(), S_ISREG(node.mode) ? la_int64_t(node.size) : 0);
        if (S_ISLNK(node.mode)) {
            ::archive_entry_set_symlink(entry.get(), linkTarget.constData());
        }
        // A warning tells that the archive has something else than it should.
        return resultOf(::archive_write_header(m_archive, entry.get()) == ARCHIVE_OK);
    }

    Done addContent(const Node& node, const Descriptor& source, const CopyMeter& meter)
    {
        if (!m_buffer) {
            m_buffer = std::make_unique_for_overwrite<char[]>(kPartBytes);
        }
        quint64 at = 0;
        for (;;) {
            if (meter.shouldStop()) {
                return fail(Kind::Canceled);
            }
            // At the end, one byte more tells if the file is longer now.
            const quint64 most = std::clamp<quint64>(node.size - at, 1, kPartBytes);
            ssize_t count = 0;
            do {
                count = ::pread(source.get(), m_buffer.get(), std::size_t(most), off_t(at));
            } while (count < 0 && errno == EINTR);
            if (count < 0) {
                return fail(Kind::Source, errno);
            }
            if ((count == 0) != (at == node.size)) {
                return fail(Kind::Changed);
            }
            if (count == 0) {
                break;
            }
            if (Done written = writeData(std::size_t(count)); !written) {
                return written;
            }
            at += quint64(count);
            meter.onBytes(quint64(count));
        }
        const auto now = freshNodeOf(source.get());
        if (!now) {
            return fail(Kind::Source, now.error());
        }
        if (now->size != node.size || now->modified != node.modified || now->changed != node.changed) {
            return fail(Kind::Changed);
        }
        return {};
    }

    Done endEntry()
    {
        return resultOf(::archive_write_finish_entry(m_archive) == ARCHIVE_OK);
    }

    Done finish()
    {
        return resultOf(::archive_write_close(m_archive) == ARCHIVE_OK);
    }

private:
    /// It takes all bytes, also after a fault. libarchive does not write the rest of its last
    /// block, and after an error it does not free everything. `resultOf()` tells the fault.
    static la_ssize_t write(archive*, void* self, const void* data, std::size_t size)
    {
        Work* const work = static_cast<Work*>(self);
        for (std::size_t done = 0; done < size && work->m_error == 0 && !work->m_isDropped;) {
            const ssize_t count = ::write(work->m_file, static_cast<const char*>(data) + done, size - done);
            if (count > 0) {
                done += std::size_t(count);
            } else if (count == 0 || errno != EINTR) {
                work->m_error = count == 0 ? EIO : errno;
            }
        }
        return la_ssize_t(size);
    }

    Done writeData(std::size_t size)
    {
        for (std::size_t done = 0; done < size;) {
            const la_ssize_t count = ::archive_write_data(m_archive, m_buffer.get() + done, size - done);
            if (Done result = resultOf(count > 0); !result) {
                return result;
            }
            done += std::size_t(count);
        }
        return {};
    }

    /// `isOk` is the answer of libarchive, which does not know a fault of the disk.
    [[nodiscard]] Done resultOf(bool isOk) const
    {
        if (m_error != 0) {
            return fail(Kind::Target, m_error);
        }
        const int error = isOk ? 0 : ::archive_errno(m_archive);
        return isOk ? Done() : fail(Kind::Target, error > 0 ? error : EIO);
    }

    const int m_file;
    /// For as long as the archive.
    const Utf8Thread m_utf8;
    archive* const m_archive;
    /// Why the disk did not take the bytes, as an `errno` value.
    int m_error = 0;
    /// Nobody wants the archive any more, and its file can be closed.
    bool m_isDropped = false;
    std::unique_ptr<char[]> m_buffer;
};

bool canPackPath(const QByteArray& path)
{
    // libarchive adds a slash to the path of a folder.
    return path.size() < 0xffff && path.isValidUtf8() && !path.contains('\\');
}

ZipWriter::ZipWriter(const Descriptor& file)
    : m_work(std::make_unique<Work>(file))
{
}

ZipWriter::~ZipWriter() = default;

Done ZipWriter::begin()
{
    return m_work->begin();
}

Done ZipWriter::addFolder(const QByteArray& path, const Node& node)
{
    return m_work->add(path, node).and_then([this] {
        return m_work->endEntry();
    });
}

Done ZipWriter::addLink(const QByteArray& path, const Node& node, const QByteArray& target)
{
    return m_work->add(path, node, target).and_then([this] {
        return m_work->endEntry();
    });
}

Done ZipWriter::addFile(const QByteArray& path, const Node& node, const Descriptor& source, const CopyMeter& meter)
{
    return m_work->add(path, node)
        .and_then([&] {
            return m_work->addContent(node, source, meter);
        })
        .and_then([this] {
            return m_work->endEntry();
        });
}

Done ZipWriter::finish()
{
    return m_work->finish();
}

} // namespace PhosphorServiceFiles
