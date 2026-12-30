// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "Empty trash" works with an older list, and another entry comes to a name of that list. When the
// library is not sure of that entry, it stays, also without a fault of the disk.

#include "transfertest.h"

#include <QCoreApplication>
#include <QThread>

#include <atomic>
#include <filesystem>
#include <memory>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

const QByteArray kUnsureInfo = "[Trash Info]\nPath=/x/a\nX-Phosphor-Unsure=true\n";

QByteArray info(const QByteArray& name)
{
    return trash() + "/info/" + name + ".trashinfo";
}

bool isCleaner()
{
    return QThread::currentThread()->objectName() == QLatin1String("empty-trash");
}

} // namespace

class TrashDoubtRacesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult wait(quint64 id) const
    {
        return m_actions->actions.wait(id);
    }
    /// The next start of the program knows only what the disk has.
    void restart()
    {
        m_actions.reset();
        QVERIFY(FileCalls::waitForThreads());
        m_actions = std::make_unique<Session>();
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
    }

    void olderListTakesIt_data()
    {
        QTest::addColumn<bool>("isWayBack");
        QTest::newRow("after a false fault") << false;
        QTest::newRow("before the way back, no fault") << true;
    }

    /// The entry comes back and goes to the trash again, while an older list works on its name. At
    /// the looks of the move, the new one has a hidden name, and nothing is at its name in the trash.
    void olderListTakesIt()
    {
        QFETCH(bool, isWayBack);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QSemaphore started;
        QSemaphore goesOn;
        QSemaphore took;
        QSemaphore looked;
        std::atomic<bool> isSecondMove = false;
        std::atomic<bool> isTaken = false;
        std::atomic<int> cleanerMoves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner()) {
                if (call.function == "renameat2" && ++cleanerMoves == 1) {
                    started.release();
                    goesOn.tryAcquire(1, kTimeoutMs);
                } else if (cleanerMoves == 1 && !isTaken.exchange(true)) {
                    took.release();
                    looked.tryAcquire(1, kTimeoutMs);
                }
                return 0;
            }
            if (!isSecondMove || call.function != "renameat2") {
                return 0;
            }
            const bool isToTrash = call.folder == desktop();
            if (isToTrash && isWayBack) {
                putAnother(at("a"), "theirs");
                return 0;
            }
            if (isToTrash) {
                ::rename(at("a").constData(), trashed("a").constData());
            }
            goesOn.release();
            took.tryAcquire(1, kTimeoutMs);
            return isToTrash ? EIO : 0;
        });
        const quint64 emptied = (*m_actions)->emptyTrash(list);
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = wait((*m_actions)->undo());
        isSecondMove = true;
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        looked.release();
        const FileActionResult first = wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isStarted && isTaken);
        ENDS(undone, NoError);
        QVERIFY(moved.error != FileActionError::NoError);
        QVERIFY2(moved.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(moved.reason));
        ENDS(first, ChangedSince);
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), List{"a"});
        QCOMPARE(content(trashed("a")), QByteArray(isWayBack ? "theirs" : "text"));
        QVERIFY(content(info("a")).split('\n').contains(QByteArray("Path=" + at("a"))));
    }

    /// The entry comes back and goes to the trash again, just before an older list gives it its
    /// hidden name. The disk uses the number of the info file again. So only the text tells that
    /// the entry is a doubtful one now.
    void sameNumberOfTheInfoFile()
    {
        FileCalls::setStat([](const QByteArray& path, struct statx& data) {
            data.stx_mask &= ~STATX_BTIME;
            if (path == info("a")) {
                data.stx_ino = 1000002;
            }
        });
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QSemaphore started;
        QSemaphore goesOn;
        std::atomic<bool> isSecondMove = false;
        std::atomic<bool> hasMoved = false;
        FileCalls::setHook([&, isFirst = true](const Call& call) mutable {
            if (isCleaner()) {
                if (call.function == "renameat2" && std::exchange(isFirst, false)) {
                    started.release();
                    goesOn.tryAcquire(1, kTimeoutMs);
                }
                return 0;
            }
            if (isSecondMove && call.function == "renameat2") {
                hasMoved = true;
                ::rename(at("a").constData(), trashed("a").constData());
                return EIO;
            }
            const bool isLook = call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
            return hasMoved && isLook ? EIO : 0;
        });
        const quint64 emptied = (*m_actions)->emptyTrash(list);
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = wait((*m_actions)->undo());
        isSecondMove = true;
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        goesOn.release();
        const FileActionResult first = wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isStarted);
        ENDS(undone, NoError);
        QVERIFY(moved.error != FileActionError::NoError);
        QCOMPARE(first.failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), List{"a"});
        QCOMPARE(content(trashed("a")), QByteArray("text"));
        QVERIFY(content(info("a")).split('\n').contains("X-Phosphor-Unsure=true"));
    }

    /// Another file goes to the trash in place of the right one, and an older list hides it. Then
    /// the right one is at its name, and nothing is at the name in the trash.
    void hiddenFileOfAnotherProgram()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QSemaphore started;
        QSemaphore goesOn;
        QSemaphore took;
        QSemaphore looked;
        std::atomic<bool> isSecondMove = false;
        std::atomic<bool> isTaken = false;
        std::atomic<int> cleanerMoves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner()) {
                if (call.function == "renameat2" && ++cleanerMoves == 1) {
                    started.release();
                    goesOn.tryAcquire(1, kTimeoutMs);
                } else if (cleanerMoves == 1 && !isTaken.exchange(true)) {
                    took.release();
                    looked.tryAcquire(1, kTimeoutMs);
                }
                return 0;
            }
            if (!isSecondMove || call.function != "renameat2") {
                return 0;
            }
            ::rename(at("a").constData(), at("a~").constData());
            put(at("a"), "theirs");
            ::rename(at("a").constData(), trashed("a").constData());
            goesOn.release();
            took.tryAcquire(1, kTimeoutMs);
            ::rename(at("a~").constData(), at("a").constData());
            return EIO;
        });
        const quint64 emptied = (*m_actions)->emptyTrash(list);
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = wait((*m_actions)->undo());
        isSecondMove = true;
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        looked.release();
        wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isStarted && isTaken);
        ENDS(undone, NoError);
        ENDS(moved, OtherError);
        QCOMPARE(content(at("a")), QByteArray("text"));
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("theirs"));
    }

    void falseFaultOfTheHiddenName_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<QByteArray>("what");
        for (const int error : {EIO, ENOENT}) {
            for (const char* const what : {"sure", "doubtful", "no look", "no look at the old name", "both names"}) {
                QTest::addRow("error %d, %s", error, what) << error << QByteArray(what);
            }
        }
    }

    /// The disk gives the entry its hidden name and reports an error.
    void falseFaultOfTheHiddenName()
    {
        QFETCH(int, error);
        QFETCH(QByteArray, what);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QByteArray aside;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && aside.isEmpty()) {
                aside = call.to;
                if (what == "doubtful") {
                    putAnother(trashed("a"), "theirs");
                    putAnother(info("a"), kUnsureInfo);
                }
                if (what == "both names") {
                    ::link(trashed("a").constData(), trashed(aside).constData());
                } else {
                    ::rename(trashed("a").constData(), trashed(aside).constData());
                }
                return error;
            }
            const bool isLook = call.function == "statx" && !aside.isEmpty() && call.from == aside;
            const bool isOldLook = call.function == "statx" && !aside.isEmpty() && call.from == "a";
            const bool isRefused = (what == "no look" && isLook) || (what == "no look at the old name" && isOldLook);
            return isRefused ? EIO : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        QVERIFY(isHidden(aside));
        if (what == "sure") {
            ENDS(emptied, NoError);
            QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
            return;
        }
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(emptied.failures[0].isInTrash, what == "both names" || what == "no look at the old name");
        const List left = names(trash() + "/files");
        if (what == "both names") {
            // Nothing is removed, and the entry at its name still has its old place.
            QCOMPARE(left, (List{aside, "a"}));
            QVERIFY2(emptied.reason.contains(QString::fromUtf8(aside)), qPrintable(emptied.reason));
            QVERIFY(content(info("a")).split('\n').contains(QByteArray("Path=" + at("a"))));
            return;
        }
        QCOMPARE(left, List{what == "doubtful" ? "a" : aside});
        QVERIFY2(emptied.reason.contains(QString::fromUtf8(left[0])), qPrintable(emptied.reason));
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), left);
    }

    void hiddenAtTheWayBack_data()
    {
        QTest::addColumn<bool>("isThird");
        QTest::newRow("at both names") << false;
        QTest::newRow("a third file goes back") << true;
    }

    /// Another file went to the trash, and an older list hides it at the way back. The way back
    /// left it at both names, or took a file that another program put at the free name.
    void hiddenAtTheWayBack()
    {
        QFETCH(bool, isThird);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QSemaphore started;
        QSemaphore goesOn;
        QSemaphore took;
        QSemaphore looked;
        std::atomic<bool> isSecondMove = false;
        std::atomic<bool> isTaken = false;
        std::atomic<int> cleanerMoves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isCleaner()) {
                if (call.function == "renameat2" && ++cleanerMoves == 1) {
                    started.release();
                    goesOn.tryAcquire(1, kTimeoutMs);
                } else if (cleanerMoves == 1 && !isTaken.exchange(true)) {
                    took.release();
                    looked.tryAcquire(1, kTimeoutMs);
                }
                return 0;
            }
            if (!isSecondMove || call.function != "renameat2") {
                return 0;
            }
            if (call.folder == desktop()) {
                putAnother(at("a"), "theirs");
                return 0;
            }
            if (!isThird) {
                ::link(trashed("a").constData(), at("a").constData());
            }
            goesOn.release();
            took.tryAcquire(1, kTimeoutMs);
            if (isThird) {
                put(trashed("a"), "third");
            }
            return isThird ? 0 : EIO;
        });
        const quint64 emptied = (*m_actions)->emptyTrash(list);
        const bool isStarted = started.tryAcquire(1, kTimeoutMs);
        const FileActionResult undone = wait((*m_actions)->undo());
        isSecondMove = true;
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        looked.release();
        wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isStarted && isTaken);
        ENDS(undone, NoError);
        ENDS(moved, ChangedSince);
        QVERIFY2(moved.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(moved.reason));
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("theirs"));
    }

    /// Another process hides the wrong file at the way back, and gives it its name again later. The
    /// library sees a free name in the trash, but the old name is free too.
    void hiddenByAnotherProcess()
    {
        QVERIFY(put(at("a"), "text"));
        const QByteArray aside = trashed(".phosphor-other");
        FileCalls::setHook([&aside](const Call& call) {
            if (call.function != "renameat2") {
                return 0;
            }
            if (call.folder == desktop()) {
                putAnother(at("a"), "theirs");
                return 0;
            }
            ::rename(trashed("a").constData(), aside.constData());
            return EIO;
        });
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        FileCalls::setHook({});
        ENDS(moved, ChangedSince);
        QVERIFY2(moved.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(moved.reason));
        QCOMPARE(::rename(aside.constData(), trashed("a").constData()), 0);
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("theirs"));
    }

    /// Another entry has its hidden name while a move fails. That one has nothing to do with it,
    /// so no info file stays.
    void hiddenEntryWithAnotherName()
    {
        QVERIFY(put(at("z"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"z"}, idsOf({"z"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        QSemaphore took;
        QSemaphore looked;
        FileCalls::setHook([&, hasMoved = false](const Call& call) mutable {
            if (!isCleaner()) {
                return call.function == "renameat2" ? EACCES : 0;
            }
            if (call.function == "renameat2") {
                hasMoved = true;
            } else if (std::exchange(hasMoved, false)) {
                took.release();
                looked.tryAcquire(1, kTimeoutMs);
            }
            return 0;
        });
        const quint64 emptied = (*m_actions)->emptyTrash(list);
        const bool isTaken = took.tryAcquire(1, kTimeoutMs);
        QVERIFY(put(at("a"), "text"));
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        const bool hasInfo = exists(info("a"));
        looked.release();
        const FileActionResult first = wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isTaken && !hasInfo);
        ENDS(moved, NoPermission);
        ENDS(first, NoError);
    }

    void listedWithNoInfoFile_data()
    {
        QTest::addColumn<bool>("isEnd");
        QTest::newRow("no way back") << false;
        QTest::newRow("end of the process") << true;
    }

    /// The list has an entry of another program with no info file. A doubtful one takes its name.
    void listedWithNoInfoFile()
    {
        QFETCH(bool, isEnd);
        QVERIFY(putFolder(trash() + "/files") && putFolder(trash() + "/info") && put(trashed("a"), "foreign"));
        const quint64 list = wait((*m_actions)->listTrash()).id;
        const QByteArray atTheEnd = from("trash at the end");
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && ++moves == 1) {
                putAnother(trashed("a"), "text");
                put(info("a"), kUnsureInfo);
            } else if (call.function == "renameat2") {
                return ENOSPC;
            } else if (isEnd && moves == 1 && !exists(atTheEnd)) {
                std::filesystem::copy(trash().toStdString(), atTheEnd.toStdString(),
                                      std::filesystem::copy_options::recursive);
            }
            return 0;
        });
        wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        if (isEnd) {
            clear(trash());
            QVERIFY(::rename(atTheEnd.constData(), trash().constData()) == 0);
        }
        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        const List left = names(trash() + "/files");
        QCOMPARE(left.size(), 1);
        QCOMPARE(content(trashed(left[0])), QByteArray("text"));
    }

    void entryWithNoInfoFile_data()
    {
        QTest::addColumn<bool>("fails");
        QTest::newRow("it goes") << false;
        QTest::newRow("its removal fails") << true;
    }

    /// It is no doubtful one, and it gets no info file.
    void entryWithNoInfoFile()
    {
        QFETCH(bool, fails);
        QVERIFY(putFolder(trash() + "/files") && putFolder(trash() + "/info") && put(trashed("a"), "foreign"));
        FileCalls::setHook([fails](const Call& call) {
            return fails && call.function == "unlinkat" && call.folder == trash() + "/files" ? EIO : 0;
        });
        QCOMPARE(m_actions->actions.empty().failures.size(), fails ? 1 : 0);
        FileCalls::setHook({});
        QCOMPARE(names(trash() + "/files"), fails ? List{"a"} : List());
        QCOMPARE(names(trash() + "/info"), List());
        ENDS(m_actions->actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files"), List());
    }

    /// A program saves the file with a backup, and gives the old one its name back. The disk did
    /// the move between the two, and reports an error.
    void anotherFileWentToTheTrash()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.function != "renameat2") {
                return 0;
            }
            ::rename(at("a").constData(), at("a~").constData());
            put(at("a"), "theirs");
            ::rename(at("a").constData(), trashed("a").constData());
            ::rename(at("a~").constData(), at("a").constData());
            return EIO;
        });
        const FileActionResult moved = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        FileCalls::setHook({});
        ENDS(moved, OtherError);
        QVERIFY2(moved.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(moved.reason));
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("theirs"));
    }

    void sameNumbers_data()
    {
        QTest::addColumn<bool>("isFull");
        QTest::newRow("a full disk") << true;
        QTest::newRow("just before it gets its hidden name") << false;
    }

    /// The disk uses the numbers of files again. So a doubtful entry looks as the one of the list,
    /// and only its info file tells what it is.
    void sameNumbers()
    {
        QFETCH(bool, isFull);
        FileCalls::setStat([](const QByteArray& path, struct statx& data) {
            data.stx_mask &= ~STATX_BTIME;
            if (path == trashed("a") || path.startsWith(trashed(".phosphor-"))) {
                data.stx_ino = 1000001;
            } else if (path == info("a")) {
                data.stx_ino = 1000002;
            }
        });
        QVERIFY(putTrashed(trash(), "a", "old"));
        const quint64 list = wait((*m_actions)->listTrash()).id;
        FileCalls::setHook([isFull, isDone = false](const Call& call) mutable {
            if (call.function != (isFull ? "openat" : "renameat2") || !isHidden(call.to)) {
                return 0;
            }
            if (!isDone) {
                isDone = true;
                putAnother(trashed("a"), "theirs");
                putAnother(info("a"), kUnsureInfo);
            }
            return isFull ? ENOSPC : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        QCOMPARE(emptied.failures.size(), 1);
        QVERIFY(emptied.failures[0].isUnsure);
        QCOMPARE(content(trashed("a")), QByteArray("theirs"));
    }

    /// Another program writes to the new info file before the library is sure. Its text stays.
    void infoFileThatAnotherProgramWrites()
    {
        QVERIFY(put(at("a"), "text"));
        const QByteArray longText = "[Trash Info]\nPath=" + QByteArray(1000, 'x') + '\n';
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                put(info("a"), longText);
            }
            return 0;
        });
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook({});
        QCOMPARE(content(info("a")), longText);
    }

    void infoFileOfAnotherProgram_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("no last line break") << QByteArray("[Trash Info]\nPath=/x/a");
        QTest::newRow("no text") << QByteArray();
        QTest::newRow("largest") << QByteArray(64 * 1024, 'x');
        QTest::newRow("other line breaks") << QByteArray("[Trash Info]\r\nPath=/x/a\r\n");
    }

    /// The hidden name gets a copy of the text with the line of a doubtful entry. After a removal
    /// that fails, each byte is as before.
    void infoFileOfAnotherProgram()
    {
        QFETCH(QByteArray, text);
        QVERIFY(putTrashed(trash(), "a") && put(info("a"), text));
        QByteArray hiddenText;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && hiddenText.isEmpty()) {
                for (const QByteArray& name : names(trash() + "/info")) {
                    hiddenText = isHidden(name) ? content(trash() + "/info/" + name) : hiddenText;
                }
            }
            return call.function == "unlinkat" && call.folder == trash() + "/files" ? EIO : 0;
        });
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        FileCalls::setHook({});
        QVERIFY(hiddenText.startsWith(text));
        QVERIFY(hiddenText.split('\n').contains("X-Phosphor-Unsure=true"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        QCOMPARE(content(info("a")), text);
        ENDS(m_actions->actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
    }

    /// Another program wrote the info file again, with no last line break.
    void unsureLineWithNoLineBreak()
    {
        QVERIFY(putTrashed(trash(), "a", "old") && put(info("a"), kUnsureInfo.chopped(1)));
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("old"));
    }

    /// The reason tells which file has the fault.
    void reasonNamesTheInfoFile()
    {
        QVERIFY(putTrashed(trash(), "a") && put(info("a"), QByteArray(70 * 1024, 'x')));
        const FileActionResult emptied = m_actions->actions.empty();
        QCOMPARE(emptied.failures.size(), 1);
        QVERIFY2(emptied.reason.contains(QLatin1String("info file")), qPrintable(emptied.reason));
        QVERIFY(emptied.failures[0].isInTrash);
        QVERIFY(!emptied.failures[0].isUnsure);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashDoubtRacesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashdoubtraces.moc"
