// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The end of the trash, in the temporary folder of FileTestGuard. FileCalls
// plays the other program that changes the trash during the work. The program
// starts itself with EMPTY_MODE set for the cases that end a process.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>

#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

using List = QByteArrayList;

constexpr int kTimeoutMs = 60000;

QByteArray files()
{
    return trash() + "/files";
}

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

/// The folder that no action may touch.
QByteArray outside()
{
    return root() + "/outside";
}

QByteArray user()
{
    return QByteArray::number(::getuid());
}

/// A trash with files, folders, links and an entry with no info file.
bool fill()
{
    return putTrashed(trash(), "a.txt") && putTrashed(trash(), "caf\xE9\n") && put(files() + "/no info", "text")
        && putFolder(files() + "/folder/inner/deep") && put(files() + "/folder/inner/deep/x", "text")
        && put(files() + "/folder/y", "text") && put(trash() + "/info/folder.trashinfo", "[Trash Info]\nPath=/f\n")
        && putLink(files() + "/folder/inner/link", outside()) && putLink(files() + "/link", outside())
        && putLink(files() + "/dangling", "gone");
}

QByteArrayList mustStay()
{
    return {"folder", "precious"};
}

bool isOutsideUnchanged()
{
    return names(outside()) == mustStay() && content(outside() + "/precious") == "text"
        && content(outside() + "/folder/x") == "text" && modeOf(outside() + "/folder") == mode_t(S_IFDIR | 0500)
        && modeOf(outside() + "/precious") == mode_t(S_IFREG | 0400);
}

/// The child ends at the call with the number `EMPTY_STEP`.
int runChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    if (!putFolder(outside()) || !fill()) {
        return 2;
    }
    const bool isExit = mode == "exit";
    if (isExit) {
        for (int i = 0; i < 2000; ++i) {
            putTrashed(trash(), QByteArray::number(i));
        }
    }
    std::printf("%s\n", root().constData());
    std::fflush(stdout);
    static std::atomic<int> step = 0;
    static std::atomic<bool> isEnding = false;
    static QSemaphore started;
    const int last = qEnvironmentVariableIntValue("EMPTY_STEP");
    FileCalls::setHook([=](const Call& call) {
        const bool changes = call.function == "unlinkat" || call.function == "renameat2" || call.function == "linkat"
            || call.function == "write" || (call.function == "openat" && !call.to.isEmpty());
        if (!changes) {
            return 0;
        }
        const int now = ++step;
        if (isExit && now == 20) {
            started.release();
            FileCalls::waitUntilMainWaits(isEnding);
        } else if (!isExit && now == last) {
            ::_exit(9);
        }
        return mode == "copy" && call.function == "linkat" ? EPERM : 0;
    });
    Actions actions;
    const quint64 id = actions.startEmpty();
    if (isExit) {
        if (!started.tryAcquire(1, kTimeoutMs)) {
            return 4;
        }
        isEnding = true;
        std::exit(0);
    }
    return actions.wait(id).error == FileActionError::NoError ? 0 : 3;
}

/// The ids of entries of the desktop folder, as the model gives them.
QStringList idsOf(const QByteArrayList& names)
{
    return FileCalls::idsIn(desktop(), names);
}

} // namespace

class EmptyTrashTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    FileActionResult empty()
    {
        return m_actions->empty();
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(outside());
        clear(root() + "/usb");
        s_guard->resetDesktop();
        QVERIFY(putFolder(outside() + "/folder") && put(outside() + "/folder/x", "text")
                && put(outside() + "/precious", "text"));
        QVERIFY(::chmod(QByteArray(outside() + "/folder").constData(), 0500) == 0
                && ::chmod(QByteArray(outside() + "/precious").constData(), 0400) == 0);
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        s_guard->setDisks({});
    }

    void cleanupTestCase()
    {
        clear(outside()); // the guard cannot remove a read-only folder
    }

    // ── What goes and what stays ───────────────────────────────────────────

    void entriesGoAndNothingElse()
    {
        QVERIFY(fill());
        QVERIFY(put(trash() + "/directorysizes", "1 2 a") && putFolder(trash() + "/expunged")
                && put(trash() + "/info/orphan.trashinfo", "orphan"));
        QSignalSpy progress(&**m_actions, &FileActions::progress);
        const FileActionResult result = empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.action, FileAction::EmptyTrash);
        QVERIFY(result.failures.isEmpty() && result.fileNames.isEmpty());
        QCOMPARE(names(files()), List());
        // The program that made this one can be about to move its entry.
        QCOMPARE(names(trash() + "/info"), List{"orphan.trashinfo"});
        QCOMPARE(names(trash()), (List{"directorysizes", "expunged", "files", "info"}));
        QVERIFY(isOutsideUnchanged());
        QVERIFY(progress.size() >= 2);
        QCOMPARE(progress.first().at(1).toULongLong(), quint64(0));
        QCOMPARE(progress.last().at(1).toULongLong(), quint64(6));
        QCOMPARE(progress.last().at(2).toULongLong(), quint64(6));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The folder for the info files is not there.
    void entriesWithNoInfoFolderGo()
    {
        QVERIFY(putFolder(files() + "/folder") && put(files() + "/a", "text") && put(files() + "/folder/x", "text"));
        QCOMPARE(empty().error, FileActionError::NoError);
        QCOMPARE(names(files()), List());
        QVERIFY(!exists(trash() + "/info"));
    }

    /// Its info file would have a name that is too long, so it has none.
    void entryWithALongNameGoes()
    {
        QVERIFY(putTrashed(trash(), "a") && put(files() + "/" + QByteArray(250, 'x'), "text"));
        const FileActionResult result = empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

    void noTrashIsNoError()
    {
        QCOMPARE(empty().error, FileActionError::NoError);
        QVERIFY(!exists(trash()));
        QVERIFY(putLink(trash(), outside()));
        QVERIFY(::mkdir(QByteArray(root() + "/files").constData(), 0700) == 0);
        QCOMPARE(empty().error, FileActionError::NoError);
        QVERIFY(isOutsideUnchanged());
        ::rmdir(QByteArray(root() + "/files").constData());
    }

    void linkInPlaceOfFilesIsNotFollowed()
    {
        QVERIFY(putFolder(trash() + "/info") && putLink(files(), outside()));
        QCOMPARE(empty().error, FileActionError::NoError);
        QVERIFY(isOutsideUnchanged());
    }

    void otherDisksAreEmptiedToo()
    {
        const QByteArray top = root() + "/usb";
        const QByteArray away = root() + "/usb/away";
        QVERIFY(putFolder(top + "/.Trash", 01777) && fill());
        QVERIFY(putTrashed(top + "/.Trash/" + user(), "shared") && putTrashed(top + "/.Trash-" + user(), "own")
                && putTrashed(top + "/.Trash-1", "other user") && putTrashed(away + "/.Trash-" + user(), "not mounted")
                && putFolder(top + "/network") && putTrashed(top + "/network/.Trash-" + user(), "network"));
        // The inner one has the longer path, so it comes first.
        FileCalls::setDisks({{top + "/network", 903}, {top, 902}});
        s_guard->setDisks({{QFile::decodeName(top), 902}, {QFile::decodeName(top + "/network"), 903, "cifs"}});
        QCOMPARE(empty().error, FileActionError::NoError);
        QCOMPARE(names(files()), List());
        QCOMPARE(names(top + "/.Trash/" + user() + "/files"), List());
        QCOMPARE(names(top + "/.Trash-" + user() + "/files"), List());
        QCOMPARE(names(top + "/.Trash-1/files"), List{"other user"});
        QCOMPARE(names(away + "/.Trash-" + user() + "/files"), List{"not mounted"});
        QCOMPARE(names(top + "/network/.Trash-" + user() + "/files"), List{"network"});
    }

    void foldersWithNoRightGoToo()
    {
        QVERIFY(putTrashed(trash(), "a") && putFolder(files() + "/top/none") && putFolder(files() + "/top/read"));
        QVERIFY(put(files() + "/top/none/x") && put(files() + "/top/read/x")
                && putLink(files() + "/top/read/link", outside() + "/folder"));
        QVERIFY(::chmod(QByteArray(files() + "/top/none").constData(), 0) == 0
                && ::chmod(QByteArray(files() + "/top/read").constData(), 0555) == 0
                && ::chmod(QByteArray(files() + "/top").constData(), 0555) == 0);
        const FileActionResult result = empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
        QVERIFY(isOutsideUnchanged());
    }

    // ── Another program at the same time ───────────────────────────────────

    /// The folder becomes a link to a folder outside, just before each call that
    /// names it.
    void folderThatBecomesALink_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("open") << QByteArray("openat") << QByteArray("/folder");
        QTest::newRow("rights") << QByteArray("chmod") << QByteArray("/folder");
        QTest::newRow("removal") << QByteArray("unlinkat") << QByteArray("/folder");
        // What is in this one could be removed.
        QTest::newRow("open, target with rights") << QByteArray("openat") << QByteArray();
        QTest::newRow("rights, target with rights") << QByteArray("chmod") << QByteArray();
    }

    void folderThatBecomesALink()
    {
        QFETCH(QByteArray, function);
        QFETCH(QByteArray, target);
        QVERIFY(putFolder(files() + "/top/inner") && put(files() + "/top/inner/x"));
        QVERIFY(::chmod(QByteArray(files() + "/top/inner").constData(), 0500) == 0);
        bool ok = false;
        QByteArray top;
        FileCalls::setHook([&](const Call& call) {
            // The count of the size opens the folder before that.
            if (call.from == "inner" && call.function == "openat" && call.folder.contains("/.phosphor-")) {
                top = call.folder;
            }
            const bool isIt = call.function == "chmod" || call.from == "inner";
            if (!ok && isIt && call.function == function && !top.isEmpty()) {
                // The kernel moves no folder without the write right.
                ::chmod(QByteArray(top + "/inner").constData(), 0700);
                ok = ::rename(QByteArray(top + "/inner").constData(), QByteArray(root() + "/moved").constData()) == 0
                    && putLink(top + "/inner", outside() + target);
            }
            return 0;
        });
        const FileActionResult result = empty();
        QVERIFY(ok);
        QVERIFY(isOutsideUnchanged());
        // The folder that was moved away is not in the trash. What is in it can
        // be gone when the work was in it already.
        QVERIFY(S_ISDIR(modeOf(root() + "/moved")));
        if (function == "openat") {
            QCOMPARE(result.error, FileActionError::NoError);
            QCOMPARE(names(root() + "/moved"), List{"x"});
            QCOMPARE(names(files()), List());
        }
        QCOMPARE(entriesWithNoInfo(trash()), names(files())); // it had none
        clear(root() + "/moved");
    }

    /// A program moves the folder in which the work is. ".." is then a folder
    /// outside of the trash.
    void folderThatMovesAwayStopsTheWork()
    {
        const QByteArray target = root() + "/target";
        clear(target);
        QVERIFY(putFolder(target + "/inner") && put(target + "/precious", "text"));
        ::rmdir(QByteArray(target + "/inner").constData());
        QVERIFY(putTrashed(trash(), "a") && putFolder(files() + "/top/inner/deep")
                && put(trash() + "/info/top.trashinfo", "origin"));
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            // The count of the size goes the same way before that.
            if (!ok && call.function == "openat" && call.from == ".." && call.folder.endsWith("/inner")
                && call.folder.contains("/.phosphor-")) {
                ok = ::rename(call.folder.constData(), QByteArray(target + "/inner").constData()) == 0;
            }
            return 0;
        });
        const FileActionResult result = empty();
        QVERIFY(ok);
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(names(target), (List{"inner", "precious"}));
        QCOMPARE(names(files()), List{"top"});
        QCOMPARE(content(trash() + "/info/top.trashinfo"), QByteArray("origin"));
    }

    void mountInsideStays()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b") && putFolder(files() + "/top/mounted")
                && put(files() + "/top/mounted/precious", "text"));
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            info.stx_mnt_id += path.contains("/mounted") ? 1 : 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("top"));
        QVERIFY2(result.reason.contains(QLatin1String("mounted")), qPrintable(result.reason));
        QCOMPARE(names(files()), List{"top"});
        QCOMPARE(content(files() + "/top/mounted/precious"), QByteArray("text"));
    }

    void entryThatComesDuringTheWorkStays()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b"));
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "unlinkat") {
                ok = putTrashed(trash(), "new", "new");
            }
            return 0;
        });
        QCOMPARE(empty().error, FileActionError::NoError);
        QVERIFY(ok);
        QCOMPARE(names(files()), List{"new"});
        QCOMPARE(names(trash() + "/info"), List{"new.trashinfo"});
    }

    /// The old entry goes and a new one gets its name, directly before the call
    /// that takes the name.
    void entryThatTakesTheNameOfAnOldOneStays()
    {
        QVERIFY(putTrashed(trash(), "a", "old"));
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "renameat2" && call.from == "a") {
                put(trash() + "/new", "new");
                ok = ::rename(QByteArray(trash() + "/new").constData(), QByteArray(files() + "/a").constData()) == 0;
            }
            return 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(ok);
        QVERIFY(!result.failures[0].isInTrash); // the one of the list is gone
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(content(files() + "/a"), QByteArray("new"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
    }

    void entryThatAnotherProgramRemoves()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b"));
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2") {
                clear(files() + "/a");
                clear(trash() + "/info/a.trashinfo");
            }
            return 0;
        });
        QCOMPARE(empty().error, FileActionError::NoError);
        QCOMPARE(names(files()), List());
        QCOMPARE(names(trash() + "/info"), List());
    }

    // ── Together with the other actions ────────────────────────────────────

    /// The same file leaves the trash and comes again, directly before the call
    /// that takes its name.
    void entryThatComesAgainAfterTheCallStays_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("before the info file") << QByteArray("openat");
        QTest::newRow("before the entry") << QByteArray("renameat2");
    }

    void entryThatComesAgainAfterTheCallStays()
    {
        QFETCH(QByteArray, function);
        QVERIFY(put(at("a"), "text"));
        SUCCEEDS((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            const bool isCleaner = QThread::currentThread()->objectName() == QLatin1String("empty-trash");
            if (isCleaner && !isDone && call.function == function && call.from.startsWith("a")) {
                isDone = true;
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        const FileActionResult moved = m_actions->wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        goOn.release();
        QVERIFY(isStarted);
        QCOMPARE(undone.error, FileActionError::NoError);
        QCOMPARE(moved.error, FileActionError::NoError);
        QCOMPARE(m_actions->wait(emptied).error, FileActionError::ChangedSince);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void otherActionsDoNotWait()
    {
        QVERIFY(putTrashed(trash(), "a"));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat") {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult made = m_actions->wait((*m_actions)->makeFolder(QStringLiteral("a")));
        const bool isBeside = !m_actions->hasEnded(emptied);
        goOn.release(1000);
        QVERIFY(isStarted && isBeside);
        QCOMPARE(made.error, FileActionError::NoError);
        SUCCEEDS(emptied);
    }

    /// The undo must not bring back a folder that has lost a part of its files.
    void undoDuringTheRemovalFindsNoEntry()
    {
        QVERIFY(putFolder(at("folder")) && put(at("folder/a")) && put(at("folder/b")));
        SUCCEEDS((*m_actions)->moveToTrash({"folder"}, idsOf({"folder"})));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && (call.from == "a" || call.from == "b")) {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        goOn.release(1000);
        QVERIFY(isStarted);
        QCOMPARE(undone.error, FileActionError::NotInTrash);
        SUCCEEDS(emptied);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(files()), List());
    }

    // ── A stop ─────────────────────────────────────────────────────────────

    void cancelStopsAtTheNextFile_data()
    {
        QTest::addColumn<bool>("isInFolder");
        QTest::newRow("between entries") << false;
        QTest::newRow("in a folder") << true;
    }

    void cancelStopsAtTheNextFile()
    {
        QFETCH(bool, isInFolder);
        for (int i = 0; i < 100; ++i) {
            const QByteArray name = QByteArray::number(i);
            QVERIFY(isInFolder ? putFolder(files() + "/top") || true : putTrashed(trash(), name));
            QVERIFY(!isInFolder || put(files() + "/top/" + name));
        }
        QVERIFY(!isInFolder || (putFolder(trash() + "/info") && put(trash() + "/info/top.trashinfo", "origin")));
        QSemaphore started;
        QSemaphore goOn;
        int removed = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool isFile = isInFolder ? call.folder.contains("/files/") : call.folder == files();
            if (call.function == "unlinkat" && isFile && ++removed == 10) {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        const quint64 id = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        (*m_actions)->cancel(id + 1); // no such call
        (*m_actions)->cancel(id);
        goOn.release();
        QVERIFY(isStarted);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::Canceled);
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(names(isInFolder ? files() + "/top" : files()).size(), 90);
        QCOMPARE(entriesWithNoInfo(trash()), List());
        QCOMPARE(names(trash() + "/info").size(), names(files()).size());
        (*m_actions)->cancel(id); // it has ended
        SUCCEEDS(m_actions->startEmpty());
        QCOMPARE(names(files()), List());
    }

    /// An action before it holds the queue, so empty cannot start.
    void cancelBeforeTheStart()
    {
        QVERIFY(putTrashed(trash(), "a"));
        const quint64 list = m_actions->wait((*m_actions)->listTrash()).id;
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "mkdirat") {
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        const quint64 held = (*m_actions)->makeFolder(QStringLiteral("held"));
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const quint64 id = (*m_actions)->emptyTrash(list);
        (*m_actions)->cancel(id);
        goOn.release();
        SUCCEEDS(held);
        QVERIFY(isStarted);
        QCOMPARE(m_actions->wait(id).error, FileActionError::Canceled);
        QCOMPARE(names(files()), List{"a"});
    }

    void destructorStopsTheWork()
    {
        for (int i = 0; i < 1000; ++i) {
            QVERIFY(putTrashed(trash(), QByteArray::number(i)));
        }
        QSemaphore started;
        std::atomic<bool> isEnding = false;
        std::atomic<int> count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && ++count == 10) {
                started.release();
                FileCalls::waitUntilMainWaits(isEnding);
            }
            return 0;
        });
        m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        isEnding = true;
        m_actions->end();
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY(isStarted);
        const qsizetype left = names(files()).size();
        QVERIFY2(left > 980, qPrintable(QString::number(left)));
        QCOMPARE(entriesWithNoInfo(trash()), List());
    }

    /// Both threads hang in the disk, and the program waits only once. Two waits
    /// always take 1000 ms. A busy machine can be as slow, so there are more tries.
    void destructorWaitsOnceForBothThreads()
    {
        qint64 elapsed = 0;
        for (int i = 0; i < 20 && (i == 0 || elapsed >= 900); ++i) {
            m_actions = std::make_unique<Actions>();
            QVERIFY(putTrashed(trash(), "a" + QByteArray::number(i)));
            QSemaphore started;
            QSemaphore goOn;
            FileCalls::setHook([&](const Call& call) {
                if (call.function == "unlinkat" || call.function == "mkdirat") {
                    started.release();
                    goOn.tryAcquire(1, kTimeoutMs);
                }
                return 0;
            });
            m_actions->startEmpty();
            (*m_actions)->makeFolder(QStringLiteral("a"));
            const bool isStarted = started.tryAcquire(2, kTimeoutMs);
            QElapsedTimer timer;
            timer.start();
            m_actions->end();
            elapsed = timer.elapsed();
            goOn.release(1000);
            FileCalls::end();
            QVERIFY(isStarted);
            QVERIFY2(elapsed >= 400, qPrintable(QString::number(elapsed)));
        }
        QVERIFY2(elapsed < 900, qPrintable(QString::number(elapsed)));
    }

    /// The process ends before each call that changes the disk, one after the
    /// other. No entry may lose its info file.
    void endOfTheProcessKeepsEachOrigin_data()
    {
        QTest::addColumn<QByteArray>("mode");
        QTest::newRow("disk with links") << QByteArray("link");
        QTest::newRow("disk with no links") << QByteArray("copy");
    }

    void endOfTheProcessKeepsEachOrigin()
    {
        QFETCH(QByteArray, mode);
        int step = 1;
        for (; step < 300; ++step) {
            QProcess child;
            const int code = startChild(child, mode, step, QProcess::SeparateChannels);
            const QByteArray folder = child.readAllStandardOutput().trimmed();
            const QByteArray end = "step " + QByteArray::number(step) + ", exit code " + QByteArray::number(code)
                + ", exit status " + QByteArray::number(int(child.exitStatus())) + ", error output:\n"
                + child.readAllStandardError();
            QVERIFY2(folder.startsWith(QByteArray(root() + '/')), end.constData());
            const QByteArray inChild = folder + "/home/.local/share/Trash";
            // One entry of `fill()` and the three links never had one.
            qsizetype without = 0;
            for (const QByteArray& name : entriesWithNoInfo(inChild)) {
                const QByteArray path = inChild + "/files/" + name;
                const bool hadNone =
                    S_ISLNK(modeOf(path)) || names(inChild + "/files").contains("no info") || content(path) == "text";
                QVERIFY2(hadNone, path.constData());
                ++without;
            }
            QVERIFY2(without <= 3, qPrintable(QString::number(step)));
            clear(folder);
            if (code == 0) {
                break;
            }
            QVERIFY2(code == 9, end.constData());
        }
        QVERIFY2(step > 20 && step < 300, qPrintable(QString::number(step)));
    }

    void exitOfTheProgramStopsTheWork()
    {
        QProcess child;
        QCOMPARE(startChild(child, "exit", 0), 0);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        const QByteArray folder = child.readAllStandardOutput().trimmed();
        QVERIFY(folder.startsWith(QByteArray(root() + '/')));
        const QByteArray inChild = folder + "/home/.local/share/Trash";
        QVERIFY(names(inChild + "/files").size() > 1980);
        for (const QByteArray& name : entriesWithNoInfo(inChild)) {
            QVERIFY(S_ISLNK(modeOf(inChild + "/files/" + name)) || name == "no info" || name.startsWith(".phosphor-"));
        }
        clear(folder);
    }

    // ── The disk refuses ───────────────────────────────────────────────────

    void oneFailureDoesNotStopTheOthers()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b") && putFolder(files() + "/top")
                && put(files() + "/top/bad\xFF") && put(trash() + "/info/top.trashinfo", "origin"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "unlinkat" && call.from == "bad\xFF" ? EPERM : 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("top"));
        QVERIFY(result.failures[0].isInTrash);
        QVERIFY(!result.failures[0].isUnsure);
        QCOMPARE(names(files()), List{"top"});
        QCOMPARE(names(trash() + "/info"), List{"top.trashinfo"});
        QCOMPARE(content(trash() + "/info/top.trashinfo"), QByteArray("origin"));
    }

    /// The card must not say that the entry is in the trash when nobody saw it there.
    void failedLookIsNoProof()
    {
        QVERIFY(putTrashed(trash(), "b") && putFolder(files() + "/top") && put(files() + "/top/bad"));
        std::atomic<bool> hasFailed = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.from == "bad") {
                hasFailed = true;
                return EPERM;
            }
            return hasFailed && call.function == "statx" && call.folder == files() ? EIO : 0;
        });
        const FileActionResult result = empty();
        FileCalls::setHook({});
        QVERIFY(hasFailed);
        const auto top = std::ranges::find(result.failures, QByteArray("top"), &FileActionFailure::fileName);
        QVERIFY(top != result.failures.end());
        QVERIFY(!top->isInTrash);
    }

    void badDisks_data()
    {
        QTest::addColumn<QByteArrayList>("functions");
        QTest::addColumn<int>("error");
        QTest::newRow("no links") << List{"linkat"} << EPERM;
        QTest::newRow("no links, and full") << List{"linkat", "write"} << ENOSPC;
        QTest::newRow("no links, and full for a name") << List{"linkat", "openat"} << ENOSPC;
        QTest::newRow("no safe rename") << List{"renameat2"} << EINVAL;
    }

    /// The user empties the trash because the disk is full, so that must work.
    void badDisks()
    {
        QFETCH(QByteArrayList, functions);
        QFETCH(int, error);
        QVERIFY(fill());
        FileCalls::setHook([=](const Call& call) {
            return functions.contains(call.function) && !(call.function == "openat" && call.to.isEmpty()) ? error : 0;
        });
        const FileActionResult result = empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(isOutsideUnchanged());
    }

    /// No call says whether the entry is still the same, or whether it is gone.
    void entryThatCannotBeSeenStays_data()
    {
        QTest::addColumn<int>("good");
        QTest::newRow("before the removal") << 0;
        QTest::newRow("after the removal") << 1;
    }

    void entryThatCannotBeSeenStays()
    {
        QFETCH(int, good);
        QVERIFY(putTrashed(trash(), "a"));
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "statx" && call.folder == files() && call.from.startsWith(".phosphor-")) {
                return ++looks > good ? EIO : 0;
            }
            return good > 0 && call.function == "unlinkat" && call.folder == files() ? EIO : 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
    }

    /// A damaged disk lists a name that it does not find.
    void nameThatIsNotThereIsNoEndlessWork_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }

    void nameThatIsNotThereIsNoEndlessWork()
    {
        QFETCH(bool, isFolder);
        QVERIFY(putTrashed(trash(), "b") && putFolder(files() + "/top"));
        QVERIFY(isFolder ? putFolder(files() + "/top/ghost") : put(files() + "/top/ghost"));
        FileCalls::setHook([isFolder](const Call& call) {
            return call.from == "ghost" && call.function == (isFolder ? "openat" : "unlinkat") ? ENOENT : 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(names(files()), List{"top"});
    }

    void trashThatCannotBeRead_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("error");
        QTest::newRow("open") << QByteArray("openat") << EMFILE;
        QTest::newRow("list") << QByteArray("readdir") << EIO;
    }

    void trashThatCannotBeRead()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, error);
        QVERIFY(putTrashed(trash(), "a"));
        FileCalls::setHook([=](const Call& call) {
            const bool isIt = function == "openat" ? call.from == "files" : call.folder == files();
            return isIt && call.function == function ? error : 0;
        });
        const FileActionResult result = m_actions->wait((*m_actions)->listTrash());
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.count, quint64(0));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, trash());
        QCOMPARE(names(files()), List{"a"});
    }

    /// The name can be taken again, so the entry gets it back only with a safe
    /// rename.
    void failureWithNoSafeRename()
    {
        QVERIFY(putTrashed(trash(), "a"));
        const QByteArray origin = content(trash() + "/info/a.trashinfo");
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2"                                    ? EINVAL
                : call.function == "unlinkat" && !call.from.endsWith(".trashinfo") ? EIO
                                                                                   : 0;
        });
        const FileActionResult result = empty();
        QCOMPARE(result.error, FileActionError::OtherError);
        const QByteArrayList left = names(files());
        QCOMPARE(left.size(), 1);
        QVERIFY(left[0].startsWith(".phosphor-"));
        QVERIFY2(result.reason.contains(QString::fromLatin1(left[0])), qPrintable(result.reason));
        QCOMPARE(names(trash() + "/info"), List{QByteArray(left[0] + ".trashinfo")});
        QCOMPARE(content(trash() + "/info/" + left[0] + ".trashinfo"), origin);
    }

    /// The entry keeps its origin when it cannot go, also on such a disk.
    void failureOnAFullDiskWithNoLinks()
    {
        QVERIFY(putTrashed(trash(), "a"));
        const QByteArray origin = content(trash() + "/info/a.trashinfo");
        FileCalls::setHook([](const Call& call) {
            return call.function == "linkat"                                       ? EPERM
                : call.function == "write"                                         ? ENOSPC
                : call.function == "unlinkat" && !call.from.endsWith(".trashinfo") ? EIO
                                                                                   : 0;
        });
        QCOMPARE(empty().error, FileActionError::OtherError);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        QCOMPARE(content(trash() + "/info/a.trashinfo"), origin);
    }

    // ── Size ───────────────────────────────────────────────────────────────

    void manyEntries()
    {
        constexpr int count = 20000;
        for (int i = 0; i < count; ++i) {
            QVERIFY(putTrashed(trash(), QByteArray::number(i), {}));
        }
        QSignalSpy progress(&**m_actions, &FileActions::progress);
        QElapsedTimer timer;
        timer.start();
        const FileActionResult result = empty();
        const qint64 elapsed = timer.elapsed();
        qInfo("%d entries: %lld ms, %lld signals", count, elapsed, qint64(progress.size()));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(progress.size() <= elapsed / 100 + 3);
        QCOMPARE(progress.last().at(1).toInt(), count);
    }

    /// The limit of the descriptors is far below the depth of the tree. The path
    /// is longer than PATH_MAX where that is possible. AppArmor, which confines
    /// the containers of Docker on some systems, refuses a path that does not
    /// fit into 8192 bytes, also for a call that takes a descriptor.
    void deepTree()
    {
        constexpr int depth = 5000;
        constexpr int leastDepth = 1000;
        // Longer than the private name that empty gives it. Else a tree at the
        // limit gets paths over the limit then.
        const QByteArray top = files() + '/' + QByteArray(100, 't');
        QVERIFY(putTrashed(trash(), "a") && putFolder(top));
        int folder = ::open(top.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        QVERIFY2(folder >= 0, qPrintable(qt_error_string(errno)));
        int levels = 0;
        int error = 0;
        const char* call = "";
        while (levels < depth) {
            call = "openat() of a file";
            const int file = ::openat(folder, "file", O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
            if (file < 0) {
                error = errno;
                break;
            }
            ::close(file);
            call = "mkdirat()";
            if (::mkdirat(folder, "d", 0700) != 0) {
                error = errno;
                break;
            }
            call = "openat() of a folder";
            const int next = ::openat(folder, "d", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (next < 0) {
                error = errno;
                break;
            }
            ::close(folder);
            folder = next;
            ++levels;
        }
        ::close(folder);
        if (error != 0) {
            const QString what = QStringLiteral("%1 fails at level %2 of %3: errno %4, %5")
                                     .arg(QLatin1String(call), QString::number(levels), QString::number(depth),
                                          QString::number(error), qt_error_string(error));
            QVERIFY2(error == ENAMETOOLONG && levels >= leastDepth, qPrintable(what));
            qInfo("%s", qPrintable(what));
        }
        rlimit before{};
        QVERIFY(::getrlimit(RLIMIT_NOFILE, &before) == 0);
        const rlimit small{64, before.rlim_max};
        QVERIFY(::setrlimit(RLIMIT_NOFILE, &small) == 0);
        QElapsedTimer timer;
        timer.start();
        const FileActionResult result = empty();
        qInfo("%d levels: %lld ms", levels, timer.elapsed());
        QVERIFY(::setrlimit(RLIMIT_NOFILE, &before) == 0);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
    }

private:
    static int startChild(QProcess& child, const QByteArray& mode, int step,
                          QProcess::ProcessChannelMode channels = QProcess::ForwardedErrorChannel)
    {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EMPTY_MODE"), QString::fromLatin1(mode));
        environment.insert(QStringLiteral("EMPTY_STEP"), QString::number(step));
        environment.insert(QStringLiteral("TMPDIR"), QFile::decodeName(root()));
        child.setProcessChannelMode(channels);
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        return child.waitForFinished(kTimeoutMs) ? child.exitCode() : -1;
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EMPTY_MODE"); !mode.isEmpty()) {
        return runChild(mode, argc, argv);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    EmptyTrashTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_emptytrash.moc"
