// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A program that has the source of a move mapped writes into it while it moves. The
// last text is then in the source or in the new one, and never in neither.
//
// This needs a disk where the kernel gives a file a new time for a write into a page
// that is not dirty. A disk in memory does not do that.

#include "transfertest.h"

#include <QCoreApplication>

#include <memory>
#include <optional>

#include <sys/mman.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

constexpr size_t kSize = 8192;

/// A program that has a file open, and writes one letter at its start.
class Writer
{
public:
    Writer(const QByteArray& path, bool isMapped)
        : m_file(::open(path.constData(), O_RDWR | O_CLOEXEC))
    {
        if (isMapped && m_file >= 0) {
            void* const page = ::mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, m_file, 0);
            m_page = page == MAP_FAILED ? nullptr : static_cast<volatile char*>(page);
        }
        m_isValid = m_file >= 0 && (m_page || !isMapped);
    }
    Q_DISABLE_COPY_MOVE(Writer)
    ~Writer()
    {
        if (m_page) {
            ::munmap(const_cast<char*>(m_page), kSize);
        }
        ::close(m_file);
    }
    [[nodiscard]] bool isValid() const
    {
        return m_isValid;
    }
    void write(char letter)
    {
        if (m_page) {
            m_page[0] = letter;
        } else {
            m_isValid = m_isValid && ::pwrite(m_file, &letter, 1, 0) == 1;
        }
        m_last = letter;
    }
    /// The way to the open file, also when it has another name.
    [[nodiscard]] QByteArray path() const
    {
        return "/proc/self/fd/" + QByteArray::number(m_file);
    }
    [[nodiscard]] char last() const
    {
        return m_last;
    }

private:
    int m_file = -1;
    volatile char* m_page = nullptr;
    bool m_isValid = false;
    char m_last = 0;
};

namespace {

const FileTestGuard* s_guard = nullptr;

/// What the kernel does here, with no code of the library: after a flush, a write into
/// a mapped page gives the file a new time. Nothing when the test could not find that out.
std::optional<bool> kernelTellsAWrite(const QByteArray& path)
{
    if (!put(path, QByteArray(kSize, '0'))) {
        return std::nullopt;
    }
    Writer writer(path, true);
    writer.write('A');
    if (!FileCalls::waitForALaterTime(root(), path)) {
        return std::nullopt;
    }
    const auto before = statOf(path);
    const int file = ::open(path.constData(), O_RDONLY | O_CLOEXEC);
    ::sync_file_range(file, 0, 0, SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER);
    ::close(file);
    writer.write('B');
    const auto after = statOf(path);
    ::unlink(path.constData());
    return before.st_mtim.tv_sec != after.st_mtim.tv_sec || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec;
}

} // namespace

class MoveMappedTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        s_guard->resetDesktop();
        clear(from());
        QVERIFY(putFolder(from()));
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(from());
    }

    void lastWriteIsNeverLost_data()
    {
        QTest::addColumn<bool>("isMapped");
        QTest::addColumn<bool>("writesOften");
        QTest::newRow("write()") << false << false;
        QTest::newRow("mapped, one write") << true << false;
        QTest::newRow("mapped, a write at each call") << true << true;
    }

    /// The program writes for the last time at each call of the move. Only the last
    /// calls are left out: after the last look at the file, nobody can see a write.
    void lastWriteIsNeverLost()
    {
        QFETCH(const bool, isMapped);
        QFETCH(const bool, writesOften);
        if (isMapped) {
            const std::optional<bool> tells = kernelTellsAWrite(from("probe"));
            QVERIFY(tells.has_value());
            if (!*tells) {
                QSKIP("the disk of this folder gives no new time for a write into a mapped page");
            }
        }
        int moments = 0;
        for (bool isEarly = true; isEarly; ++moments) {
            FileCalls::reset();
            FileCalls::setDisks({{from(), 77}});
            clear(at("a"));
            clear(from("a"));
            QVERIFY(put(from("a"), QByteArray(kSize, '0')));
            Writer writer(from("a"), isMapped);
            writer.write('A'); // the page is dirty before the move
            QVERIFY(writer.isValid());
            QVERIFY(FileCalls::waitForALaterTime(root(), writer.path()));
            int count = 0;
            bool hasClock = true;
            isEarly = false;
            QByteArray where;
            FileCalls::setHook([&, isOver = false](const Call& call) mutable {
                // The kernel flushes the source for these two by itself on some disks.
                const int error = call.function == "ioctl" || call.function == "copy_file_range" ? EXDEV : 0;
                // The source has its hidden name, and its last look is over.
                isOver = isOver || (call.function == "unlinkat" && call.folder == from() && exists(at("a")));
                const int now = count++;
                if (isOver || now > moments || (now < moments && !writesOften)) {
                    return error;
                }
                if (now == moments) {
                    // The file can have a hidden name now.
                    hasClock = FileCalls::waitForALaterTime(root(), writer.path());
                    isEarly = true;
                    where = call.function + ' ' + call.folder + ' ' + call.from;
                }
                writer.write(char('B' + now % 20));
                return error;
            });
            const FileActionResult result = m_actions->actions.wait((*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            QVERIFY(writer.isValid() && hasClock);
            const bool isThere = content(from("a")).startsWith(writer.last());
            const QByteArray lost = "the write is lost at call " + QByteArray::number(moments) + ": " + where + "; "
                + result.reason.toUtf8();
            QVERIFY2(isThere || content(at("a")).startsWith(writer.last()), lost.constData());
        }
        QVERIFY(moments > 30);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveMappedTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_movemapped.moc"
