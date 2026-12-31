// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The undo of a "Replace" and the trash: without the old entry, the undo changes nothing. An
// `emptyTrash()` never takes the old entry of an undo that runs, and the two do not wait for each
// other. Each test looks at what is on the disk after the end.

#include "replacetest.h"

#include <QCoreApplication>
#include <QThread>

#include <atomic>
#include <memory>
#include <tuple>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace ReplaceTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

bool isTrashLook(const Call& call)
{
    return call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
}

/// The content of a file goes to another disk.
bool copiesContent(const Call& call)
{
    return call.function == "copy_file_range" || call.function == "ioctl" || call.function == "write";
}

/// The undo takes the new entry away.
bool takesTheNew(const Call& call)
{
    return call.function == "renameat2" && call.from == "a" && call.folder == desktop();
}

/// Lists the trash and begins to empty it. Returns when the thread of that call works on it.
quint64 beginToEmpty(const Session& session)
{
    const FileActionResult list = session.actions.wait(session->listTrash());
    const QSignalSpy progress(&*session.actions, &FileActions::progress);
    const quint64 id = session->emptyTrash(list.id);
    std::ignore = QTest::qWaitFor(
        [&] {
            return !progress.isEmpty() || session.actions.hasEnded(id);
        },
        kTimeoutMs);
    return id;
}

/// The call of `beginToEmpty()` cannot go on.
bool isEmptyWaiting(const Session& session, quint64 emptied)
{
    FileCalls::waitUntilThreadWaits("empty-trash");
    QCoreApplication::processEvents(); // a result that is there comes now
    return !session.actions.hasEnded(emptied);
}

bool tells(const FileActionResult& result, const char* text)
{
    return result.reason.contains(QLatin1String(text));
}

} // namespace

class ReplaceUndoTest : public QObject
{
    Q_OBJECT

    Desk m_desk;

    /// "old" is in the trash, and "new" is at its place.
    bool hasReplaced(bool isMove, const QByteArray& name = "a")
    {
        if (!put(at(name), "old") || !put(from(name), "new")) {
            return false;
        }
        const quint64 id = m_desk.start(isMove, {name});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        return m_desk.wait(id).error == FileActionError::NoError;
    }
    /// One more entry in the trash, which no undo needs.
    bool hasOther()
    {
        return put(at("other"), "other")
            && m_desk.wait(m_desk->moveToTrash({"other"}, idsOf({"other"}))).error == FileActionError::NoError;
    }

private Q_SLOTS:
    void init()
    {
        m_desk.begin(*s_guard);
    }

    void cleanup()
    {
        m_desk.end();
    }

    // ── The old entry is not there ─────────────────────────────────────────

    void undoWithoutTheOldEntry_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("why");
        for (const bool isMove : {false, true}) {
            for (const char* const why :
                 {"emptied", "emptied by another program", "other file at its name", "hidden name",
                  "can have a hidden name", "look fails", "disk is away", "another disk"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", why) << isMove << QByteArray(why);
            }
        }
    }

    /// The undo changes nothing, because the name would be empty after it.
    void undoWithoutTheOldEntry()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, why);
        QVERIFY(hasReplaced(isMove));
        if (why == "emptied") {
            ENDS(m_desk.session().actions.empty(), NoError);
        } else if (why == "emptied by another program") {
            emptyTheTrash();
        } else if (why == "other file at its name") {
            QVERIFY(putAnother(trashed("a"), "theirs"));
        } else if (why == "disk is away") {
            QVERIFY(takeTheTrashAway());
        } else if (why == "another disk") {
            // It has a trash too, and that one is empty.
            emptyTheTrash();
            FileCalls::setDisks({{trash(), 99, false}});
        } else if (why == "hidden name") {
            // The removal fails, and then another info file has the name.
            FileCalls::setHook([](const Call& call) {
                const bool isIt = call.function == "unlinkat" && call.folder == trash() + "/files";
                return isIt && put(trash() + "/info/a.trashinfo", "of another program") ? EIO : 0;
            });
            QVERIFY(m_desk.session().actions.empty().error != FileActionError::NoError);
        } else if (why == "can have a hidden name") {
            // The disk does the rename and reports an error, and no look finds the entry after it.
            FileCalls::setHook([](const Call& call) {
                return call.function == "statx" && isHidden(call.from) ? EIO : 0;
            });
            FileCalls::setRenameFault([](const Call& call) {
                return call.from == "a" ? EIO : 0;
            });
            QVERIFY(m_desk.session().actions.empty().error != FileActionError::NoError);
            FileCalls::setRenameFault({});
            QVERIFY(!exists(trashed("a")));
        }
        FileCalls::setHook([why](const Call& call) {
            return why == "look fails" && isTrashLook(call) ? EIO : 0;
        });
        const List inTrash = names(trash() + "/files");
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.fileNames, List());
        QCOMPARE(undone.count, 1);
        QCOMPARE(undone.failures.size(), 1);
        const FileActionFailure& failure = undone.failures[0];
        QCOMPARE(failure.fileName, QByteArray("a"));
        QCOMPARE(failure.outcome, FileOutcome::Unchanged);
        QCOMPARE(failure.newName, QByteArray());
        const bool isGone = why.startsWith("emptied") || why == "other file at its name";
        QCOMPARE(failure.replacedState, isGone ? ReplacedState::NotInTrash : ReplacedState::CanBeInTrash);
        QCOMPARE(failure.replacedAt, why == "look fails" || why.contains("disk") ? trashed("a") : QByteArray());
        QVERIFY2(tells(undone, "The undo changes nothing for \"a\""), qPrintable(undone.reason));
        QCOMPARE(tells(undone, "is not in the trash any more"), isGone);
        // Nothing changed, and the step is over.
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(from("a")), QByteArray(isMove ? "(no file)" : "new"));
        QCOMPARE(names(trash() + "/files"), inTrash);
        QVERIFY(!m_desk->canUndo());
    }

    void trashWithNoRightToWrite_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }

    /// The old entry cannot leave the trash, so the new one stays.
    void trashWithNoRightToWrite()
    {
        QFETCH(bool, isMove);
        QVERIFY(hasReplaced(isMove));
        FileCalls::setLockedFolder(trash() + "/files");
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setLockedFolder({});
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::InTrash);
        QVERIFY2(tells(undone, " cannot be a trash: "), qPrintable(undone.reason));
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(from("a")), QByteArray(isMove ? "(no file)" : "new"));
        QCOMPARE(names(trash() + "/files"), List{"a"});
    }

    void oneOldEntryOfSeveralIsGone_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }

    void oneOldEntryOfSeveralIsGone()
    {
        QFETCH(bool, isMove);
        const List all{"a", "b", "c"};
        for (const QByteArray& name : all) {
            QVERIFY(put(at(name), "old " + name) && put(from(name), "new " + name));
        }
        const quint64 id = m_desk.start(isMove, all);
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        clear(trashed("b"));
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.count, 3);
        QCOMPARE(undone.fileNames, (List{"a", "c"}));
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].fileName, QByteArray("b"));
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::NotInTrash);
        QCOMPARE(names(desktop()), all);
        QCOMPARE(content(at("a")), QByteArray("old a"));
        QCOMPARE(content(at("b")), QByteArray("new b"));
        QCOMPARE(content(at("c")), QByteArray("old c"));
        QCOMPARE(names(from()), isMove ? (List{"a", "c"}) : all);
        QVERIFY(!m_desk->canUndo());
    }

    /// The step after a refusal is the next older one.
    void olderStepAfterARefusal()
    {
        QVERIFY(put(from("b"), "older"));
        ENDS(m_desk.wait(m_desk.start(true, {"b"})), NoError);
        QVERIFY(hasReplaced(false));
        ENDS(m_desk.session().actions.empty(), NoError);
        ENDS(m_desk.wait(m_desk->undo()), NotInTrash);
        QVERIFY(m_desk->canUndo());
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(from("b")), QByteArray("older"));
        QVERIFY(!m_desk->canUndo());
    }

    /// Two steps replaced the same name. The older one finds the entry of the newer one there, so
    /// it changes nothing too, and its own old entry stays in the trash.
    void olderStepOfTheSameName()
    {
        QVERIFY(put(at("a"), "first") && put(from("a"), "second"));
        ENDS(m_desk.wait(m_desk.replace(true)), NoError);
        QVERIFY(put(from("a"), "third"));
        ENDS(m_desk.wait(m_desk.replace(true)), NoError);
        QCOMPARE(content(trashed("a")), QByteArray("first"));
        QCOMPARE(content(trashed("a 2")), QByteArray("second"));
        clear(trashed("a 2"));
        ENDS(m_desk.wait(m_desk->undo()), NotInTrash);
        QCOMPARE(content(at("a")), QByteArray("third"));
        const FileActionResult older = m_desk.wait(m_desk->undo());
        ENDS(older, ChangedSince);
        QCOMPARE(older.failures[0].replacedState, ReplacedState::InTrash);
        QCOMPARE(content(at("a")), QByteArray("third"));
        QCOMPARE(content(trashed("a")), QByteArray("first"));
        QCOMPARE(names(from()), List());
        QVERIFY(!m_desk->canUndo());
    }

    // ── The trash is emptied during the undo ───────────────────────────────

    void emptyDuringTheUndo_data()
    {
        QTest::addColumn<QByteArray>("end");
        QTest::addColumn<bool>("isFull");
        for (const char* const end : {"done", "failed", "canceled", "program"}) {
            QTest::addRow("%s", end) << QByteArray(end) << false;
        }
        // The entries then go at their own names.
        QTest::newRow("done, full disk") << QByteArray("done") << true;
        QTest::newRow("failed, full disk") << QByteArray("failed") << true;
    }

    /// The other entry goes at once. The old one waits for the end of the undo, and it is never
    /// deleted. The mark of the undo ends in each case, else `emptyTrash()` would not end.
    void emptyDuringTheUndo()
    {
        QFETCH(QByteArray, end);
        QFETCH(bool, isFull);
        QVERIFY(hasOther() && hasReplaced(true));
        // With a copy to another disk, a cancel stops the undo in the middle.
        const bool isDisk = end == "canceled" || end == "program";
        if (isDisk) {
            FileCalls::setDisks({{from(), 77, false}});
        }
        // Another object empties, because the end of the program takes the first one away.
        Session other;
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<bool> isEnding = false;
        FileCalls::setHook([&, isHeld = std::make_shared<std::atomic<bool>>(false)](const Call& call) {
            if ((isDisk ? copiesContent(call) : takesTheNew(call)) && !isHeld->exchange(true)) {
                reached.release();
                goOn.acquire();
                if (end == "program") {
                    FileCalls::waitUntilMainWaits(isEnding);
                }
                return end == "failed" ? EIO : 0;
            }
            const bool isNew = call.function == "linkat" || (call.function == "openat" && !call.to.isEmpty());
            return isFull && isNew && call.folder.startsWith(trash()) ? ENOSPC : 0;
        });
        QSignalSpy progress(&*other.actions, &FileActions::progress);
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(reached);
        const quint64 emptied = beginToEmpty(other);
        const bool isOtherGone = QTest::qWaitFor(
            [] {
                return !exists(trashed("other"));
            },
            kTimeoutMs);
        const bool isWaiting = isEmptyWaiting(other, emptied);
        const bool isOldThere = exists(trashed("a"));
        // The wait can be long, so it begins with the right number.
        const quint64 done = progress.isEmpty() ? 0 : progress.constLast().at(1).toULongLong();
        if (end == "canceled") {
            m_desk->cancel(undo);
        }
        goOn.release();
        if (end == "program") {
            isEnding = true;
            m_desk.leave();
        }
        FileActionResult undone;
        if (end != "program") {
            undone = m_desk.wait(undo);
        }
        const FileActionResult result = other.actions.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isOtherGone && isOldThere && isWaiting);
        QCOMPARE(done, 1);
        if (end == "done") {
            ENDS(undone, NoError);
            ENDS(result, NoError);
            QCOMPARE(result.failures.size(), 0);
            QCOMPARE(content(at("a")), QByteArray("old"));
            QCOMPARE(content(from("a")), QByteArray("new"));
            QCOMPARE(names(trash() + "/files"), List());
            return;
        }
        // The user knows that it stays, and that the trash is not empty.
        ENDS(result, UsedByUndo);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("a"));
        QVERIFY(result.failures[0].isInTrash);
        QVERIFY(!result.failures[0].isUnsure && !result.failures[0].isPartial);
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), List{"a"});
        if (end == "failed") {
            ENDS(undone, OtherError);
            QCOMPARE(undone.failures[0].replacedState, ReplacedState::InTrash);
        } else if (end == "canceled") {
            ENDS(undone, Canceled);
            ENDS(m_desk.wait(m_desk->undo()), NoError);
            QCOMPARE(content(at("a")), QByteArray("old"));
        }
        // No mark is left, so the next call deletes what is there.
        ENDS(other.actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files"), List());
    }

    /// The undo of a copy uses the trash too. Its new entry was not in the list.
    void emptyDuringTheUndoOfACopy()
    {
        QVERIFY(hasReplaced(false));
        Gate gate;
        gate.hold(takesTheNew);
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isWaiting = isEmptyWaiting(m_desk.session(), emptied);
        gate.goOn.release();
        ENDS(m_desk.wait(undo), NoError);
        ENDS(m_desk.wait(emptied), NoError);
        QVERIFY(isReached && isWaiting);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(names(trash() + "/files").size(), 1);
        QCOMPARE(content(trashed(names(trash() + "/files")[0])), QByteArray("new"));
    }

    /// Another hard link of the old file is in the trash. It has the same id, so it stays too.
    void emptyWithAHardLinkOfTheOld()
    {
        QVERIFY(put(at("a"), "old") && ::link(at("a").constData(), at("other").constData()) == 0);
        ENDS(m_desk.wait(m_desk->moveToTrash({"other"}, idsOf({"other"}))), NoError);
        QVERIFY(put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(true)), NoError);
        Gate gate;
        gate.hold(takesTheNew);
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isWaiting = isEmptyWaiting(m_desk.session(), emptied);
        gate.goOn.release();
        ENDS(m_desk.wait(undo), NoError);
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isWaiting);
        ENDS(result, UsedByUndo);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("other"));
        QVERIFY(result.failures[0].isInTrash);
        QCOMPARE(names(trash() + "/files"), List{"other"});
        QCOMPARE(content(at("a")), QByteArray("old"));
        ENDS(m_desk.session().actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    /// Two objects undo at once, and the trash is emptied during both. The second one ends first.
    void emptyDuringTwoUndos()
    {
        QVERIFY(put(at("b"), "old") && put(from("b"), "new"));
        Session other;
        const quint64 id = other->moveHere({from("b")});
        other->answer(other.conflict(id).question, FileConflictAnswer::Replace);
        ENDS(other.actions.wait(id), NoError);
        QVERIFY(hasReplaced(true));
        QSemaphore reached;
        QSemaphore goOnA;
        QSemaphore goOnB;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.folder == desktop() && !isHidden(call.from)) {
                reached.release();
                (call.from == "a" ? goOnA : goOnB).acquire();
            }
            return 0;
        });
        const quint64 first = m_desk->undo();
        const quint64 second = other->undo();
        const bool areBoth = waitFor(reached) && waitFor(reached);
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isWaitingForBoth = isEmptyWaiting(m_desk.session(), emptied);
        goOnB.release();
        const FileActionResult secondEnd = other.actions.wait(second);
        const bool isWaiting = isEmptyWaiting(m_desk.session(), emptied);
        const bool isOldThere = exists(trashed("a"));
        goOnA.release();
        const FileActionResult firstEnd = m_desk.wait(first);
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(areBoth && isWaitingForBoth && isWaiting && isOldThere);
        ENDS(firstEnd, NoError);
        ENDS(secondEnd, NoError);
        ENDS(result, NoError);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(at("b")), QByteArray("old"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    /// The undo counts the files of the first entry, and that takes long. The old one of the second
    /// entry stays too.
    void emptyDuringTheCount()
    {
        QVERIFY(hasOther() && putFolder(from("a")) && put(from("a/x"), "new") && put(from("b"), "new"));
        QVERIFY(put(at("a"), "old") && put(at("b"), "old"));
        FileCalls::setDisks({{from(), 77, false}});
        const quint64 id = m_desk.start(true, {"a", "b"});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.folder == at("a") && call.from == "x";
        });
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        const bool isCounting = content(at("a/x")) == "new" && !exists(from("a"));
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isOtherGone = QTest::qWaitFor(
            [] {
                return !exists(trashed("other"));
            },
            kTimeoutMs);
        const bool isWaiting = isEmptyWaiting(m_desk.session(), emptied);
        const List inTrash = names(trash() + "/files");
        gate.goOn.release();
        const FileActionResult undone = m_desk.wait(undo);
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isCounting && isOtherGone && isWaiting);
        QCOMPARE(inTrash, (List{"a", "b"}));
        ENDS(undone, NoError);
        ENDS(result, NoError);
        QCOMPARE(content(at("a")) + content(at("b")), QByteArray("oldold"));
        QCOMPARE(content(from("a/x")) + content(from("b")), QByteArray("newnew"));
    }

    void trashedAgainAfterTheUndo_data()
    {
        QTest::addColumn<bool>("isSame");
        QTest::newRow("same file") << true;
        QTest::newRow("file of another program") << false;
    }

    /// After the undo, the user moves the same file to the trash again, before `emptyTrash()` looks
    /// at it. No other program did anything. A file that no undo used is a change.
    void trashedAgainAfterTheUndo()
    {
        QFETCH(bool, isSame);
        QVERIFY(hasReplaced(true));
        QSemaphore undoes;
        QSemaphore undoGoesOn;
        QSemaphore looks;
        QSemaphore lookGoesOn;
        std::atomic<bool> isUndoHeld = false;
        std::atomic<bool> isLookNext = false;
        FileCalls::setHook([&](const Call& call) {
            if (takesTheNew(call) && !isUndoHeld.exchange(true)) {
                undoes.release();
                undoGoesOn.acquire();
            } else if (QThread::currentThread()->objectName() == QLatin1String("empty-trash")
                       && isLookNext.exchange(false)) {
                looks.release();
                lookGoesOn.acquire();
            }
            return 0;
        });
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(undoes);
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isWaiting = isEmptyWaiting(m_desk.session(), emptied);
        isLookNext = true;
        undoGoesOn.release();
        const FileActionResult undone = m_desk.wait(undo);
        const bool isLooking = waitFor(looks);
        const bool isThere = isSame
            ? m_desk.wait(m_desk->moveToTrash({"a"}, idsOf({"a"}))).error == FileActionError::NoError
            : put(trashed("a"), "theirs");
        lookGoesOn.release();
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isWaiting && isLooking && isThere);
        ENDS(undone, NoError);
        QCOMPARE(result.error, isSame ? FileActionError::UsedByUndo : FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].isInTrash, isSame);
        QCOMPARE(content(trashed("a")), QByteArray(isSame ? "old" : "theirs"));
    }

    void emptyDuringAnUndoOfSeveral_data()
    {
        QTest::addColumn<bool>("isCancel");
        QTest::newRow("done") << false;
        QTest::newRow("canceled") << true;
    }

    /// The trash is emptied during the turn of the first entry, and the others wait for their turn.
    /// Their old ones stay too, also when a cancel takes the turn away.
    void emptyDuringAnUndoOfSeveral()
    {
        QFETCH(bool, isCancel);
        const List all{"a", "b", "c"};
        for (const QByteArray& name : all) {
            QVERIFY(put(at(name), "old") && put(from(name), "new"));
        }
        const quint64 id = m_desk.start(true, all);
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        QVERIFY(hasOther());
        ENDS(m_desk.wait(m_desk->undo()), NoError); // the other one is only for the trash
        QVERIFY(put(trash() + "/files/other", "other"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "renameat2" && call.folder == desktop() && call.from == "c";
        });
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isOtherGone = QTest::qWaitFor(
            [] {
                return !exists(trashed("other"));
            },
            kTimeoutMs);
        const List inTrash = names(trash() + "/files");
        if (isCancel) {
            m_desk->cancel(undo);
        }
        gate.goOn.release();
        const FileActionResult undone = m_desk.wait(undo);
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isOtherGone);
        QCOMPARE(inTrash, all);
        if (!isCancel) {
            ENDS(undone, NoError);
            ENDS(result, NoError);
            QCOMPARE(content(at("a")) + content(at("b")) + content(at("c")), QByteArray("oldoldold"));
            return;
        }
        ENDS(undone, Canceled);
        ENDS(result, UsedByUndo);
        QVERIFY(result.failures.size() >= 2);
        for (const FileActionFailure& failure : result.failures) {
            QVERIFY(failure.isInTrash);
            QCOMPARE(content(trashed(failure.fileName)), QByteArray("old"));
            QCOMPARE(content(at(failure.fileName)), QByteArray("new"));
        }
        // The rest is a step again.
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")) + content(at("b")) + content(at("c")), QByteArray("oldoldold"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void waitForTheUndoCanEnd_data()
    {
        QTest::addColumn<bool>("isCancel");
        QTest::newRow("cancel") << true;
        QTest::newRow("end of the object") << false;
    }

    /// The undo hangs in the disk, and the user stops the other call.
    void waitForTheUndoCanEnd()
    {
        QFETCH(bool, isCancel);
        QVERIFY(hasOther() && hasReplaced(true));
        auto other = std::make_unique<Session>();
        Gate gate;
        gate.hold(takesTheNew);
        const quint64 undo = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        const quint64 emptied = beginToEmpty(*other);
        const bool isOtherGone = QTest::qWaitFor(
            [] {
                return !exists(trashed("other"));
            },
            kTimeoutMs);
        FileActionResult result;
        if (isCancel) {
            (*other)->cancel(emptied);
            result = other->actions.wait(emptied);
        }
        other.reset();
        // The end of the object waits only some time for the thread, so its end alone proves nothing.
        const bool isThreadOver = QTest::qWaitFor(
            [] {
                return !FileCalls::hasThread("empty-trash");
            },
            kTimeoutMs);
        const bool isHeld = !m_desk.session().actions.hasEnded(undo);
        const bool isOldThere = exists(trashed("a"));
        gate.goOn.release();
        ENDS(m_desk.wait(undo), NoError);
        QVERIFY(isReached && isOtherGone && isThreadOver && isHeld && isOldThere);
        if (isCancel) {
            ENDS(result, Canceled);
        }
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    void undoNeverWaitsForTheTrash_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("when");
        for (const bool isMove : {false, true}) {
            for (const char* const when : {"before the hidden name", "hidden name", "full disk"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", when) << isMove << QByteArray(when);
            }
        }
    }

    /// `emptyTrash()` works on the old entry just now, and it hangs in the disk. The undo ends
    /// before it, and changes nothing. That is so too while the entry still has its name.
    void undoNeverWaitsForTheTrash()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, when);
        QVERIFY(hasReplaced(isMove));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<bool> isHeld = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == (when.startsWith("before") ? "renameat2" : "unlinkat");
            if (isIt && call.folder == trash() + "/files" && !isHeld.exchange(true)) {
                reached.release();
                goOn.acquire();
            }
            const bool isNew = call.function == "linkat" || (call.function == "openat" && !call.to.isEmpty());
            return when == "full disk" && isNew ? ENOSPC : 0;
        });
        const quint64 emptied = beginToEmpty(m_desk.session());
        const bool isReached = waitFor(reached);
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        const bool isRunning = !m_desk.session().actions.hasEnded(emptied);
        goOn.release();
        const FileActionResult result = m_desk.wait(emptied);
        FileCalls::setHook({});
        QVERIFY(isReached && isRunning);
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::CanBeInTrash);
        ENDS(result, NoError);
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(from("a")), QByteArray(isMove ? "(no file)" : "new"));
        QVERIFY(!m_desk->canUndo());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    ReplaceUndoTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_replaceundo.moc"
