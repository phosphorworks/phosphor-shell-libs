// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The size that listTrash() tells for the question to the user. It is the size of
// all files, or there is none.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QTest>
#include <QThread>

#include <atomic>
#include <cerrno>
#include <limits>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;
using List = QByteArrayList;

namespace {

const FileTestGuard* s_guard = nullptr;
constexpr int kTimeoutMs = 60000;
/// The library counts for 2 s.
constexpr int kTooLongMs = 2100;

QByteArray files(const QByteArray& name = {})
{
    return trash() + "/files" + (name.isEmpty() ? "" : "/") + name;
}

bool isCleaner()
{
    return QThread::currentThread()->objectName() == QLatin1String("empty-trash");
}

/// "top" has 6 bytes in three folders, and "file" has 4.
bool fill()
{
    return putTrashed(trash(), "file", "1234") && putFolder(files("top/in/deep")) && putFolder(files("top/next"))
        && put(files("top/x"), "1") && put(files("top/in/deep/y"), "22") && put(files("top/next/z"), "333")
        && put(trash() + "/info/top.trashinfo", "[Trash Info]\nPath=/old/top\n");
}

/// Waits in the call where the count finds "deep".
struct Hold
{
    QSemaphore reached;
    QSemaphore goOn;
    /// The calls of the cleaner after that.
    std::atomic<int> after = 0;

    Hold()
    {
        FileCalls::setHook([this, isHeld = false](const Call& call) mutable {
            if (isHeld) {
                after += isCleaner() && call.function != "close" ? 1 : 0;
            } else if (isCleaner() && call.function == "statx" && call.from == "deep") {
                isHeld = true;
                reached.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
    }
};

} // namespace

class TrashSizeTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    FileActionResult list()
    {
        return m_actions->wait((*m_actions)->listTrash());
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(root() + "/usb");
        clear(root() + "/outside");
        s_guard->resetDesktop();
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        s_guard->setDisks({});
    }

    void emptyTrashHasTheSizeZero()
    {
        const FileActionResult result = list();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(0));
        QVERIFY(result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    void sizeOfEachFileInEachFolder()
    {
        QVERIFY(fill());
        // A hidden name of the library counts as each other one.
        QVERIFY(put(files("top/in/.phosphor-0123456789abcdef"), "55555") && put(files("top/empty")));
        QVERIFY(put(files("no info"), "7777777"));
        const FileActionResult result = list();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(3));
        QVERIFY(result.isSizeKnown);
        QCOMPARE(result.size, quint64(10 + 5 + 7));
        // The count changes nothing.
        const FileActionResult again = list();
        QVERIFY(again.isSizeKnown);
        QCOMPARE(again.size, result.size);
        SUCCEEDS((*m_actions)->emptyTrash(again.id));
        QCOMPARE(names(files()), List());
    }

    void sizeOfEachDisk()
    {
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QVERIFY(fill() && putTrashed(own, "b", "55555"));
        FileCalls::setDisks({{root() + "/usb", 902}});
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        const FileActionResult result = list();
        QCOMPARE(result.count, quint64(3));
        QVERIFY(result.isSizeKnown);
        QCOMPARE(result.size, quint64(15));
    }

    /// A link goes alone, and so does a pipe.
    void linksAreNotFollowed()
    {
        QVERIFY(fill() && putFolder(root() + "/outside") && put(root() + "/outside/large", QByteArray(5000, 'x')));
        QVERIFY(putLink(files("to a file"), root() + "/outside/large")
                && putLink(files("to a folder"), root() + "/outside")
                && putLink(files("top/to a file"), root() + "/outside/large")
                && putLink(files("top/to a folder"), root() + "/outside") && putLink(files("top/to itself"), ".."));
        QVERIFY(::mkfifo(files("top/pipe").constData(), 0600) == 0);
        const FileActionResult result = list();
        QCOMPARE(result.count, quint64(4));
        QVERIFY(result.isSizeKnown);
        QCOMPARE(result.size, quint64(10));
    }

    /// The text of such a file stays on the disk while another name is there.
    void noSizeForAFileWithTwoNames_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("other");
        QTest::newRow("both in the trash") << files("file") << files("top/second name");
        QTest::newRow("an entry") << files("file") << QByteArray(root() + "/second name");
        QTest::newRow("in an entry") << files("top/in/deep/y") << QByteArray(root() + "/second name");
    }

    void noSizeForAFileWithTwoNames()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const QByteArray, other);
        QVERIFY(fill() && ::link(name.constData(), other.constData()) == 0);
        const FileActionResult result = list();
        ::unlink(other.constData());
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        QVERIFY(list().isSizeKnown);
    }

    void noSizeWhenAPartIsMissing_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<int>("error");
        QTest::newRow("folder cannot be opened") << QByteArray("openat") << QByteArray("deep") << EACCES;
        QTest::newRow("entry cannot be opened") << QByteArray("openat") << QByteArray("top") << EACCES;
        QTest::newRow("file cannot be read") << QByteArray("statx") << QByteArray("y") << EIO;
        QTest::newRow("file is gone") << QByteArray("statx") << QByteArray("z") << ENOENT;
        QTest::newRow("folder is gone") << QByteArray("openat") << QByteArray("deep") << ENOENT;
        QTest::newRow("no way up") << QByteArray("openat") << QByteArray("..") << EIO;
        QTest::newRow("folder cannot be read") << QByteArray("statx") << QByteArray("deep") << EIO;
        QTest::newRow("no list") << QByteArray("openat") << QByteArray("deep/.") << EMFILE;
        QTest::newRow("list ends too early") << QByteArray("readdir") << QByteArray("deep/") << EIO;
    }

    void noSizeWhenAPartIsMissing()
    {
        QFETCH(const QByteArray, function);
        QFETCH(const QByteArray, name);
        QFETCH(const int, error);
        QVERIFY(fill());
        std::atomic<int> count = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool fits = isCleaner() && call.function == function
                && (name.contains('/') ? QByteArray(call.folder + '/' + call.from).endsWith(QByteArray('/' + name))
                                       : call.from == name);
            count += fits ? 1 : 0;
            return fits ? error : 0;
        });
        const FileActionResult result = list();
        FileCalls::reset();
        QVERIFY(count > 0);
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        // The list still works.
        SUCCEEDS((*m_actions)->emptyTrash(result.id));
        QCOMPARE(names(files()), List());
    }

    /// The entry changes between the list and the count.
    void noSizeForAnotherEntry_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("file") << QByteArray("file");
        QTest::newRow("folder") << QByteArray("top");
    }

    void noSizeForAnotherEntry()
    {
        QFETCH(const QByteArray, name);
        QVERIFY(fill());
        FileCalls::setHook([&name, looks = 0](const Call& call) mutable {
            if (isCleaner() && call.function == "statx" && call.from == name && ++looks == 2) {
                ::rename(files(name).constData(), QByteArray(root() + "/outside").constData());
                put(files(name), "new");
            }
            return 0;
        });
        const FileActionResult result = list();
        FileCalls::reset();
        QCOMPARE(content(files(name)), QByteArray("new"));
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    /// Another program takes a folder out while the count is in it. ".." is then
    /// another folder with other files.
    void noSizeWhenAFolderMovesAway_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("before it is opened") << QByteArray("openat");
        QTest::newRow("in it") << QByteArray("statx");
        QTest::newRow("before it is opened, with a link to it") << QByteArray("link");
    }

    void noSizeWhenAFolderMovesAway()
    {
        QFETCH(const QByteArray, function);
        // Only one folder in each, so only the way up can show the move.
        QVERIFY(putFolder(files("top/in/deep")) && put(files("top/in/deep/y"), "22") && putFolder(root() + "/outside"));
        bool isMoved = false;
        FileCalls::setHook([&](const Call& call) {
            const bool fits = function == "statx" ? call.function == "statx" && call.from == "y"
                                                  : call.function == "openat" && call.from == "deep";
            if (isCleaner() && fits && !isMoved) {
                // With the link, the folder has the right id and the right way up.
                const QByteArray to = function == "link" ? files("top/in/deep 2") : root() + "/outside/deep";
                isMoved = ::rename(files("top/in/deep").constData(), to.constData()) == 0;
                if (function == "openat") {
                    putFolder(files("top/in/deep")); // a new one has the name
                } else if (function == "link") {
                    putLink(files("top/in/deep"), "deep 2");
                }
            }
            return 0;
        });
        const FileActionResult result = list();
        FileCalls::reset();
        QVERIFY(isMoved);
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    void noSizeWithAnotherMount_data()
    {
        QTest::addColumn<QByteArray>("top");
        QTest::newRow("in an entry") << QByteArray("top/in/deep");
        QTest::newRow("an entry") << QByteArray("top");
        QTest::newRow("a file") << QByteArray("top/x");
        QTest::newRow("an entry that is a file") << QByteArray("file");
    }

    void noSizeWithAnotherMount()
    {
        QFETCH(const QByteArray, top);
        QVERIFY(fill());
        std::atomic<bool> isEntered = false;
        FileCalls::setDisks({{files(top), 77}});
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.folder.startsWith(files(top))) {
                isEntered = true;
            }
            return 0;
        });
        const FileActionResult result = list();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        QVERIFY(!isEntered);
    }

    /// The count does not mount a disk that the kernel mounts only on demand.
    void noSizeWithADiskOnDemand()
    {
        QVERIFY(fill());
        std::atomic<bool> canMount = false;
        FileCalls::setStat([path = files("top/in/deep")](const QByteArray& seen, struct statx& info) {
            if (seen == path) {
                info.stx_attributes |= STATX_ATTR_AUTOMOUNT;
            }
        });
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.from == "deep"
                && (call.function == "openat" || (call.function == "statx" && (call.flags & AT_NO_AUTOMOUNT) == 0))) {
                canMount = true;
            }
            return 0;
        });
        const FileActionResult result = list();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QVERIFY(!canMount);
    }

    /// Each such trash can have files, but the list has none of them.
    void noSizeWhenATrashDoesNotOpen_data()
    {
        QTest::addColumn<QByteArray>("locked");
        QTest::addColumn<bool>("isTold");
        QTest::addColumn<bool>("isSizeKnown");
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QTest::newRow("home") << trash() << true << false;
        QTest::newRow("folder of the home trash") << trash().first(trash().lastIndexOf('/')) << true << false;
        QTest::newRow("another disk") << own << false << false;
        QTest::newRow("link in its place") << QByteArray() << false << false;
        // Nobody but another user can have a trash there, such as in /boot.
        QTest::newRow("disk that the user may not enter") << root() + "/usb" << false << true;
    }

    void noSizeWhenATrashDoesNotOpen()
    {
        QFETCH(const QByteArray, locked);
        QFETCH(const bool, isTold);
        QFETCH(const bool, isSizeKnown);
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QVERIFY(fill());
        if (locked.isEmpty()) {
            QVERIFY(putFolder(root() + "/usb") && putFolder(root() + "/outside") && putLink(own, root() + "/outside"));
        } else {
            QVERIFY(putTrashed(own, "b", "55555"));
        }
        FileCalls::setDisks({{root() + "/usb", 902}});
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        // As a folder with no rights, also for root.
        FileCalls::setHook([&locked](const Call& call) {
            return isCleaner() && !locked.isEmpty() && call.folder == locked && call.function != "close" ? EACCES : 0;
        });
        const FileActionResult result = list();
        FileCalls::setHook({});
        QCOMPARE(result.isSizeKnown, isSizeKnown);
        QCOMPARE(result.size, quint64(isSizeKnown ? 10 : 0));
        QCOMPARE(result.count, quint64(isTold ? 1 : 2));
        QCOMPARE(result.failures.size(), isTold ? 1 : 0);
        if (isTold) {
            QCOMPARE(result.failures[0].fileName, trash());
            QCOMPARE(result.failures[0].error, FileActionError::NoPermission);
        }
        // Only what is in the list goes.
        SUCCEEDS((*m_actions)->emptyTrash(result.id));
        QCOMPARE(names(files()), isTold ? List({"file", "top"}) : List());
        QCOMPARE(names(own + "/files"), isTold || locked.isEmpty() ? List() : List{"b"});
    }

    /// Without the list of the disks, a trash on another disk can be missing.
    void noSizeWithNoListOfTheDisks()
    {
        QVERIFY(fill() && QFile::remove(QFile::decodeName(root() + "/mountinfo")));
        const FileActionResult result = list();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    /// The top of a mount can be a file, such as in a container.
    void sizeBesideAMountOnAFile()
    {
        QVERIFY(fill() && put(root() + "/usb", "text"));
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        const FileActionResult result = list();
        QCOMPARE(result.failures.size(), 0);
        QVERIFY(result.isSizeKnown);
        QCOMPARE(result.size, quint64(10));
    }

    /// The other trash has a size, but it is not that of all.
    void noSizeWhenATrashCannotBeRead()
    {
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QVERIFY(fill() && putTrashed(own, "b", "55555"));
        FileCalls::setDisks({{root() + "/usb", 902}});
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        FileCalls::setHook([](const Call& call) {
            return isCleaner() && call.function == "statx" && call.from == "b" ? EIO : 0;
        });
        const FileActionResult result = list();
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    /// Such as from a disk with damaged data.
    void noSizeWhenTheSumIsTooLarge()
    {
        QVERIFY(fill());
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path.endsWith("/x") || path.endsWith("/z")) {
                info.stx_size = std::numeric_limits<quint64>::max() / 2 + 1;
            }
        });
        const FileActionResult result = list();
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
    }

    void noSizeAfterTwoSeconds()
    {
        QVERIFY(fill());
        std::atomic<int> after = 0;
        FileCalls::setHook([&after, isLate = false](const Call& call) mutable {
            if (isLate) {
                after += isCleaner() && call.function != "close" ? 1 : 0;
            } else if (isCleaner() && call.function == "statx" && call.from == "deep") {
                isLate = true;
                QThread::msleep(kTooLongMs);
            }
            return 0;
        });
        const FileActionResult result = list();
        FileCalls::reset();
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.count, quint64(2));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        QCOMPARE(after, 0);
        SUCCEEDS((*m_actions)->emptyTrash(result.id));
        QCOMPARE(names(files()), List());
    }

    void cancelStopsTheCount()
    {
        QVERIFY(fill());
        Hold hold;
        const quint64 id = (*m_actions)->listTrash();
        const bool isReached = hold.reached.tryAcquire(1, kTimeoutMs);
        (*m_actions)->cancel(id);
        hold.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(result.count, quint64(0));
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        QCOMPARE(hold.after, 0);
        FAILS((*m_actions)->emptyTrash(id), UnknownList);
        QCOMPARE(names(files()), (List{"file", "top"}));
    }

    void countStopsBetweenEmptyFolders_data()
    {
        QTest::addColumn<bool>("isCanceled");
        QTest::newRow("cancel") << true;
        QTest::newRow("too long") << false;
    }

    /// A folder with nothing in it has no name that could ask for the stop.
    void countStopsBetweenEmptyFolders()
    {
        QFETCH(const bool, isCanceled);
        for (const char* const name : {"top/empty 1", "top/empty 2", "top/empty 3"}) {
            QVERIFY(putFolder(files(name)));
        }
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<int> opened = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "openat" && call.from.startsWith("empty ") && ++opened == 1) {
                reached.release();
                if (isCanceled) {
                    goOn.tryAcquire(1, kTimeoutMs);
                } else {
                    QThread::msleep(kTooLongMs);
                }
            }
            return 0;
        });
        const quint64 id = (*m_actions)->listTrash();
        const bool isReached = reached.tryAcquire(1, kTimeoutMs);
        if (isCanceled) {
            (*m_actions)->cancel(id);
        }
        goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->wait(id);
        FileCalls::reset();
        QCOMPARE(result.error, isCanceled ? FileActionError::Canceled : FileActionError::NoError);
        QVERIFY(!result.isSizeKnown);
        QCOMPARE(result.size, quint64(0));
        QCOMPARE(opened, 1);
    }

    /// The stop comes in the look at one entry, so there is no look at the next one.
    void cancelStopsBetweenTwoFiles()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b") && putTrashed(trash(), "c"));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<int> after = 0;
        FileCalls::setHook([&, seen = List(), isHeld = false](const Call& call) mutable {
            if (!isCleaner() || call.function != "statx" || call.folder != files()) {
                return 0;
            }
            if (isHeld) {
                ++after;
            } else if (seen.contains(call.from)) { // the list had the first look
                isHeld = true;
                reached.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            seen.append(call.from);
            return 0;
        });
        const quint64 id = (*m_actions)->listTrash();
        const bool isReached = reached.tryAcquire(1, kTimeoutMs);
        (*m_actions)->cancel(id);
        goOn.release();
        QVERIFY(isReached);
        QCOMPARE(m_actions->wait(id).error, FileActionError::Canceled);
        QCOMPARE(after, 0);
    }

    void endOfTheObjectStopsTheCount()
    {
        QVERIFY(fill());
        Hold hold;
        (*m_actions)->listTrash();
        const bool isReached = hold.reached.tryAcquire(1, kTimeoutMs);
        QElapsedTimer timer;
        timer.start();
        m_actions->end(); // it leaves the thread alone after its time
        const qint64 waited = timer.elapsed();
        hold.goOn.release();
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY(isReached);
        QCOMPARE(hold.after, 0);
        QVERIFY2(waited < 30000, qPrintable(QString::number(waited)));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashSizeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashsize.moc"
