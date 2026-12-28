// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What emptyTrash() does while other programs change the trash, on a disk that
// is full, and when it stops. The result must tell each loss.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QSemaphore>
#include <QTest>
#include <QThread>

#include <atomic>
#include <cerrno>
#include <functional>
#include <memory>

#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;
using List = QByteArrayList;

namespace {

const FileTestGuard* s_guard = nullptr;
constexpr int kTimeoutMs = 60000;
const QByteArray kNewInfo = "[Trash Info]\nPath=/right/place\n";

QByteArray files()
{
    return trash() + "/files";
}

QByteArray info()
{
    return trash() + "/info";
}

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

bool move(const QByteArray& from, const QByteArray& to)
{
    return ::rename(from.constData(), to.constData()) == 0;
}

bool isCleaner()
{
    return QThread::currentThread()->objectName() == QLatin1String("empty-trash");
}

bool isPrivate(const QByteArray& name)
{
    return name.startsWith(".phosphor-");
}

/// A call that takes space on the disk.
bool needsSpace(const Call& call)
{
    return call.function == "linkat" || call.function == "renameat2" || call.function == "renameat"
        || (call.function == "openat" && !call.to.isEmpty());
}

/// A folder in the trash with its info file.
bool putFull(const QByteArray& name, int count)
{
    putFolder(info()); // it can be there
    bool ok = putFolder(files() + '/' + name)
        && put(info() + '/' + name + ".trashinfo", "[Trash Info]\nPath=/old/" + name + '\n');
    for (int i = 0; i < count; ++i) {
        ok = ok && put(files() + '/' + name + '/' + QByteArray::number(i), "text");
    }
    return ok;
}

} // namespace

class EmptyRacesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    /// Empties, and cancels when ten files of a folder are gone.
    FileActionResult emptyAndCancel(const std::function<void()>& during = {})
    {
        QSemaphore started;
        QSemaphore goOn;
        std::atomic<int> count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "unlinkat" && call.folder.contains("/files/") && ++count == 11) {
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        const quint64 id = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        if (during) {
            during();
        }
        (*m_actions)->cancel(id);
        goOn.release();
        FileActionResult result = m_actions->wait(id);
        FileCalls::reset();
        if (!isStarted) {
            result.reason = QStringLiteral("the work did not begin");
            result.error = FileActionError::OtherError;
        }
        return result;
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(root() + "/moved");
        clear(root() + "/usb");
        s_guard->resetDesktop();
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        s_guard->setDisks({});
    }

    // ── The list ───────────────────────────────────────────────────────────

    void listTellsTheCountOfEachTrash()
    {
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QVERIFY(putTrashed(trash(), "a") && put(files() + "/no info") && put(info() + "/orphan.trashinfo")
                && putTrashed(own, "b") && putTrashed(own, "a"));
        FileCalls::setDisks({{root() + "/usb", 902}});
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        const FileActionResult list = m_actions->wait((*m_actions)->listTrash());
        QCOMPARE(list.error, FileActionError::NoError);
        QCOMPARE(list.action, FileAction::ListTrash);
        QCOMPARE(list.count, quint64(4));
        QCOMPARE(names(files()), (List{"a", "no info"}));
        QVERIFY(!(*m_actions)->canUndo());
        SUCCEEDS((*m_actions)->emptyTrash(list.id));
        QCOMPARE(names(files()), List());
        QCOMPARE(names(own + "/files"), List());
        QCOMPARE(names(info()), List{"orphan.trashinfo"});
    }

    /// The user reads the question, and in that time one entry goes and another
    /// one comes. The number is the same.
    void whatCameAfterTheListStays()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), "b") && put(at("own"), "text"));
        const FileActionResult list = m_actions->wait((*m_actions)->listTrash());
        QCOMPARE(list.count, quint64(2));
        clear(files() + "/b");
        clear(info() + "/b.trashinfo");
        QVERIFY(putTrashed(trash(), "new"));
        SUCCEEDS((*m_actions)->moveToTrash({"own"}));
        SUCCEEDS((*m_actions)->emptyTrash(list.id));
        QCOMPARE(names(files()), (List{"new", "own"}));
        QCOMPARE(names(info()), (List{"new.trashinfo", "own.trashinfo"}));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(content(at("own")), QByteArray("text"));
    }

    void onlyTheNewestListCountsOnce_data()
    {
        QTest::addColumn<QByteArray>("fault");
        for (const char* const fault : {"zero", "never made", "id of another action", "replaced", "used", "canceled"}) {
            QTest::newRow(fault) << QByteArray(fault);
        }
    }

    void onlyTheNewestListCountsOnce()
    {
        QFETCH(QByteArray, fault);
        QVERIFY(putTrashed(trash(), "a"));
        quint64 id = 0;
        if (fault == "never made") {
            id = m_actions->wait((*m_actions)->listTrash()).id + 5;
        } else if (fault == "id of another action") {
            id = m_actions->wait((*m_actions)->makeFolder(QStringLiteral("folder"))).id;
        } else if (fault == "replaced") {
            id = m_actions->wait((*m_actions)->listTrash()).id;
            QCOMPARE(m_actions->wait((*m_actions)->listTrash()).count, quint64(1));
        } else if (fault == "used") {
            id = m_actions->wait((*m_actions)->listTrash()).id;
            SUCCEEDS((*m_actions)->emptyTrash(id));
            QVERIFY(putTrashed(trash(), "a"));
        } else if (fault == "canceled") {
            // An action before it holds the queue, so the list cannot start.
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
            id = (*m_actions)->listTrash();
            (*m_actions)->cancel(id);
            goOn.release();
            const FileActionError error = m_actions->wait(id).error;
            SUCCEEDS(held);
            FileCalls::reset();
            QVERIFY(isStarted);
            QCOMPARE(error, FileActionError::Canceled);
        }
        FAILS((*m_actions)->emptyTrash(id), UnknownList);
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

    /// Each object of the process has a list of its own.
    void listOfAnotherObjectDoesNotCount()
    {
        const Actions other;
        QVERIFY(putTrashed(trash(), "a"));
        const quint64 shown = m_actions->wait((*m_actions)->listTrash()).id;
        QVERIFY(putTrashed(trash(), "later"));
        const quint64 own = other.wait(other->listTrash()).id;
        QVERIFY(own != shown);
        QCOMPARE(other.wait(other->emptyTrash(shown)).error, FileActionError::UnknownList);
        QCOMPARE(names(files()), (List{"a", "later"}));
        SUCCEEDS((*m_actions)->emptyTrash(shown));
        QCOMPARE(names(files()), List{"later"});
    }

    /// The disk can be unmounted while the user reads the question.
    void listKeepsNoFolderOpen()
    {
        QVERIFY(putTrashed(trash(), "a"));
        const auto openTrashFolders = [] {
            int count = 0;
            for (const QByteArray& number : descriptors()) {
                count += linkText("/proc/self/fd/" + number).startsWith(trash()) ? 1 : 0;
            }
            return count;
        };
        const quint64 id = m_actions->wait((*m_actions)->listTrash()).id;
        QCOMPARE(openTrashFolders(), 0);
        SUCCEEDS((*m_actions)->emptyTrash(id));
        QCOMPARE(names(files()), List());
    }

    // ── An entry with the same name ────────────────────────────────────────

    /// Another program brings the entry back, the user works on it, and it goes
    /// to the trash again. It is the same file with the same name.
    void sameFileThatComesAgainStays_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("during the question") << QByteArray();
        QTest::newRow("before the link") << QByteArray("linkat");
        QTest::newRow("before the private name") << QByteArray("renameat2");
    }

    void sameFileThatComesAgainStays()
    {
        QFETCH(QByteArray, function);
        QVERIFY(putTrashed(trash(), "a", "old"));
        bool ok = false;
        const auto comeAgain = [&ok] {
            ok = move(files() + "/a", at("a")) && put(info() + "/new", kNewInfo);
            clear(info() + "/a.trashinfo");
            ok = ok && put(at("a"), "new work") && move(info() + "/new", info() + "/a.trashinfo")
                && move(at("a"), files() + "/a");
        };
        const quint64 list = m_actions->wait((*m_actions)->listTrash()).id;
        std::atomic<int> moves = 0;
        if (function.isEmpty()) {
            comeAgain();
            FileCalls::setHook([&moves](const Call& call) {
                moves += call.function == "renameat2" ? 1 : 0;
                return 0;
            });
        } else {
            FileCalls::setHook([&](const Call& call) {
                if (!ok && call.function == function && call.from.startsWith("a")) {
                    comeAgain();
                }
                return 0;
            });
        }
        const FileActionResult result = m_actions->wait((*m_actions)->emptyTrash(list));
        QVERIFY(ok);
        QCOMPARE(moves.load(), 0); // what is known to be new keeps its name all the time
        QCOMPARE(names(files()), List{"a"});
        QCOMPARE(content(files() + "/a"), QByteArray("new work"));
        QCOMPARE(names(info()), List{"a.trashinfo"});
        QCOMPARE(content(info() + "/a.trashinfo"), kNewInfo);
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(!result.failures[0].isPartial);
    }

    void entryThatGotAnInfoFileStays()
    {
        QVERIFY(putFolder(files()) && putFolder(info()) && put(files() + "/a", "text"));
        const quint64 list = m_actions->wait((*m_actions)->listTrash()).id;
        QVERIFY(put(info() + "/a.trashinfo", kNewInfo));
        FAILS((*m_actions)->emptyTrash(list), ChangedSince);
        QCOMPARE(content(files() + "/a"), QByteArray("text"));
        QCOMPARE(content(info() + "/a.trashinfo"), kNewInfo);
    }

    /// Another program empties the trash and puts another "a" there, between two
    /// calls. The info file of that one must stay.
    void originOfANewEntryStays()
    {
        QVERIFY(putTrashed(trash(), "a", "old"));
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "renameat2" && call.from == "a") {
                ok = put(trash() + "/new", "new") && put(info() + "/new", kNewInfo)
                    && move(info() + "/new", info() + "/a.trashinfo") && move(trash() + "/new", files() + "/a");
            }
            return 0;
        });
        QCOMPARE(m_actions->empty().error, FileActionError::ChangedSince);
        QVERIFY(ok);
        QCOMPARE(content(files() + "/a"), QByteArray("new"));
        QCOMPARE(names(info()), List{"a.trashinfo"});
        QCOMPARE(content(info() + "/a.trashinfo"), kNewInfo);
    }

    /// The name is free, and another program makes an info file for it just
    /// before the old one goes.
    void infoFileOfTheNextEntryStays()
    {
        QVERIFY(putTrashed(trash(), "a", "old"));
        bool hasName = false;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            hasName = hasName || (call.function == "renameat2" && call.from == "a");
            // The first look checks the entry, and the second one is that of
            // the removal.
            if (hasName && call.function == "statx" && call.from == "a.trashinfo" && ++looks == 2) {
                put(info() + "/new", kNewInfo);
                move(info() + "/new", info() + "/a.trashinfo");
            }
            return 0;
        });
        QCOMPARE(m_actions->empty().error, FileActionError::NoError);
        QCOMPARE(looks, 2);
        QCOMPARE(names(files()), List());
        QCOMPARE(content(info() + "/a.trashinfo"), kNewInfo);
    }

    /// The old entry has no info file. The user moves another "a" to the trash
    /// just when the name gets free.
    void moveBesideAnEntryWithNoInfoKeepsItsOrigin()
    {
        QVERIFY(putFolder(files()) && putFolder(info()) && put(files() + "/a", "old") && put(at("a"), "new"));
        QSemaphore isReserved;
        QSemaphore isFree;
        QSemaphore isIn;
        QSemaphore started;
        std::atomic<bool> hasLooked = false;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "renameat2" && call.from == "a") {
                started.release();
                isReserved.tryAcquire(1, kTimeoutMs);
            } else if (isCleaner() && call.function == "statx" && isPrivate(call.from) && !hasLooked.exchange(true)) {
                isFree.release();
                isIn.tryAcquire(1, kTimeoutMs);
            } else if (!isCleaner() && call.function == "renameat2" && call.folder == desktop()) {
                isReserved.release();
                isFree.tryAcquire(1, kTimeoutMs);
            } else if (!isCleaner() && call.function == "statx" && call.folder == files()) {
                isIn.release();
            }
            return 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult moved = m_actions->wait((*m_actions)->moveToTrash({"a"}));
        const FileActionResult result = m_actions->wait(emptied);
        QVERIFY(isStarted);
        QCOMPARE(moved.error, FileActionError::NoError);
        QCOMPARE(content(files() + "/a"), QByteArray("new"));
        QVERIFY(content(info() + "/a.trashinfo").contains(at("a")));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        const List left = names(files());
        QCOMPARE(left.size(), 2);
        QVERIFY2(result.reason.contains(QString::fromLatin1(left[0])), qPrintable(result.reason));
    }

    // ── Entries and trashes that move away ─────────────────────────────────

    /// Another program moves the entry out while its files go.
    void entryThatMovesOutIsTold_data()
    {
        QTest::addColumn<int>("files");
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("first file") << 1 << QByteArray("/moved");
        QTest::newRow("second file") << 2 << QByteArray("/moved");
        QTest::newRow("empty folder") << 3 << QByteArray("/moved");
        QTest::newRow("empty folder, in the trash") << 3 << QByteArray();
    }

    void entryThatMovesOutIsTold()
    {
        QFETCH(int, files);
        QFETCH(QByteArray, target);
        QVERIFY(putFull("top", 2));
        const QByteArray to = target.isEmpty() ? QByteArray(trash() + "/files/other") : QByteArray(root() + target);
        bool ok = false;
        int count = 0;
        QByteArray path;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.folder.contains("/files/.phosphor-")) {
                path = call.folder;
                ++count;
            }
            // The third removal is that of the folder itself.
            const bool isLast = call.function == "unlinkat" && count == 2 && isPrivate(call.from);
            if (!ok && !path.isEmpty() && (isLast || (files < 3 && count == files))) {
                ok = move(path, to);
            }
            return 0;
        });
        const FileActionResult result = m_actions->empty();
        QVERIFY(ok && exists(to));
        QCOMPARE(names(to), List());
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("top"));
        QVERIFY(result.failures[0].isPartial);
    }

    /// Another program renames the trash to keep it.
    void trashThatMovesAwayStops_data()
    {
        QTest::addColumn<bool>("isReplaced");
        QTest::newRow("gone") << false;
        QTest::newRow("another one") << true;
    }

    void trashThatMovesAwayStops()
    {
        QFETCH(bool, isReplaced);
        const QByteArray own = root() + "/usb/.Trash-" + QByteArray::number(::getuid());
        QVERIFY(putTrashed(own, "other disk"));
        FileCalls::setDisks({{root() + "/usb", 902}});
        s_guard->setDisks({{QFile::decodeName(root() + "/usb"), 902}});
        for (int i = 0; i < 20; ++i) {
            QVERIFY(putTrashed(trash(), QByteArray::number(i)));
        }
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "unlinkat" && call.folder == files()) {
                ok = move(trash(), root() + "/moved");
                for (int i = 0; i < 20 && isReplaced; ++i) {
                    putTrashed(trash(), QByteArray::number(i));
                }
            }
            return 0;
        });
        const FileActionResult result = m_actions->empty();
        QVERIFY(ok);
        QCOMPARE(names(root() + "/moved/files").size(), 19);
        QCOMPARE(names(files()).size(), isReplaced ? 20 : 0);
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, trash());
        QCOMPARE(names(own + "/files"), List());
    }

    // ── A stop, and an entry that lost a part ──────────────────────────────

    void cancelTellsWhichEntryHasAPart()
    {
        QVERIFY(putFull("top", 50));
        const FileActionResult result = emptyAndCancel();
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(names(files() + "/top").size(), 39);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("top"));
        QCOMPARE(result.failures[0].error, FileActionError::Canceled);
        QVERIFY(result.failures[0].isPartial);
        QVERIFY(!result.failures[0].reason.isEmpty());
    }

    /// Another "top" comes into the trash while the old one goes.
    void cancelTellsThePrivateName()
    {
        QVERIFY(putFull("top", 50));
        const FileActionResult result = emptyAndCancel([] {
            putTrashed(trash(), "top", "new");
        });
        QCOMPARE(result.error, FileActionError::Canceled);
        const List left = names(files());
        QCOMPARE(left.size(), 2);
        QVERIFY(isPrivate(left[0]));
        QCOMPARE(entriesWithNoInfo(trash()), List());
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.failures[0].reason.contains(QString::fromLatin1(left[0])), qPrintable(result.reason));
    }

    /// The move has made its info file and not yet moved its entry.
    void cancelBesideAMoveKeepsEachOrigin()
    {
        QVERIFY(putFull("top", 50) && putFolder(at("top")));
        QSemaphore started;
        QSemaphore goOn;
        QSemaphore isReserved;
        QSemaphore moveOn;
        std::atomic<int> count = 0;
        std::atomic<bool> isFirst = true;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "unlinkat" && call.folder.contains("/files/") && ++count == 10) {
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            } else if (!isCleaner() && call.function == "renameat2" && call.folder == desktop()
                       && isFirst.exchange(false)) {
                isReserved.release();
                moveOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const quint64 moved = (*m_actions)->moveToTrash({"top"});
        const bool hasReserved = isReserved.tryAcquire(1, kTimeoutMs);
        (*m_actions)->cancel(emptied);
        goOn.release();
        const FileActionResult result = m_actions->wait(emptied);
        moveOn.release();
        SUCCEEDS(moved);
        QVERIFY(isStarted && hasReserved);
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(names(files()).size(), 2);
        QCOMPARE(entriesWithNoInfo(trash()), List());
        for (const QByteArray& name : names(info())) {
            const bool isOld = names(files() + '/' + name.chopped(10)).size() == 40;
            QCOMPARE(content(info() + '/' + name).contains("Path=/old/top"), isOld);
        }
    }

    /// The undo must not say that all is well.
    void undoOfAPartTells()
    {
        QVERIFY(putFolder(at("top")) && put(at("b"), "text"));
        for (int i = 0; i < 50; ++i) {
            QVERIFY(put(at("top/") + QByteArray::number(i)));
        }
        SUCCEEDS((*m_actions)->moveToTrash({"top"}));
        QCOMPARE(emptyAndCancel().error, FileActionError::Canceled);
        const FileActionResult result = m_actions->wait((*m_actions)->undo());
        QCOMPARE(names(at("top")).size(), 39);
        QCOMPARE(result.error, FileActionError::PartlyRemoved);
        QCOMPARE(result.fileNames, List{"top"}); // it is back
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("top"));
        QVERIFY(result.failures[0].isPartial);
        QVERIFY(!result.reason.isEmpty());
    }

    void failureTellsWhetherAPartIsGone_data()
    {
        QTest::addColumn<int>("good");
        QTest::newRow("nothing") << 0;
        QTest::newRow("one file") << 1;
    }

    void failureTellsWhetherAPartIsGone()
    {
        QFETCH(int, good);
        QVERIFY(putFull("top", 3));
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == "unlinkat" && call.folder.contains("/files/");
            return isIt && ++count > good ? EPERM : 0;
        });
        const FileActionResult result = m_actions->empty();
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(names(files() + "/top").size(), 3 - good);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].isPartial, good > 0);
    }

    void laterFailureTellsTheEarlierPart_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<bool>("isOther");
        QTest::newRow("no file goes") << QByteArray("unlinkat") << false;
        QTest::newRow("no private name") << QByteArray("renameat2") << false;
        QTest::newRow("another entry has the name") << QByteArray() << true;
    }

    void laterFailureTellsTheEarlierPart()
    {
        QFETCH(QByteArray, function);
        QFETCH(bool, isOther);
        QVERIFY(putFull("top", 3));
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == "unlinkat" && call.folder.contains("/files/");
            return isIt && ++count > 1 ? EPERM : 0;
        });
        QVERIFY(m_actions->empty().failures.value(0).isPartial);
        FileCalls::reset();

        for (int i = 0; i < 2; ++i) { // the first one must not take the knowledge away
            const quint64 list = m_actions->wait((*m_actions)->listTrash()).id;
            if (isOther) {
                QVERIFY(move(files() + "/top", root() + "/moved" + QByteArray::number(i)) && putFull("top", 3));
            }
            FileCalls::setHook([&](const Call& call) {
                return isCleaner() && call.function == function && call.folder.contains("/files") ? EPERM : 0;
            });
            const FileActionResult result = m_actions->wait((*m_actions)->emptyTrash(list));
            FileCalls::reset();
            QCOMPARE(result.failures.size(), 1);
            QCOMPARE(result.failures[0].error, isOther ? FileActionError::ChangedSince : FileActionError::NoPermission);
            QCOMPARE(result.failures[0].isPartial, !isOther);
            QCOMPARE(names(files() + "/top").size(), isOther ? 3 : 2);
        }
        for (int i = 0; isOther && i < 2; ++i) {
            clear(root() + "/moved" + QByteArray::number(i));
        }
    }

    /// The object ends, so no result tells the private name. The log does.
    void privateNameWithNoResultIsLogged()
    {
        QVERIFY(putFull("top", 50));
        static QSemaphore s_isLogged;
        static QString s_text;
        QSemaphore started;
        QSemaphore goOn;
        std::atomic<int> count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "unlinkat" && call.folder.contains("/files/") && ++count == 11) {
                put(files() + "/top");
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const auto before = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
            if (type == QtWarningMsg) {
                s_text = text;
                s_isLogged.release();
            }
        });
        m_actions->end(); // it leaves the thread alone after its time
        goOn.release();
        const bool isLogged = s_isLogged.tryAcquire(1, kTimeoutMs);
        qInstallMessageHandler(before);
        FileCalls::end();
        QVERIFY(isStarted);
        List left = names(files());
        QCOMPARE(left.size(), 2);
        QVERIFY(left.removeOne("top") && isPrivate(left[0]));
        QVERIFY2(isLogged && s_text.contains(QString::fromLatin1(left[0])), qPrintable(s_text));

        // The next list takes it as a normal entry.
        m_actions = std::make_unique<Actions>();
        const FileActionResult list = m_actions->wait((*m_actions)->listTrash());
        QCOMPARE(list.count, quint64(2));
        SUCCEEDS((*m_actions)->emptyTrash(list.id));
        QCOMPARE(names(files()), List());
    }

    // ── A full disk ────────────────────────────────────────────────────────

    void fullDiskCanBeEmptied_data()
    {
        QTest::addColumn<QByteArrayList>("functions");
        QTest::addColumn<int>("error");
        const List all{"linkat", "openat", "renameat2"};
        for (int bits = 1; bits < 8; ++bits) {
            List some;
            for (int i = 0; i < 3; ++i) {
                if ((bits & (1 << i)) != 0) {
                    some.append(all[i]);
                }
            }
            QTest::addRow("%s, no space", some.join('+').constData()) << some << ENOSPC;
            QTest::addRow("%s, quota", some.join('+').constData()) << some << EDQUOT;
        }
    }

    void fullDiskCanBeEmptied()
    {
        QFETCH(QByteArrayList, functions);
        QFETCH(int, error);
        const QByteArray outside = root() + "/moved";
        QVERIFY(putFolder(outside) && put(outside + "/precious", "text"));
        QVERIFY(putTrashed(trash(), "a") && put(files() + "/no info") && putFull("top", 3) && putFull("other", 3)
                && putLink(files() + "/link", outside) && putLink(files() + "/top/link", outside));
        FileCalls::setHook([=](const Call& call) {
            return needsSpace(call) && functions.contains(call.function) ? error : 0;
        });
        const FileActionResult result = m_actions->empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
        QCOMPARE(names(info()), List());
        QCOMPARE(content(outside + "/precious"), QByteArray("text"));
    }

    /// The first removal gives space, and then each folder gets a private name.
    void folderGoesDirectlyOnlyWhenNothingElseGivesSpace_data()
    {
        QTest::addColumn<bool>("hasFile");
        QTest::newRow("a file gives space") << true;
        QTest::newRow("only folders") << false;
    }

    void folderGoesDirectlyOnlyWhenNothingElseGivesSpace()
    {
        QFETCH(bool, hasFile);
        QVERIFY(putFull("one", 2) && putFull("two", 2) && putFull("three", 2));
        QVERIFY(!hasFile || putTrashed(trash(), "file"));
        bool isFull = true;
        List direct;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.folder == files() && !isPrivate(call.from)) {
                direct.append(call.from);
                isFull = false;
            }
            return isFull && needsSpace(call) ? ENOSPC : 0;
        });
        const FileActionResult result = m_actions->empty();
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(files()), List());
        QCOMPARE(direct.size(), 1);
        QCOMPARE(direct[0] == "file", hasFile);
    }

    /// Without space no private name guards the folder, so our own undo waits.
    void undoTakesNothingThatGoesDirectly_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }

    void undoTakesNothingThatGoesDirectly()
    {
        QFETCH(bool, isFolder);
        QVERIFY(isFolder ? putFolder(at("a")) && put(at("a/1")) && put(at("a/2")) : put(at("a")));
        SUCCEEDS((*m_actions)->moveToTrash({"a"}));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner() && call.function == "unlinkat") {
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return isCleaner() && needsSpace(call) ? ENOSPC : 0;
        });
        const quint64 emptied = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        goOn.release(1000);
        QVERIFY(isStarted);
        QCOMPARE(undone.error, FileActionError::NotInTrash);
        SUCCEEDS(emptied);
        QCOMPARE(names(files()), List());
        QCOMPARE(names(desktop()), List());
    }

    /// The checks count on a full disk too.
    void changedEntryStaysOnAFullDisk_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::newRow("other file") << QByteArray("entry");
        QTest::newRow("other info file") << QByteArray("info");
        QTest::newRow("folder in place of a file") << QByteArray("folder");
    }

    void changedEntryStaysOnAFullDisk()
    {
        QFETCH(QByteArray, change);
        QVERIFY(putTrashed(trash(), "a", "old"));
        int calls = 0;
        FileCalls::setHook([&](const Call& call) {
            // After the first try, which has seen the old entry.
            if (needsSpace(call) && ++calls == 1) {
                if (change == "info") {
                    put(info() + "/new", kNewInfo);
                    move(info() + "/new", info() + "/a.trashinfo");
                } else if (change == "entry") {
                    put(trash() + "/new", "new");
                    move(trash() + "/new", files() + "/a");
                } else {
                    clear(files() + "/a");
                    putFolder(files() + "/a/precious");
                }
            }
            return needsSpace(call) ? ENOSPC : 0;
        });
        QCOMPARE(m_actions->empty().error, FileActionError::ChangedSince);
        QCOMPARE(names(files()), List{"a"});
        QVERIFY(change != "folder" || exists(files() + "/a/precious"));
        QVERIFY(change != "entry" || content(files() + "/a") == "new");
        QCOMPARE(names(info()), List{"a.trashinfo"});
    }

    /// Another folder takes the name after the check and before the removal.
    void folderThatIsReplacedOnAFullDiskStays()
    {
        QVERIFY(putFull("top", 2) && putFolder(root() + "/moved") && put(root() + "/moved/precious", "text"));
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "openat" && call.from == "top" && call.folder == files()) {
                clear(files() + "/top");
                ok = move(root() + "/moved", files() + "/top");
            }
            return needsSpace(call) ? ENOSPC : 0;
        });
        QCOMPARE(m_actions->empty().error, FileActionError::ChangedSince);
        QVERIFY(ok);
        QCOMPARE(content(files() + "/top/precious"), QByteArray("text"));
        QCOMPARE(names(info()), List{"top.trashinfo"});
    }

    void cancelOnAFullDiskTellsThePart()
    {
        QVERIFY(putFull("top", 50));
        QSemaphore started;
        QSemaphore goOn;
        std::atomic<int> count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.folder == files() + "/top" && ++count == 11) {
                started.release();
                goOn.tryAcquire(1, kTimeoutMs);
            }
            return needsSpace(call) ? ENOSPC : 0;
        });
        const quint64 id = m_actions->startEmpty();
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        (*m_actions)->cancel(id);
        goOn.release();
        const FileActionResult result = m_actions->wait(id);
        QVERIFY(isStarted);
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(names(files() + "/top").size(), 39);
        QCOMPARE(names(info()), List{"top.trashinfo"});
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(result.failures[0].isPartial);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    EmptyRacesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_emptyraces.moc"
