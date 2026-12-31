// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "Replace" and its undo must tell the truth: when a question comes again, where the old entry
// is, and when an undo is done.

#include "replacetest.h"

#include <QCoreApplication>

#include <unistd.h>

#include <atomic>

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

bool tells(const FileActionResult& result, const char* text)
{
    return result.reason.contains(QLatin1String(text));
}

/// Makes a file with this text, or a folder that has such a file.
bool make(const QByteArray& path, bool isFolder, const QByteArray& text)
{
    return isFolder ? putFolder(path) && put(path + "/x", text) : put(path, text);
}

QByteArray textOf(const QByteArray& path, bool isFolder)
{
    return content(isFolder ? path + "/x" : path);
}

/// The source is on another disk.
void setDisk(bool isDisk)
{
    if (isDisk) {
        FileCalls::setDisks({{from(), 77, false}});
    }
}

} // namespace

class ReplaceResultsTest : public QObject
{
    Q_OBJECT

    Desk m_desk;

    static void ways()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isDisk");
        QTest::newRow("copy") << false << false;
        QTest::newRow("move") << true << false;
        QTest::newRow("move to another disk") << true << true;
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

    // ── The question ───────────────────────────────────────────────────────

    void changeDuringTheQuestionAsksAgain_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isNew");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("how");
        for (const bool isMove : {false, true}) {
            for (const bool isNew : {false, true}) {
                const auto row = [=](bool isFolder, const char* how) {
                    QTest::addRow("%s, %s %s, %s", isMove ? "move" : "copy", isNew ? "new" : "old",
                                  isFolder ? "folder" : "file", how)
                        << isMove << isNew << isFolder << QByteArray(how);
                };
                for (const char* const how : {"another file", "in place", "same time", "same size"}) {
                    row(false, how);
                }
                row(true, "another file");
                row(true, "in place");
            }
        }
    }

    /// The answer is for the two entries that the user saw.
    void changeDuringTheQuestionAsksAgain()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isNew);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, how);
        QVERIFY(make(at("a"), isFolder, "old") && make(from("a"), isFolder, "new"));
        QVERIFY(setTime(at("a"), 1000) && setTime(from("a"), 2000));
        const quint64 id = m_desk.start(isMove);
        const FileConflict first = m_desk.conflict(id);
        QVERIFY(first.question != 0 && first.canReplace);
        const QByteArray path = isNew ? from("a") : at("a");
        const time_t time = isNew ? 2000 : 1000;
        if (how == "another file") {
            QVERIFY(::rename(path.constData(), from("aside").constData()) == 0);
            QVERIFY(make(path, isFolder, isNew ? "new" : "old") && setTime(path, time));
        } else if (isFolder) {
            QVERIFY(put(path + "/later", "work"));
        } else {
            QVERIFY(put(path, how == "same size" ? "1st" : "a long text"));
            QVERIFY(how != "same time" || setTime(path, time));
        }
        m_desk->answer(first.question, FileConflictAnswer::Replace);
        const FileConflict second = m_desk.conflict(id);
        QVERIFY(second.question != 0 && second.question != first.question);
        QCOMPARE(names(trash() + "/files"), List());
        QVERIFY(exists(at("a")) && exists(from("a")));
        // The new answer is for what is there now.
        const QByteArray text = textOf(from("a"), isFolder);
        const QByteArray old = textOf(at("a"), isFolder);
        m_desk->answer(second.question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), NoError);
        QCOMPARE(textOf(at("a"), isFolder), text);
        QCOMPARE(textOf(trashed("a"), isFolder), old);
    }

    /// A call with ids knows its file, so the question does not come again for another one.
    void answerForAnotherFileWithIds()
    {
        QVERIFY(put(at("a"), "new") && putFolder(from("t")) && put(from("t/a"), "old"));
        const quint64 id = m_desk->moveTo({"a"}, idsOf({"a"}), from("t"));
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.question != 0);
        QVERIFY(putAnother(at("a"), "other"));
        m_desk->answer(asked.question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), ChangedSince);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(content(from("t/a")), QByteArray("old"));
    }

    void oldEntryThatIsGoneAtTheClick_data()
    {
        ways();
    }

    /// Another program deletes the old file just before it goes to the trash. The disk does not
    /// tell where it is, and the error must not say that the new one is missing.
    void oldEntryThatIsGoneAtTheClick()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDisk);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        setDisk(isDisk);
        FileCalls::setHook([](const Call& call) {
            if (takesTheOld(call)) {
                clear(at("a"));
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        ENDS(result, ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(trash() + "/files"), List());
        QVERIFY(!m_desk->canUndo());
    }

    /// The old entry changed and went back, and its info file in the trash cannot go away.
    void infoFileIsToldAfterTheQuestionCameAgain()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                putAnother(at("a"), "precious");
            }
            return call.function == "unlinkat" && call.folder == trash() + "/info" ? EIO : 0;
        });
        const quint64 id = m_desk.replace(false);
        QVERIFY(m_desk.conflict(id).question != 0);
        m_desk->cancel(id);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, Canceled);
        QCOMPARE(content(at("a")), QByteArray("precious"));
        const List left = names(trash() + "/info");
        QCOMPARE(left.size(), 1);
        QVERIFY2(result.reason.contains(QString::fromUtf8(left[0])), qPrintable(result.reason));
    }

    /// The user empties the trash, and another program takes the new file away.
    void bothAreGoneAfterAMove()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        setDisk(true);
        FileCalls::setHook([hasName = false](const Call& call) mutable {
            if (givesTheName(call)) {
                hasName = true;
                emptyTheTrash();
            } else if (hasName && call.function == "fsync") {
                ::unlink(at("a").constData());
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        FileCalls::setHook({});
        QCOMPARE(content(at("a")), QByteArray("(no file)"));
        QVERIFY2(!result.reason.contains(QLatin1String("\"a\" is complete")), qPrintable(result.reason));
        QVERIFY2(tells(result, "is not in the trash any more"), qPrintable(result.reason));
    }

    /// The test of the disk for the question can leave its file.
    void testFileOfTheQuestionIsTold()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        QByteArray hidden;
        FileCalls::setHook([&hidden](const Call& call) {
            const bool isTry = isHidden(call.from) && call.folder == desktop();
            if (isTry && call.function == "unlinkat") {
                hidden = call.from;
                return EIO;
            }
            return isTry && call.function == "renameat2" ? EIO : 0;
        });
        const quint64 id = m_desk.start(false);
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.canReplace); // the fault can be over at the answer
        m_desk->answer(asked.question, FileConflictAnswer::Skip);
        const FileActionResult result = m_desk.wait(id);
        FileCalls::setHook({});
        ENDS(result, NoError);
        QVERIFY(!hidden.isEmpty() && exists(at(hidden)));
        QCOMPARE(result.hiddenNames, List{hidden});
        QVERIFY(result.reason.contains(QString::fromUtf8(hidden)));
    }

    void trashWithNoRightCannotReplace()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const QByteArray data = trash().first(trash().lastIndexOf('/'));
        QVERIFY(exists(data) || putFolder(data));
        FileCalls::setLockedFolder(data);
        const quint64 id = m_desk.start(false);
        QVERIFY(!m_desk.conflict(id).canReplace);
        m_desk->cancel(id);
        ENDS(m_desk.wait(id), Canceled);
    }

    // ── The old entry goes to the trash ────────────────────────────────────

    /// A file that comes into the old folder after the answer goes with it.
    void folderThatGetsAFileGoesToTheTrash()
    {
        QVERIFY(make(at("a"), true, "old") && make(from("a"), true, "new"));
        FileCalls::setHook([](const Call& call) {
            if (takesTheOld(call)) {
                put(at("a/later"), "work");
            }
            return 0;
        });
        ENDS(m_desk.wait(m_desk.replace(false)), NoError);
        QCOMPARE(names(at("a")), List{"x"});
        QCOMPARE(names(trashed("a")), (List{"later", "x"}));
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a/later")), QByteArray("work"));
    }

    void renameWithAFalseFault_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isSeen");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, look", isMove ? "move" : "copy") << isMove << true;
            QTest::addRow("%s, look fails", isMove ? "move" : "copy") << isMove << false;
        }
    }

    /// The disk moves the old entry, and reports an error.
    void renameWithAFalseFault()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isSeen);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isSeen, isDone = false](const Call& call) mutable {
            if (takesTheOld(call)) {
                isDone = true;
                ::rename(at("a").constData(), trashed("a").constData());
                return EIO;
            }
            return isDone && !isSeen && isTrashLook(call) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        QVERIFY(m_desk.session().conflicts.isEmpty());
        if (isSeen) {
            ENDS(result, NoError);
            QCOMPARE(content(at("a")), QByteArray("new"));
            ENDS(m_desk.wait(m_desk->undo()), NoError);
            QCOMPARE(content(at("a")), QByteArray("old"));
            return;
        }
        ENDS(result, OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QVERIFY(!result.failures[0].canBeInTrash); // that is for the undo of a copy
        QVERIFY2(tells(result, "It can be in the trash as "), qPrintable(result.reason));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), List());
    }

    void trashThatIsEmptiedIsTold_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFault");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, done", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, fault", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The trash is emptied between the two steps, so no undo can bring the old entry back.
    void trashThatIsEmptiedIsTold()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFault);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isFault](const Call& call) {
            if (givesTheName(call)) {
                emptyTheTrash();
                return isFault ? EIO : 0;
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        QVERIFY(!m_desk->canUndo());
        QCOMPARE(result.error, isFault ? FileActionError::OtherError : FileActionError::NoError);
        QVERIFY2(isFault || tells(result, "The entry that \"a\" replaced is not in the trash any more"),
                 qPrintable(result.reason));
        QVERIFY(!isFault || result.failures[0].replacedState == ReplacedState::NotInTrash);
        // Once is enough.
        QVERIFY2(result.reason.count(QLatin1String("is not in the trash any more")) <= 1, qPrintable(result.reason));
    }

    /// Another program swaps the source just before the last rename of a move.
    void swappedSourceIsTold()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && givesTheName(call)) {
                isDone = true;
                putAnother(from("a"), "other");
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        ENDS(result, ChangedSince);
        QVERIFY2(tells(result, "The other one is in the old folder now, with the name \"a\""),
                 qPrintable(result.reason));
        QCOMPARE(content(from("a")), QByteArray("other"));
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    // ── A complete copy that stays ─────────────────────────────────────────

    void placeInTheTrashIsToldWithTheCopy_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isInPlace");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, saved in place", isMove ? "move" : "copy") << isMove << true;
            QTest::addRow("%s, another file", isMove ? "move" : "copy") << isMove << false;
        }
    }

    /// The old file changes just before it goes, and it cannot come back. The source is gone,
    /// so the copy stays with a number.
    void placeInTheTrashIsToldWithTheCopy()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isInPlace);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        setDisk(isMove);
        FileCalls::setHook([isInPlace, isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                clear(from("a"));
                isInPlace ? put(at("a"), "precious") : putAnother(at("a"), "precious");
            } else if (bringsBack(call)) {
                put(at("a"), "also precious");
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(content(at("a 2")), QByteArray("new"));
        QCOMPARE(content(at("a")), QByteArray("also precious"));
        QCOMPARE(content(trashed("a")), QByteArray("precious"));
        QCOMPARE(result.failures[0].newName, QByteArray("a 2"));
        QCOMPARE(result.failures[0].replacedAt, isInPlace ? trashed("a") : QByteArray());
        QCOMPARE(result.failures[0].replacedState, isInPlace ? ReplacedState::InTrash : ReplacedState::NotTold);
        QVERIFY2(result.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(result.reason));
    }

    /// Another program also takes the hidden copy away. The result still tells the first fault.
    void copyThatIsTakenAwayKeepsTheResult()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isStuck = false, isDone = false](const Call& call) mutable {
            if (givesTheName(call) && !isStuck) {
                isStuck = true;
                clear(from("a"));
                return EROFS;
            }
            if (isStuck && !isDone && call.function == "renameat2" && isHidden(call.from) && call.to == "a") {
                isDone = true;
                putAnother(at(call.from), "other");
            }
            return bringsBack(call) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(false));
        FileCalls::setHook({});
        ENDS(result, SourceMissing);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QVERIFY2(tells(result, "the disk is read-only"), qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, ReplacedState::InTrash);
        QCOMPARE(content(trashed("a")), QByteArray("old"));
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void saveDuringTheUndo_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isDisk");
        QTest::addColumn<QByteArray>("how");
        for (const char* const way : {"copy", "move", "disk"}) {
            for (const char* const how : {"in place", "new file", "backup"}) {
                QTest::addRow("%s, %s", way, how)
                    << (qstrcmp(way, "copy") != 0) << (qstrcmp(way, "disk") == 0) << QByteArray(how);
            }
        }
    }

    /// A program saves the old file directly after it came back. The undo is done then.
    void saveDuringTheUndo()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDisk);
        QFETCH(QByteArray, how);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        setDisk(isDisk);
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        std::atomic<bool> isSaved = false;
        FileCalls::setHook([&isSaved, how, isBack = false](const Call& call) mutable {
            if (isBack && !isSaved) {
                isSaved = true;
                if (how == "backup") {
                    ::rename(at("a").constData(), at("a~").constData());
                }
                how == "new file" ? putAnother(at("a"), "saved") : put(at("a"), "saved");
            }
            isBack = isBack || bringsBack(call);
            return 0;
        });
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        QVERIFY(isSaved);
        ENDS(undone, NoError);
        QCOMPARE(undone.failures.size(), 0);
        QCOMPARE(undone.fileNames, List{"a"});
        QCOMPARE(content(at("a")), QByteArray("saved"));
        QVERIFY(how != "backup" || content(at("a~")) == "old");
        QCOMPARE(content(from("a")), QByteArray("new"));
        // Only the copy that the undo took away is in the trash.
        QCOMPARE(names(trash() + "/files"), isMove ? List() : List{"a 2"});
        QCOMPARE(names(trash() + "/info"), isMove ? List() : List{"a 2.trashinfo"});
        QVERIFY(!m_desk->canUndo());
        ENDS(m_desk.wait(m_desk->undo()), NothingToUndo);
        QCOMPARE(content(at("a")), QByteArray("saved"));
    }

    void swapInTheTrashIsNotDone_data()
    {
        ways();
    }

    /// Another program puts its file at the name in the trash just before the undo takes it.
    void swapInTheTrashIsNotDone()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDisk);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        setDisk(isDisk);
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        FileCalls::setHook([](const Call& call) {
            if (bringsBack(call)) {
                ::rename(trashed("a").constData(), trashed("mine").constData());
                put(trashed("a"), "theirs");
            }
            return 0;
        });
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        ENDS(undone, ChangedSince);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(undone.failures[0].replacedAt, QByteArray());
        QVERIFY2(tells(undone, "Another file has the name now") && !tells(undone, "is not in the trash any more"),
                 qPrintable(undone.reason));
        QCOMPARE(content(at("a")), QByteArray("theirs"));
        QCOMPARE(content(trashed("mine")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QVERIFY(!m_desk->canUndo());
    }

    void undoInAFolderThatIsGone_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isEmptied");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, trash", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, emptied trash", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The disk with the folder and its trash is not mounted. Nobody knows that the old entry is gone.
    void undoOnADiskThatIsAway()
    {
        QVERIFY(putFolder(from("t")) && put(from("t/a"), "old") && put(at("a"), "new"));
        const quint64 id = m_desk->moveTo({"a"}, idsOf({"a"}), from("t"));
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), NoError);
        QVERIFY(::rename(from("t").constData(), from("gone").constData()) == 0 && takeTheTrashAway());
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, FolderUnusable);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QCOMPARE(undone.failures[0].replacedAt, trashed("a"));
        QCOMPARE(content(from("away/files/a")), QByteArray("old"));
    }

    /// No undo step stays, so the result must tell where each old entry is.
    void undoInAFolderThatIsGone()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isEmptied);
        const List all{"a", "b", "c"};
        QVERIFY(putFolder(from("t")) && put(from("t/a"), "old a") && put(from("t/c"), "old c"));
        for (const QByteArray& name : all) {
            QVERIFY(put(at(name), "new"));
        }
        const quint64 id = isMove ? m_desk->moveTo(all, idsOf(all), from("t")) : m_desk->copyTo(all, from("t"));
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        QVERIFY(::rename(from("t").constData(), from("gone").constData()) == 0);
        if (isEmptied) {
            emptyTheTrash();
        }
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, FolderUnusable);
        QVERIFY(!m_desk->canUndo());
        QCOMPARE(undone.fileNames, List());
        QCOMPARE(undone.failures.size(), 2);
        for (int i = 0; i < 2; ++i) {
            const FileActionFailure& failure = undone.failures[i];
            const QByteArray name = i == 0 ? "a" : "c";
            QCOMPARE(failure.fileName, name);
            QCOMPARE(failure.error, FileActionError::FolderUnusable);
            QCOMPARE(failure.outcome, FileOutcome::Unchanged);
            QCOMPARE(failure.replacedAt, isEmptied ? QByteArray() : trashed(name));
            QCOMPARE(failure.replacedState, isEmptied ? ReplacedState::NotInTrash : ReplacedState::InTrash);
            QVERIFY2(failure.reason.contains(QLatin1String("The entry that it replaced ")), qPrintable(failure.reason));
            QVERIFY(isEmptied || content(trashed(name)) == "old " + name);
        }
        QCOMPARE(names(from("gone")), all);
    }

    /// The target folder moves before the source goes, so both entries stay.
    void undoAfterTheFolderMovedInTheCall()
    {
        QVERIFY(putFolder(from("t")) && put(from("t/a"), "old") && put(at("a"), "new"));
        FileCalls::setDisks({{desktop(), 77, false}});
        FileCalls::setHook([isDone = false](const Call&) mutable {
            if (!isDone && content(from("t/a")) == "new") {
                isDone = true;
                ::rename(from("t").constData(), from("gone").constData());
            }
            return 0;
        });
        const quint64 id = m_desk->moveTo({"a"}, idsOf({"a"}), from("t"));
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from("gone/a")), QByteArray("new"));
        QCOMPARE(content(at("a")), QByteArray("new"));
        QVERIFY(m_desk->canUndo());
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, FolderUnusable);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedAt, trashed("a"));
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::InTrash);
        QVERIFY(!undone.failures[0].isInTrash); // that value is about the new entry
        QCOMPARE(content(trashed("a")), QByteArray("old"));
    }

    void undoWhileTheTrashIsEmptied_data()
    {
        QTest::addColumn<bool>("isHidden");
        // On a full disk, the entry goes at its own name.
        QTest::newRow("full disk") << false;
        QTest::newRow("hidden name") << true;
    }

    /// `emptyTrash()` deletes the old entry at that moment, so nobody must trust in its path. It
    /// can stay after a stop, so nobody must say that it is gone.
    void undoWhileTheTrashIsEmptied()
    {
        QFETCH(bool, isHidden);
        QVERIFY(putFolder(at("a")) && put(at("a/x"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(false)), NoError);
        QVERIFY(putAnother(at("a"), "precious"));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<bool> isHeld = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.from == "x" && !isHeld.exchange(true)) {
                reached.release();
                goOn.acquire();
            }
            if (isHidden) {
                return 0;
            }
            return call.function == "linkat" || (call.function == "openat" && !call.to.isEmpty()) ? ENOSPC : 0;
        });
        const quint64 emptied = m_desk.session().actions.startEmpty();
        const bool isReached = waitFor(reached);
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        goOn.release();
        QVERIFY(isReached);
        ENDS(m_desk.wait(emptied), NoError);
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedAt, trashed("a"));
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QVERIFY2(tells(undone, "can be in the trash as "), qPrintable(undone.reason));
        QCOMPARE(content(at("a")), QByteArray("precious"));
    }

    void hiddenOldEntryHasNoPath_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isDeleted");
        QTest::newRow("copy, stays hidden") << false << false;
        QTest::newRow("move, stays hidden") << true << false;
        QTest::newRow("move, deleted later") << true << true;
    }

    /// `emptyTrash()` gave the old entry a hidden name, and could not delete it. With another info
    /// file at its name, the entry never gets it back. The next `emptyTrash()` can delete it.
    void hiddenOldEntryHasNoPath()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDeleted);
        QVERIFY(putFolder(at("a")) && put(at("a/x"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        const QByteArray info = trash() + "/info/a.trashinfo";
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == "unlinkat" && call.from == "x";
            return isIt && put(info, "of another program") ? EIO : 0;
        });
        QVERIFY(m_desk.session().actions.empty().error != FileActionError::NoError);
        FileCalls::setHook({});
        QVERIFY(::unlink(info.constData()) == 0);
        if (isDeleted) {
            ENDS(m_desk.session().actions.empty(), NoError);
        }
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedAt, QByteArray());
        QCOMPARE(undone.failures[0].replacedState, isDeleted ? ReplacedState::NotInTrash : ReplacedState::CanBeInTrash);
        QCOMPARE(tells(undone, " is not at its name in the trash just now"), !isDeleted);
        QCOMPARE(tells(undone, " is not in the trash any more"), isDeleted);
        QCOMPARE(content(at("a")), QByteArray("new"));
    }

    /// The way back fails, and `emptyTrash()` hides the entry directly after that. Its info file
    /// must stay, and nobody must say that it left the trash.
    void entryThatIsHiddenAfterAFault()
    {
        QVERIFY(put(at("a"), "old"));
        ENDS(m_desk.wait(m_desk->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        QSemaphore isReached;
        QSemaphore canHide;
        QSemaphore isHiddenNow;
        QSemaphore isOver;
        std::atomic<int> step = 0;
        std::atomic<bool> isPut = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isInTrash = call.folder == trash() + "/files";
            if (step == 0 && call.function == "renameat2" && isInTrash && call.from == "a") {
                step = 1;
                isReached.release();
                canHide.acquire();
            } else if (step == 1 && bringsBack(call)) {
                step = 2;
                return EIO;
            } else if (step == 2 && call.function == "statx" && isInTrash && call.from == "a") {
                step = 3;
                isPut = put(at("a"), "saved");
                canHide.release();
                isHiddenNow.acquire();
            } else if (step == 3 && call.function == "statx" && isInTrash && TransferTest::isHidden(call.from)) {
                step = 4;
                isHiddenNow.release();
                isOver.acquire();
            }
            return 0;
        });
        const quint64 emptied = m_desk.session().actions.startEmpty();
        const bool hasReached = waitFor(isReached);
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        const int last = step;
        canHide.release();
        isHiddenNow.release();
        const bool hasInfo = exists(trash() + "/info/a.trashinfo");
        isOver.release();
        const FileActionResult end = m_desk.wait(emptied);
        QVERIFY(hasReached && isPut);
        QCOMPARE(last, 4);
        QVERIFY2(!tells(undone, "any more"), qPrintable(undone.reason));
        QVERIFY(hasInfo);
        ENDS(end, NoError);
        QCOMPARE(content(at("a")), QByteArray("saved"));
    }

    void oldFolderThatIsPartlyGone_data()
    {
        ways();
    }

    /// `emptyTrash()` failed in the old folder. The new entry is complete after the undo.
    void oldFolderThatIsPartlyGone()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDisk);
        QVERIFY(putFolder(at("a")) && put(at("a/x"), "x") && put(at("a/y"), "y") && put(from("a"), "new"));
        setDisk(isDisk);
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        FileCalls::setHook([count = 0](const Call& call) mutable {
            const bool isFile = call.function == "unlinkat" && (call.from == "x" || call.from == "y");
            return isFile && ++count == 2 ? EIO : 0;
        });
        QVERIFY(m_desk.session().actions.empty().error != FileActionError::NoError);
        FileCalls::setHook({});
        QCOMPARE(names(trashed("a")).size(), 1);
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, PartlyRemoved);
        QCOMPARE(undone.failures.size(), 1);
        QVERIFY(undone.failures[0].isPartial);
        QCOMPARE(undone.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(undone.failures[0].newName, isMove ? QByteArray("a") : QByteArray());
        QCOMPARE(undone.failures[0].isNewComplete, isMove);
        QCOMPARE(undone.failures[0].replacedAt, QByteArray());
        QCOMPARE(names(at("a")).size(), 1);
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    void trashThatIsAnotherPlace_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isLink");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, link", isMove ? "move" : "copy") << isMove << true;
            QTest::addRow("%s, file", isMove ? "move" : "copy") << isMove << false;
        }
    }

    /// The library brings nothing back from a trash that is a link, but the old file is still at its
    /// path. With a file in place of the trash, no look tells where the old one is. The undo changes
    /// nothing in both cases.
    void trashThatIsAnotherPlace()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isLink);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        const QByteArray moved = from("moved");
        if (isLink) {
            QVERIFY(::rename(trash().constData(), moved.constData()) == 0 && putLink(trash(), moved));
        } else {
            QVERIFY(blockTrash());
        }
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        const QByteArray left = content(trashed("a"));
        QVERIFY(::unlink(trash().constData()) == 0);
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(undone.failures[0].replacedAt, trashed("a"));
        QCOMPARE(undone.failures[0].replacedState, isLink ? ReplacedState::InTrash : ReplacedState::CanBeInTrash);
        QVERIFY2(tells(undone, " cannot be a trash: ") == isLink, qPrintable(undone.reason));
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(from("a")), QByteArray(isMove ? "(no file)" : "new"));
        QCOMPARE(left, QByteArray(isLink ? "old" : "(no file)"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    ReplaceResultsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_replaceresults.moc"
