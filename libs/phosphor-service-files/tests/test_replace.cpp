// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "Replace": the old entry goes to the trash, and nothing is deleted. FileCalls plays
// the other program and the bad disk.

#include "replacetest.h"

#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include <QCoreApplication>
#include <QFile>

#include <unistd.h>

#include <atomic>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace ReplaceTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

QByteArray mountList()
{
    QFile file(QStringLiteral("/proc/self/mountinfo"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class ReplaceFilesTest : public QObject
{
    Q_OBJECT

    Desk m_desk;

    /// The first question comes again, and nothing changed but for the file of the
    /// other program. The call ends with a cancel.
    void asksAgain(quint64 id)
    {
        QVERIFY(m_desk.conflict(id).question != 0);
        m_desk->cancel(id);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, Canceled);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(result.hiddenNames, List());
        QVERIFY(exists(from("a")));
        QVERIFY(!m_desk->canUndo());
    }

    static void bothWays()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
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

    void oldEntryGoesToTheTrash_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("kinds");
        for (const bool isMove : {false, true}) {
            for (const char* const kinds : {"ff", "fd", "df", "dd", "lf", "fl"}) {
                QTest::addRow("%s %s", isMove ? "move" : "copy", kinds) << isMove << QByteArray(kinds);
            }
        }
    }

    /// Also a folder on a folder: the old one goes as a whole, with no merge.
    void oldEntryGoesToTheTrash()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, kinds);
        const auto make = [](char kind, const QByteArray& path, const QByteArray& text) {
            switch (kind) {
            case 'd':
                return putFolder(path) && put(path + '/' + text, text);
            case 'l':
                return putLink(path, text);
            default:
                return put(path, text);
            }
        };
        const auto is = [](char kind, const QByteArray& path, const QByteArray& text) {
            switch (kind) {
            case 'd':
                return names(path) == List{text} && content(path + '/' + text) == text;
            case 'l':
                return linkText(path) == text;
            default:
                return content(path) == text;
            }
        };
        QVERIFY(make(kinds[0], at("a"), "old") && make(kinds[1], from("a"), "new"));
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(names(desktop()), List{"a"});
        QVERIFY(is(kinds[1], at("a"), "new"));
        QVERIFY(is(kinds[0], trashed("a"), "old"));
        QCOMPARE(names(from()), isMove ? List() : List{"a"});

        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, NoError);
        QCOMPARE(names(desktop()), List{"a"});
        QVERIFY(is(kinds[0], at("a"), "old"));
        QVERIFY(is(kinds[1], from("a"), "new"));
        QCOMPARE(names(trash() + "/files").size(), isMove ? 0 : 1);
    }

    /// A scan between the two renames shows no file with the name. So the name comes back as a new row, and the
    /// progress must not tell it as a new one.
    void nameIsGoneForAMoment()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new") && put(from("b"), "new"));
        DesktopFolderModel model;
        QTRY_VERIFY_WITH_TIMEOUT(model.rowOf("a") >= 0, kTimeoutMs);
        QSignalSpy progress(m_desk.operator->(), &FileActions::transferProgress);
        Gate gate;
        gate.hold(givesTheName);
        const quint64 id = m_desk.start(false, {"a", "b"});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const bool isReached = waitFor(gate.reached);
        const bool isGone = QTest::qWaitFor(
            [&model] {
                return model.rowOf("a") < 0;
            },
            kTimeoutMs);
        gate.goOn.release();
        QVERIFY(isReached && isGone);
        ENDS(m_desk.wait(id), NoError);
        QTRY_VERIFY_WITH_TIMEOUT(model.rowOf("a") >= 0 && model.rowOf("b") >= 0, kTimeoutMs);
        List told;
        for (const QList<QVariant>& signal : std::as_const(progress)) {
            const QByteArray name = signal.at(0).value<FileTransferProgress>().firstNewName;
            if (!name.isEmpty() && !told.contains(name)) {
                told.append(name);
            }
        }
        QCOMPARE(told, List{"b"});
    }

    void answerForAll()
    {
        for (const char* const name : {"a", "b", "c"}) {
            QVERIFY(put(at(name), "old") && put(from(name), "new"));
        }
        const quint64 id = m_desk.start(false, {"a", "b", "c"});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(content(at("c")), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), (List{"a", "b", "c"}));
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        ENDS(undone, NoError);
        QCOMPARE(undone.fileNames, (List{"a", "b", "c"}));
        QCOMPARE(content(at("c")), QByteArray("old"));
    }

    /// The second file replaces the first one. The undo goes backwards.
    void sameNameTwiceInOneCall()
    {
        QVERIFY(put(at("a"), "0") && putFolder(from("1")) && putFolder(from("2")) && put(from("1/a"), "1")
                && put(from("2/a"), "2"));
        const quint64 id = m_desk.start(true, {"1/a", "2/a"});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
        ENDS(m_desk.wait(id), NoError);
        QCOMPARE(content(at("a")), QByteArray("2"));
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("0"));
        QCOMPARE(content(from("1/a")), QByteArray("1"));
        QCOMPARE(content(from("2/a")), QByteArray("2"));
    }

    void testFileThatIsReplacedStays_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<int>("before");
        QTest::addColumn<int>("error");
        for (const int error : {0, EIO}) {
            const char* const end = error ? ", failed rename" : "";
            QTest::addRow("copy%s", end) << false << 0 << error;
            QTest::addRow("move, in the folder%s", end) << true << 0 << error;
            QTest::addRow("move, between the folders%s", end) << true << 1 << error;
        }
    }

    void testFileThatIsReplacedStays()
    {
        QFETCH(bool, isMove);
        QFETCH(int, before);
        QFETCH(int, error);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        ReplacedTestFile other;
        const quint64 id = m_desk.start(isMove);
        const quint64 question = m_desk.conflict(id).question; // it tries a rename too
        other.watch(before, error);
        m_desk->answer(question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        QVERIFY(other.isThere());
        ENDS(result, OtherError);
        QCOMPARE(other.folder, before ? from() : desktop());
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()).size() + names(from()).size(), 3);
        QCOMPARE(names(trash() + "/files"), List());
    }

    void oldEntryThatChangedAsksAgain_data()
    {
        bothWays();
    }

    void oldEntryThatChangedAsksAgain()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const quint64 id = m_desk.start(isMove, {"a"});
        const FileConflict first = m_desk.conflict(id);
        QVERIFY(putAnother(at("a"), "precious work"));
        m_desk->answer(first.question, FileConflictAnswer::Replace);
        const FileConflict second = m_desk.conflict(id);
        QVERIFY(second.question != 0 && second.question != first.question);
        QCOMPARE(second.existing.size, qint64(13));
        QCOMPARE(content(at("a")), QByteArray("precious work"));
        m_desk->answer(second.question, FileConflictAnswer::Skip);
        QCOMPARE(m_desk.wait(id).skipped, List{from("a")});
    }

    void changeInPlaceAsksAgain_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isNew");
        QTest::addColumn<bool>("isFolder");
        for (const bool isMove : {false, true}) {
            for (const bool isNew : {false, true}) {
                for (const bool isFolder : {false, true}) {
                    QTest::addRow("%s, %s %s", isMove ? "move" : "copy", isNew ? "new" : "old",
                                  isFolder ? "folder" : "file")
                        << isMove << isNew << isFolder;
                }
            }
        }
    }

    /// The entry is the same one with the same size, and only its time tells of the change.
    void changeInPlaceAsksAgain()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isNew);
        QFETCH(bool, isFolder);
        const QByteArray in = isFolder ? "/x" : "";
        QVERIFY(!isFolder || (putFolder(at("a")) && putFolder(from("a"))));
        QVERIFY(put(at("a") + in, "old") && put(from("a") + in, "new"));
        QVERIFY(setTime(at("a"), 1000) && setTime(from("a"), 1000));
        const quint64 id = m_desk.start(isMove);
        const quint64 question = m_desk.conflict(id).question;
        QVERIFY(setTime(isNew ? from("a") : at("a"), 2000));
        m_desk->answer(question, FileConflictAnswer::Replace);
        asksAgain(id);
        QCOMPARE(content(at("a") + in), QByteArray("old"));
        QCOMPARE(content(from("a") + in), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void newEntryIsCompleteBeforeTheOldGoes()
    {
        QVERIFY(put(at("a"), "old") && putFolder(from("a/in")) && put(from("a/in/x"), "new"));
        bool isComplete = false;
        int syncs = 0;
        FileCalls::setHook([&](const Call& call) {
            syncs += call.function == "fsync" ? 1 : 0;
            if (takesTheOld(call)) {
                for (const QByteArray& name : names(desktop())) {
                    isComplete = isComplete || (isHidden(name) && content(at(name + "/in/x")) == "new" && syncs == 3);
                }
            }
            return 0;
        });
        ENDS(m_desk.wait(m_desk.replace(false)), NoError);
        QVERIFY(isComplete);
    }

    // ── Faults ─────────────────────────────────────────────────────────────

    void faultChangesNothing_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("fault");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, name", isMove ? "move" : "copy") << isMove << QByteArray("name");
        }
        QTest::newRow("copy, sync") << false << QByteArray("sync");
    }

    void faultChangesNothing()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, fault);
        QVERIFY(putFolder(at("a")) && put(at("a/old"), "old") && put(from("a"), "new"));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            const bool isIt = !isDone && (fault == "name" ? givesTheName(call) : call.function == "fsync");
            isDone = isDone || isIt;
            return isIt ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        ENDS(result, OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a/old")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(!m_desk->canUndo());
    }

    // ── No trash ───────────────────────────────────────────────────────────

    void questionTellsIfReplaceIsPossible_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("place");
        QTest::addColumn<FileActionError>("error");
        for (const bool isMove : {false, true}) {
            for (const bool isFolder : {false, true}) {
                const auto row = [=](const char* place, FileActionError error) {
                    QTest::addRow("%s, %s, %s", isMove ? "move" : "copy", isFolder ? "folder" : "file", place)
                        << isMove << isFolder << QByteArray(place) << error;
                };
                row("trash that is not made", FileActionError::NoError);
                row("trash of a disk", FileActionError::NoError);
                row("no trash", FileActionError::NoTrash);
                row("no right to make a trash", FileActionError::NoTrash);
                row("unknown disk", FileActionError::NoTrash);
                row("network disk", FileActionError::NoTrash);
                row("no safe rename", FileActionError::NotSupported);
            }
        }
    }

    /// The app offers "Replace" only with `canReplace`. An answer that comes nevertheless
    /// changes nothing. The question itself makes no trash.
    void questionTellsIfReplaceIsPossible()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, place);
        QFETCH(FileActionError, error);
        const QByteArray in = isFolder ? "/in/x" : "";
        QVERIFY(!isFolder || (putFolder(at("a/in")) && putFolder(from("a/in"))));
        QVERIFY(put(at("a") + in, "old") && put(from("a") + in, "new"));
        if (place == "no trash") {
            QVERIFY(blockTrash());
        } else if (place == "no right to make a trash") {
            FileCalls::setLockedFolder(trash().first(trash().lastIndexOf('/')));
        } else if (place.endsWith("disk")) {
            FileCalls::setDisks({{desktop(), 77, false}});
            if (place != "unknown disk") {
                s_guard->setDisks({{s_guard->desktop(), 77, place == "network disk" ? "nfs4" : "ext4"}});
            }
        }
        FileCalls::setHook([=](const Call& call) {
            return place == "no safe rename" && call.function == "renameat2" ? EINVAL : 0;
        });
        const quint64 id = m_desk.start(isMove);
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.question != 0);
        QCOMPARE(asked.canReplace, error == FileActionError::NoError);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(exists(trash()), place == "no trash");
        m_desk->answer(asked.question, FileConflictAnswer::Replace, true);
        const FileActionResult result = m_desk.wait(id);
        QVERIFY2(result.error == error, qPrintable(result.reason));
        if (error == FileActionError::NoError) {
            QCOMPARE(content(at("a") + in), QByteArray("new"));
            return;
        }
        QVERIFY2(result.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a") + in), QByteArray("old"));
        QCOMPARE(content(from("a") + in), QByteArray("new"));
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QVERIFY(!m_desk->canUndo());
    }

    void faultDuringTheQuestion_data()
    {
        bothWays();
    }

    /// The disk has a fault during the question, which can be over at the answer. What the
    /// check could not remove is told at the end.
    void faultDuringTheQuestion()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        std::atomic<bool> isBad = true;
        FileCalls::setHook([&isBad](const Call& call) {
            return isBad && call.function == "unlinkat" && call.folder == desktop() ? EIO : 0;
        });
        const quint64 id = m_desk.start(isMove);
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.canReplace);
        List left = names(desktop());
        QVERIFY(left.removeOne("a"));
        QCOMPARE(left.size(), 1);
        isBad = false;
        m_desk->answer(asked.question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, NoError);
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(result.hiddenNames, left);
        QVERIFY2(result.reason.contains(QString::fromUtf8(left[0])), qPrintable(result.reason));
    }

    void trashThatFailsAtTheClick_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("fault");
        for (const bool isMove : {false, true}) {
            for (const bool isFolder : {false, true}) {
                for (const char* const fault :
                     {"no room", "info file", "no right", "folder", "rename", "other mount", "gone", "gone later"}) {
                    QTest::addRow("%s, %s, %s", isMove ? "move" : "copy", isFolder ? "folder" : "file", fault)
                        << isMove << isFolder << QByteArray(fault);
                }
            }
        }
    }

    /// The question told that "Replace" is possible, and then the trash fails.
    void trashThatFailsAtTheClick()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, fault);
        const QByteArray in = isFolder ? "/in/x" : "";
        QVERIFY(!isFolder || (putFolder(at("a/in")) && putFolder(from("a/in"))));
        QVERIFY(put(at("a") + in, "old") && put(from("a") + in, "new"));
        const quint64 id = m_desk.start(isMove);
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.canReplace);
        QVERIFY(fault != "gone" || blockTrash());
        FileCalls::setHook([=, isBlocked = false](const Call& call) mutable {
            const bool isInfo = call.function == "openat" && call.to.endsWith(".trashinfo");
            const bool isMake = call.function == "mkdirat" && !call.folder.startsWith(desktop()) && !isHidden(call.to);
            if (fault == "gone later" && !isBlocked && call.function == "renameat2" && isHidden(call.from)) {
                isBlocked = true;
                blockTrash();
            }
            return fault == "no room" && isInfo               ? ENOSPC
                : fault == "info file" && isInfo              ? EIO
                : fault == "no right" && isMake               ? EACCES
                : fault == "folder" && isMake                 ? EIO
                : fault == "rename" && takesTheOld(call)      ? EIO
                : fault == "other mount" && takesTheOld(call) ? EXDEV
                                                              : 0;
        });
        m_desk->answer(asked.question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        QVERIFY2(result.error
                     == (fault == "no room"      ? FileActionError::DiskFull
                             : fault == "rename" ? FileActionError::OtherError
                                                 : FileActionError::NoTrash),
                 qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.hiddenNames, List());
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a") + in), QByteArray("old"));
        QCOMPARE(content(from("a") + in), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), List());
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QVERIFY(!m_desk->canUndo());
    }

    /// The question is on its way to this thread when the user cancels.
    void noQuestionComesAfterACancel()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "statx" && call.from == "a" && call.folder == desktop();
        });
        const quint64 id = m_desk.start(false, {"a"});
        const bool isReached = waitFor(gate.reached);
        gate.goOn.release();
        QVERIFY(isReached);
        FileCalls::waitUntilThreadWaits("file-transfer");
        m_desk->cancel(id);
        ENDS(m_desk.wait(id), Canceled);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    /// The look at the disk finds a safe rename, and the copy then finds none.
    void safeRenameThatGoesAway()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        // The question and the answer try it too.
        FileCalls::setHook([tries = 0](const Call& call) mutable {
            const bool isTry = call.function == "renameat2" && isHidden(call.from) && isHidden(call.to);
            return isTry && ++tries > 2 ? EINVAL : 0;
        });
        const quint64 id = m_desk.start(false);
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.canReplace);
        m_desk->answer(asked.question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, NotSupported);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void cancelLeavesTheOldAtItsName_data()
    {
        bothWays();
    }

    /// The cancel comes at the last try of a rename, just before the old entry goes.
    void cancelLeavesTheOldAtItsName()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const quint64 id = m_desk.start(isMove);
        const quint64 question = m_desk.conflict(id).question;
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<int> moves = 0;
        FileCalls::setHook([&, tries = 0](const Call& call) mutable {
            moves += takesTheOld(call) ? 1 : 0;
            if (call.function == "renameat2" && isHidden(call.from) && isHidden(call.to) && ++tries == 2) {
                reached.release();
                goOn.acquire();
            }
            return 0;
        });
        m_desk->answer(question, FileConflictAnswer::Replace);
        const bool isReached = waitFor(reached);
        m_desk->cancel(id);
        goOn.release();
        QVERIFY(isReached);
        ENDS(m_desk.wait(id), Canceled);
        QCOMPARE(moves, 0);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    /// The subvolumes of btrfs are on one mount. The kernel looks at the name first,
    /// and only then it says that a rename cannot do it.
    void oneMountWithTwoDisks()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setDisks({{from(), 77, true}});
        ENDS(m_desk.wait(m_desk.replace(true)), NoError);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(names(from()), List());
        QCOMPARE(content(trashed("a")), QByteArray("old"));
    }

    void laterEntryNeedsTheOldOne_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("later");
        for (const bool isMove : {false, true}) {
            for (const char* const later : {"a/in/b", "a/b", "link/b", "a"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", later) << isMove << QByteArray(later);
            }
        }
    }

    /// The call takes a file out of the old folder later, or the old folder itself.
    /// So the old folder cannot go now.
    void laterEntryNeedsTheOldOne()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, later);
        QVERIFY(putFolder(at("a/in")) && put(at("a/in/b"), "precious") && put(at("a/b"), "precious")
                && putLink(at("link"), at("a/in")) && put(from("a"), "new") && put(from("c"), "c"));
        const List paths = {from("a"), from("c"), at(later)};
        const quint64 id = isMove ? m_desk->moveHere(paths) : m_desk->copyHere(paths);
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, NeedsReplaced);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("a"));
        const QString name = QLatin1Char('"') + QString::fromUtf8(later.last(1)) + QLatin1Char('"');
        QVERIFY2(result.reason.contains(name) && result.reason.endsWith(QLatin1String("Nothing changed")),
                 qPrintable(result.reason));
        // The old folder is there, and the later entry is done.
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(content(at("c")), QByteArray("c"));
        QVERIFY(exists(at("a/in")));
        QCOMPARE(names(trash() + "/files"), List());
        if (later != "a") {
            QCOMPARE(content(at("b")), QByteArray("precious"));
        } else {
            QCOMPARE(content(at(isMove ? "a/b" : "a 2/b")), QByteArray("precious"));
        }
    }

    /// The entries of one folder do not follow each other. The reason names the first one of all, which is
    /// not in the first folder of the call.
    void firstLaterEntryIsNamed()
    {
        QVERIFY(putFolder(at("a/in")) && put(at("a/in/k"), "k") && put(at("a/in/m"), "m") && put(at("a/z"), "z")
                && put(at("a/y"), "y") && put(from("a"), "new"));
        for (const List& later : {List{at("a/z"), at("a/in/m")}, List{at("a/in/gone"), at("a/z"), at("a/in/m")}}) {
            const quint64 id = m_desk->copyHere(List{at("a/in/k"), at("a/y"), from("a")} + later);
            m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
            const FileActionResult result = m_desk.wait(id);
            ENDS(result, NeedsReplaced);
            QVERIFY2(result.reason.contains(QLatin1String("\"z\"")), qPrintable(result.reason));
            clear(at("y"));
            clear(at("k"));
            clear(at("z"));
            clear(at("m"));
        }
    }

    /// Nobody can tell if the folder of the later entry is in the old one.
    void laterFolderThatCannotBeSeen()
    {
        QVERIFY(putFolder(at("a")) && put(at("a/x"), "precious") && putFolder(from("other"))
                && put(from("other/b"), "b") && put(from("a"), "new"));
        const quint64 id = m_desk->copyHere(pathsOf({"a", "other/b"}));
        const quint64 question = m_desk.conflict(id).question;
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.from == ".." && call.folder == from("other") ? EIO : 0;
        });
        m_desk->answer(question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        FileCalls::setHook({});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("a"));
        QCOMPARE(result.failures[0].error, FileActionError::OtherError);
        QVERIFY2(result.reason.contains(QLatin1String("cannot be checked")), qPrintable(result.reason));
        QCOMPARE(content(at("a/x")), QByteArray("precious"));
    }

    /// The call never takes this entry, so it needs nothing.
    void laterEntryWithNoNameNeedsNothing()
    {
        for (const List& later : {List{at("a/..")}, List{at("a/gone"), at("a/..")}}) {
            m_desk.begin(*s_guard);
            QVERIFY(putFolder(at("a")) && put(at("a/x"), "old") && put(from("a"), "new"));
            const quint64 id = m_desk->copyHere(List{from("a")} + later);
            m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
            const FileActionResult result = m_desk.wait(id);
            QCOMPARE(result.failures.size(), later.size());
            QCOMPARE(result.failures.last().fileName, at("a/.."));
            QCOMPARE(content(at("a")), QByteArray("new"));
        }
    }

    /// The first later entry of the old folder is gone, and the next one needs it. With only the
    /// first one, nothing needs it.
    void missingLaterEntryNeedsNothing()
    {
        for (const bool hasNext : {false, true}) {
            m_desk.begin(*s_guard);
            QVERIFY(putFolder(at("a")) && put(at("a/m"), "m") && put(at("a/z"), "z") && put(from("a"), "new"));
            const List later = hasNext ? List{at("a/m"), at("a/z")} : List{at("a/m")};
            const quint64 id = m_desk->copyHere(List{from("a")} + later);
            const quint64 question = m_desk.conflict(id).question;
            QVERIFY(::unlink(at("a/m").constData()) == 0);
            m_desk->answer(question, FileConflictAnswer::Replace);
            // The old folder changed, so the question comes again.
            m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
            const FileActionResult result = m_desk.wait(id);
            QCOMPARE(content(at("a")) == "new", !hasNext);
            QCOMPARE(result.failures.size(), hasNext ? 2 : 1);
            QCOMPARE(result.failures[0].error,
                     hasNext ? FileActionError::NeedsReplaced : FileActionError::SourceMissing);
        }
    }

    /// While the question waits, the folder of the later entry becomes a link into the old folder.
    void folderOfALaterEntryChanges()
    {
        QVERIFY(putFolder(at("a/in")) && put(at("a/in/b"), "precious") && putFolder(from("other"))
                && put(from("other/b"), "b") && put(from("a"), "new"));
        const quint64 id = m_desk->copyHere(pathsOf({"a", "other/b"}));
        const quint64 question = m_desk.conflict(id).question;
        QVERIFY(::rename(from("other").constData(), from("away").constData()) == 0
                && putLink(from("other"), at("a/in")));
        m_desk->answer(question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), NeedsReplaced);
        QCOMPARE(content(at("a/in/b")), QByteArray("precious"));
        QCOMPARE(content(at("b")), QByteArray("precious"));
    }

    void lookAtLaterEntriesIsShort_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFolder");
        for (const bool isMove : {false, true}) {
            for (const bool isFolder : {false, true}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", isFolder ? "folders" : "files") << isMove << isFolder;
            }
        }
    }

    /// The number of calls for each entry does not grow with the number of the entries.
    void lookAtLaterEntriesIsShort()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        const auto callsForEach = [&](int count) {
            m_desk.begin(*s_guard);
            List all;
            for (int i = 0; i < count; ++i) {
                const QByteArray name = QByteArray::number(i);
                const bool isMade = isFolder ? putFolder(at(name)) && putFolder(from(name))
                                             : put(at(name), "old") && put(from(name), "new");
                all += isMade ? List{name} : List();
            }
            std::atomic<int> calls = 0;
            FileCalls::setHook([&](const Call& call) {
                calls += call.function == "statx" || call.function == "openat" ? 1 : 0;
                return 0;
            });
            const quint64 id = m_desk.start(isMove, all);
            m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace, true);
            const FileActionResult result = m_desk.wait(id);
            FileCalls::setHook({});
            return result.error == FileActionError::NoError && all.size() == count ? calls / count : -1;
        };
        int few = 0;
        int many = 0;
        // After a mount of another program, the worker looks at each entry. Then the count tells nothing.
        for (int attempt = 0; attempt < 5; ++attempt) {
            const QByteArray mounts = mountList();
            few = callsForEach(10);
            many = callsForEach(100);
            if (mountList() == mounts) {
                break;
            }
        }
        QVERIFY(few > 0 && many > 0);
        QVERIFY2(many <= few + 5, qPrintable(QStringLiteral("%1 and %2 calls").arg(few).arg(many)));
    }

    /// Only the old entry counts, and not another name of the same file.
    void laterEntryWithASecondHardLink()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new")
                && ::link(at("a").constData(), from("b").constData()) == 0);
        const quint64 id = m_desk->moveHere(pathsOf({"a", "b"}));
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), NoError);
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(at("b")), QByteArray("old"));
    }

    void entryInTheFolderToReplace_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("path");
        for (const bool isMove : {false, true}) {
            const char* const way = isMove ? "move" : "copy";
            QTest::addRow("%s, first level", way) << isMove << QByteArray("a/a");
            QTest::addRow("%s, deep", way) << isMove << QByteArray("a/in/a");
            QTest::addRow("%s, through a link", way) << isMove << QByteArray("link/a");
        }
    }

    void entryInTheFolderToReplace()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, path);
        QVERIFY(putFolder(at("a/in")) && put(at("a/a"), "1") && put(at("a/in/a"), "2")
                && putLink(at("link"), at("a/in")));
        const quint64 id = isMove ? m_desk->moveHere({at(path)}) : m_desk->copyHere({at(path)});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, InsideReplaced);
        QVERIFY2(result.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QCOMPARE(names(desktop()), (List{"a", "link"}));
        QCOMPARE(content(at("a/a")), QByteArray("1"));
        QCOMPARE(content(at("a/in/a")), QByteArray("2"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void swapAfterTheAnswerAsksAgain_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<int>("look");
        for (const bool isMove : {false, true}) {
            for (const int look : {1, 2}) {
                QTest::addRow("%s, %d", isMove ? "move" : "copy", look) << isMove << look;
            }
        }
    }

    /// Another program saves the old file again, before the first or the second call that
    /// names it after the answer.
    void swapAfterTheAnswerAsksAgain()
    {
        QFETCH(bool, isMove);
        QFETCH(int, look);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const quint64 id = m_desk.start(isMove);
        const quint64 question = m_desk.conflict(id).question;
        FileCalls::setHook([look, count = 0](const Call& call) mutable {
            if (call.folder == desktop() && call.from == "a" && ++count == look) {
                putAnother(at("a"), "precious");
            }
            return 0;
        });
        m_desk->answer(question, FileConflictAnswer::Replace);
        asksAgain(id);
        QCOMPARE(content(at("a")), QByteArray("precious"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    /// The copy that did not get the name cannot go away, and the user cancels the
    /// question that came again.
    void hiddenCopyIsToldAfterTheQuestionCameAgain()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        QByteArray hidden;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                putAnother(at("a"), "precious");
            }
            if (call.function == "unlinkat" && isHidden(call.from) && content(at(call.from)) == "new") {
                hidden = call.from;
                return EIO;
            }
            return 0;
        });
        const quint64 id = m_desk.replace(false);
        QVERIFY(m_desk.conflict(id).question != 0);
        m_desk->cancel(id);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, Canceled);
        QVERIFY(!hidden.isEmpty() && exists(at(hidden)));
        QCOMPARE(result.hiddenNames, List{hidden});
        QVERIFY(result.reason.contains(QString::fromUtf8(hidden)));
        QCOMPARE(content(at("a")), QByteArray("precious"));
    }

    void oldFolderThatCannotBeChecked_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<int>("fault");
        QTest::addColumn<FileActionError>("error");
        for (const bool isMove : {false, true}) {
            const char* const way = isMove ? "move" : "copy";
            QTest::addRow("%s, no right", way) << isMove << EACCES << FileActionError::NoPermission;
            QTest::addRow("%s, a part is gone", way) << isMove << ENOENT << FileActionError::OtherError;
            QTest::addRow("%s, cancel", way) << isMove << 0 << FileActionError::Canceled;
        }
    }

    /// The new entry is on another mount of the same disk, so only a look at the whole old
    /// folder tells if it is in there. A fault of that look is not one of the new entry.
    void oldFolderThatCannotBeChecked()
    {
        QFETCH(bool, isMove);
        QFETCH(int, fault);
        QFETCH(FileActionError, error);
        QVERIFY(putFolder(at("a/in")) && put(at("a/in/x"), "old") && put(from("a"), "new"));
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path == from() || path.startsWith(QByteArray(from() + '/'))) {
                info.stx_mnt_id += 1000;
            }
        });
        const quint64 id = m_desk.start(isMove);
        const quint64 question = m_desk.conflict(id).question;
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<int> deeper = 0;
        FileCalls::setHook([&, looks = 0](const Call& call) mutable {
            deeper += call.folder == at("a/in") && call.from == "x" ? 1 : 0;
            if (call.function != "openat" || call.folder != at("a") || call.from != "in" || ++looks > 1) {
                return 0;
            }
            reached.release();
            goOn.acquire();
            return fault;
        });
        m_desk->answer(question, FileConflictAnswer::Replace);
        const bool isReached = waitFor(reached);
        if (fault == 0) {
            m_desk->cancel(id);
        }
        goOn.release();
        const FileActionResult result = m_desk.wait(id);
        QVERIFY(isReached);
        // A large folder can take long, and the user wants an end now.
        QVERIFY2(deeper == 0, "the look at the old folder goes on after a cancel or a fault");
        QVERIFY2(result.error == error, qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QVERIFY2(fault == 0 || result.reason.contains(QLatin1String("\"a/in\", which it would replace, cannot be")),
                 qPrintable(result.reason));
        QCOMPARE(content(at("a/in/x")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void diskThatTheUserCannotEnter_data()
    {
        bothWays();
    }

    /// Such as the disk of the system start. No trash of the user is there.
    void diskThatTheUserCannotEnter()
    {
        QFETCH(bool, isMove);
        QVERIFY(putFolder(at("a")) && put(at("a/x"), "old") && put(from("a"), "new") && putFolder(from("disk")));
        s_guard->setDisks({{QString::fromUtf8(from("disk")), 55}});
        FileCalls::setHook([](const Call& call) {
            return call.folder == from("disk") && (call.function == "statx" || call.function == "openat")
                    && !call.from.isEmpty()
                ? EACCES
                : 0;
        });
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(content(trashed("a/x")), QByteArray("old"));
    }

    void folderWithTheNameOfATrash_data()
    {
        bothWays();
    }

    /// On this disk, there is no `.Trash`, in which the trash of the user would have that name.
    void folderWithTheNameOfATrash()
    {
        QFETCH(bool, isMove);
        const QByteArray name = QByteArray::number(::getuid());
        QVERIFY(putFolder(at(name)) && put(at(name + "/x"), "old") && put(from(name), "new"));
        s_guard->setDisks({{QString::fromUtf8(desktop()), 55}});
        const quint64 id = m_desk.start(isMove, {name});
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), NoError);
        QCOMPARE(content(at(name)), QByteArray("new"));
        QCOMPARE(content(trashed(name + "/x")), QByteArray("old"));
    }

    void trashInTheOldFolder_data()
    {
        QTest::addColumn<bool>("isThere");
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << true << false;
        QTest::newRow("move") << true << true;
        QTest::newRow("copy, no trash yet") << false << false;
    }

    /// The new folder would take the place of all that the user threw away.
    void trashInTheOldFolder()
    {
        QFETCH(bool, isThere);
        QFETCH(bool, isMove);
        const QByteArray data = trash().first(trash().lastIndexOf('/'));
        const QByteArray parent = data.first(data.lastIndexOf('/'));
        const QByteArray name = data.sliced(parent.size() + 1);
        if (isThere) {
            QVERIFY(put(at("t"), "thrown away"));
            ENDS(m_desk.wait(m_desk->moveToTrash({"t"}, idsOf({"t"}))), NoError);
        }
        QVERIFY((exists(data) || putFolder(data)) && putFolder(at(name)) && put(at(name + "/f"), "new"));
        const quint64 id = isMove ? m_desk->moveTo({name}, idsOf({name}), parent) : m_desk->copyTo({name}, parent);
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, TrashInReplaced);
        QVERIFY2(result.reason.contains(QLatin1String("your trash is in the folder")), qPrintable(result.reason));
        QCOMPARE(content(at(name + "/f")), QByteArray("new"));
        QCOMPARE(exists(trash()), isThere);
        QVERIFY(!isThere || content(trashed("t")) == "thrown away");
    }

    /// The entry to replace is the trash itself.
    void trashIsTheOldFolder_data()
    {
        bothWays();
    }

    void trashIsTheOldFolder()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("t"), "thrown away"));
        ENDS(m_desk.wait(m_desk->moveToTrash({"t"}, idsOf({"t"}))), NoError);
        const QByteArray data = trash().first(trash().lastIndexOf('/'));
        const QByteArray name = trash().sliced(data.size() + 1);
        QVERIFY(putFolder(at(name)) && put(at(name + "/f"), "new"));
        const quint64 id = isMove ? m_desk->moveTo({name}, idsOf({name}), data) : m_desk->copyTo({name}, data);
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_desk.wait(id), TrashInReplaced);
        QCOMPARE(content(at(name + "/f")), QByteArray("new"));
        QCOMPARE(content(trashed("t")), QByteArray("thrown away"));
    }

    /// A program saves the file directly after the rename of the move.
    void saveDirectlyAfterTheRenameIsTold()
    {
        QVERIFY(put(from("a"), "new"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "statx" && call.folder == desktop() && call.from == "a"
                && content(at("a")) == "new") {
                isDone = true;
                putAnother(at("a"), "precious");
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.start(true, {"a"}));
        ENDS(result, ChangedSince);
        QCOMPARE(content(from("a")), QByteArray("precious"));
        QVERIFY2(result.reason.contains(QLatin1String("in the old folder now, with the name \"a\"")),
                 qPrintable(result.reason));
    }

    void fileThatChangesAfterTheAnswerIsNotLost_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isSameTime");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, new time", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, same time and size", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// A program saves the old file just before it goes. With the same time and size, nothing
    /// shows the change, and the newest text goes to the trash as a whole.
    void fileThatChangesAfterTheAnswerIsNotLost()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isSameTime);
        QVERIFY(put(at("a"), "old text") && setTime(at("a"), 1000) && put(from("a"), "new"));
        FileCalls::setHook([isSameTime, isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                put(at("a"), "precious");
                if (isSameTime) {
                    setTime(at("a"), 1000);
                }
            }
            return 0;
        });
        const quint64 id = m_desk.replace(isMove);
        if (!isSameTime) {
            asksAgain(id);
            QCOMPARE(content(at("a")), QByteArray("precious"));
            QVERIFY(!exists(trashed("a")));
            return;
        }
        ENDS(m_desk.wait(id), NoError);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(content(trashed("a")), QByteArray("precious"));
        QCOMPARE(content(at("a")), QByteArray("new"));
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("precious"));
    }

    void targetThatMovesAwayKeepsTheOld_data()
    {
        bothWays();
    }

    /// The target folder moves away after the old entry left its name.
    void targetThatMovesAwayKeepsTheOld()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "new") && putFolder(from("t")) && put(from("t/a"), "old"));
        FileCalls::setHook([wasTaken = false, isDone = false](const Call& call) mutable {
            if (wasTaken && !isDone) {
                isDone = true;
                ::rename(from("t").constData(), from("gone").constData());
            }
            wasTaken = wasTaken || (call.function == "renameat2" && call.from == "a" && call.folder == from("t"));
            return 0;
        });
        const quint64 id = isMove ? m_desk->moveTo({"a"}, idsOf({"a"}), from("t")) : m_desk->copyTo({"a"}, from("t"));
        m_desk->answer(m_desk.conflict(id).question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(content(at("a")), QByteArray("new"));
        QCOMPARE(names(from("gone")), List{"a"});
        QCOMPARE(content(from("gone/a")), QByteArray("old"));
    }

    void targetThatChangesBeforeTheAnswer_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isDeleted");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, moved", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, deleted", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The question waits, and the user moves or deletes the target folder. The answer then
    /// changes nothing, and each entry tells why.
    void targetThatChangesBeforeTheAnswer()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDeleted);
        QVERIFY(put(at("a"), "new") && put(at("b"), "b") && putFolder(from("t")) && put(from("t/a"), "old"));
        const List both{"a", "b"};
        const quint64 id = isMove ? m_desk->moveTo(both, idsOf(both), from("t")) : m_desk->copyTo(both, from("t"));
        const FileConflict asked = m_desk.conflict(id);
        QVERIFY(asked.canReplace);
        if (isDeleted) {
            clear(from("t"));
        } else {
            QVERIFY(::rename(from("t").constData(), from("gone").constData()) == 0);
        }
        m_desk->answer(asked.question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        ENDS(result, FolderUnusable);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(result.failures.size(), 2);
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.targetFolder, isDeleted ? TargetFolder::Deleted : TargetFolder::Moved);
            QCOMPARE(failure.outcome, FileOutcome::Unchanged);
            QCOMPARE(failure.newName, QByteArray());
            QCOMPARE(failure.replacedAt, QByteArray());
        }
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(desktop()), both);
        QVERIFY(isDeleted || (names(from("gone")) == List{"a"} && content(from("gone/a")) == "old"));
        QVERIFY(!exists(from("t")));
        QVERIFY(!m_desk->canUndo());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    ReplaceFilesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_replace.moc"
