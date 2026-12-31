// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A disk that does a rename and reports a fault, an original that goes away while its copy
// fails, and an undo that leaves an entry in the trash. The result must tell what is where.

#include "transfertest.h"

#include <QCoreApplication>
#include <QHash>

#include <algorithm>
#include <atomic>
#include <memory>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// A write into the hidden copy.
bool isWrite(const Call& call)
{
    return call.folder.startsWith(at(".phosphor-"))
        && (call.function == "write" || call.function == "pwrite" || call.function == "copy_file_range"
            || call.function == "ioctl");
}

bool isNaming(const Call& call)
{
    return call.function == "renameat2" && isHidden(call.from) && call.to == "a";
}

bool tells(const FileActionResult& result, const char* text)
{
    return result.reason.contains(QLatin1String(text));
}

} // namespace

class FalseFaultTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult wait(quint64 id) const
    {
        return m_actions->actions.wait(id);
    }
    FileActionResult undo() const
    {
        return wait((*m_actions)->undo());
    }

    /// Starts the action on the entry "a".
    quint64 start(const QByteArray& way) const
    {
        FileActions& actions = *m_actions->actions;
        if (way == "rename" || way == "change of case") {
            return actions.rename("a", idOf("a"), way == "rename" ? QStringLiteral("b") : QStringLiteral("A"));
        }
        return way == "folder"   ? actions.makeFolder(QStringLiteral("n"))
            : way == "link"      ? actions.makeLink("a", QStringLiteral("n"))
            : way == "text file" ? actions.makeTextFile(QStringLiteral("n"))
            : way == "copy"      ? actions.copyHere(pathsOf({"a"}))
            : way == "trash"     ? actions.moveToTrash({"a"}, idsOf({"a"}))
                                 : actions.moveHere(pathsOf({"a"}));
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

    // ── A rename that was done ─────────────────────────────────────────────

    void renameThatWasDone_data()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way : {"move", "undo of a move", "other disk", "undo of the trash", "rename"}) {
            QTest::newRow(way) << QByteArray(way);
        }
    }

    /// The first rename to the name "a" works and reports a fault. The action is done then.
    void renameThatWasDone()
    {
        QFETCH(QByteArray, way);
        const bool isUndo = way.startsWith("undo");
        QVERIFY(put(way == "undo of the trash" ? at("a") : way == "rename" ? at("z") : from("a"), "text"));
        if (way == "other disk") {
            FileCalls::setDisks({{from(), 77, false}});
        } else if (way == "undo of a move") {
            ENDS(wait((*m_actions)->moveHere(pathsOf({"a"}))), NoError);
        } else if (way == "undo of the trash") {
            ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        }
        const QByteArray there = way == "undo of a move" ? from("a") : at("a");
        std::atomic<bool> isDone = false;
        FileCalls::setHook([&](const Call& call) {
            if (isDone || call.function != "renameat2" || call.to != "a"
                || (way == "other disk" && !isHidden(call.from))) {
                return 0;
            }
            isDone = true;
            ::rename(QByteArray(call.folder + '/' + call.from).constData(), there.constData());
            return EIO;
        });
        const FileActionResult result = isUndo ? undo()
            : way == "rename"                  ? wait((*m_actions)->rename("z", idOf("z"), QStringLiteral("a")))
                                               : wait((*m_actions)->moveHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, NoError);
        QCOMPARE(content(there), QByteArray("text"));
        QCOMPARE(names(desktop()), way == "undo of a move" ? List() : List{"a"});
        QCOMPARE(names(from()), way == "undo of a move" ? List{"a"} : List());
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
        QCOMPARE((*m_actions)->canUndo(), !isUndo);
        if (!isUndo) {
            ENDS(undo(), NoError);
            QCOMPARE(content(way == "rename" ? at("z") : from("a")), QByteArray("text"));
            QCOMPARE(names(desktop()), way == "rename" ? List{"z"} : List());
        }
    }

    void eachRenameWithAFalseFault_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<int>("error");
        // A server that gets the call again says that the new name is taken.
        for (const int error : {EIO, EEXIST}) {
            const char* const text = error == EIO ? "fault" : "taken";
            for (const char* const way :
                 {"rename", "change of case", "folder", "link", "text file", "copy", "move", "other disk", "trash"}) {
                QTest::addRow("%s, %s", way, text) << QByteArray(way) << false << error;
                QTest::addRow("undo: %s, %s", way, text) << QByteArray(way) << true << error;
            }
            QTest::addRow("empty the trash, %s", text) << QByteArray("empty") << false << error;
        }
    }

    /// Each rename of an action in turn is done and reports a fault. The end is always that of
    /// a disk with no fault.
    void eachRenameWithAFalseFault()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isUndo);
        QFETCH(int, error);
        List normal;
        bool isEnd = false;
        // The first turn has no fault.
        for (int number = 0; !isEnd; ++number) {
            cleanup();
            init();
            const bool isOutside = way == "copy" || way == "move" || way == "other disk";
            QVERIFY(put(isOutside ? from("a") : at("a"), "text"));
            FileCalls::setIgnoresCase(way == "change of case");
            if (way == "other disk") {
                FileCalls::setDisks({{from(), 77, false}});
            } else if (way == "empty") {
                ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
            }
            int count = 0;
            const auto fault = [&](const Call&) {
                return ++count == number ? error : 0;
            };
            if (!isUndo) {
                FileCalls::setRenameFault(fault);
            }
            const FileActionResult done = way == "empty" ? m_actions->actions.empty() : wait(start(way));
            FileCalls::setRenameFault({});
            const QByteArray what = "rename " + QByteArray::number(number) + ": " + done.reason.toUtf8();
            QVERIFY2(done.error == FileActionError::NoError, what.constData());
            if (isUndo) {
                FileCalls::setRenameFault(fault);
                const FileActionResult undone = undo();
                FileCalls::setRenameFault({});
                QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
            }
            const List now = names(desktop()) + List{"|"} + names(from()) + List{"|"} + names(trash() + "/files")
                + List{"|"} + names(trash() + "/info");
            normal = number == 0 ? now : normal;
            QCOMPARE(now, normal);
            QCOMPARE(std::ranges::count_if(now, isHidden), 0);
            isEnd = number > 0 && count < number;
        }
    }

    /// Both names are hard links of one file. A look at the new one alone is no proof.
    void hardLinkAtTheNewName()
    {
        QVERIFY(put(at("z"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.function != "renameat2") {
                return 0;
            }
            ::link(at("z").constData(), at("a").constData());
            return EIO;
        });
        const FileActionResult result = wait((*m_actions)->rename("z", idOf("z"), QStringLiteral("a")));
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QCOMPARE(names(desktop()), (List{"a", "z"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The disk gives each name its own number, so only the open file proves the rename.
    void renameOnADiskThatNumbersNames_data()
    {
        QTest::addColumn<int>("error");
        QTest::newRow("fault") << EIO;
        QTest::newRow("taken") << EEXIST;
        QTest::newRow("gone") << ENOENT;
    }

    void renameOnADiskThatNumbersNames()
    {
        QFETCH(int, error);
        QVERIFY(put(at("z"), "text"));
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path.startsWith(QByteArray(desktop() + '/'))) {
                info.stx_ino = qHashMulti(1, path, info.stx_ino) | 1U;
            }
        });
        FileCalls::setRenameFault([error](const Call&) {
            return error;
        });
        ENDS(wait((*m_actions)->rename("z", idOf("z"), QStringLiteral("a"))), NoError);
        QCOMPARE(names(desktop()), List{"a"});
        ENDS(undo(), NoError);
        QCOMPARE(names(desktop()), List{"z"});
    }

    /// The same with a copy that is the only one then. The kernel gives a deleted entry a path
    /// that another file can have.
    void nameOfTheOnlyCopy()
    {
        QVERIFY(put(from("a"), "text") && put(from("a (deleted)"), "other"));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (isDone || !isNaming(call)) {
                return 0;
            }
            isDone = true;
            clear(from("a"));
            ::rename(at(call.from).constData(), at("a").constData());
            return EIO;
        });
        const FileActionResult result = wait((*m_actions)->moveHere(pathsOf({"a"})));
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void savedFileWithAFalseFault_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isTaken");
        for (const char* const way : {"undo of a copy", "undo of a new text file", "trash"}) {
            QTest::addRow("%s, free name", way) << QByteArray(way) << false;
            QTest::addRow("%s, newer file at the name", way) << QByteArray(way) << true;
        }
    }

    /// A program saves a new file at the name, and the rename takes that one into the trash and
    /// reports a fault. It goes back, or its info file stays and the reason tells its place.
    void savedFileWithAFalseFault()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isTaken);
        QVERIFY(put(way == "trash" ? at("a") : from("a"), ""));
        if (way == "undo of a copy") {
            ENDS(wait((*m_actions)->copyHere(pathsOf({"a"}))), NoError);
        } else if (way != "trash") {
            ENDS(wait((*m_actions)->makeTextFile(QStringLiteral("a"))), NoError);
        }
        FileCalls::setHook([isTaken, isDone = false](const Call& call) mutable {
            if (isDone || call.function != "renameat2" || call.from != "a") {
                return 0;
            }
            isDone = true;
            putAnother(at("a"), "saved");
            ::rename(at("a").constData(), trashed("a").constData());
            if (isTaken) {
                put(at("a"), "newest");
            }
            return EIO;
        });
        const FileActionResult result = way == "trash" ? wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))) : undo();
        FileCalls::setHook({});
        ENDS(result, ChangedSince);
        QCOMPARE(content(at("a")), QByteArray(isTaken ? "newest" : "saved"));
        QCOMPARE(names(trash() + "/files"), isTaken ? List{"a"} : List());
        QCOMPARE(names(trash() + "/info"), isTaken ? List{"a.trashinfo"} : List());
        QVERIFY(!isTaken || content(trashed("a")) == "saved");
        QCOMPARE(result.reason.contains(QString::fromUtf8(trashed("a"))), isTaken);
    }

    void otherFileAtTheNewPlace_data()
    {
        QTest::addColumn<int>("error");
        QTest::newRow("fault") << EIO;
        QTest::newRow("taken") << EEXIST;
    }

    /// The rename of a move takes the file that another program just saved, and reports a fault.
    void otherFileAtTheNewPlace()
    {
        QFETCH(int, error);
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([error, isDone = false](const Call& call) mutable {
            if (isDone || call.function != "renameat2" || call.to != "a") {
                return 0;
            }
            isDone = true;
            putAnother(from("a"), "saved");
            ::rename(from("a").constData(), at("a").constData());
            return error;
        });
        const FileActionResult result = wait((*m_actions)->moveHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QCOMPARE(result.error, error == EIO ? FileActionError::OtherError : FileActionError::SourceMissing);
        QCOMPARE(content(at("a")), QByteArray("saved"));
        QVERIFY2(tells(result, "in the new folder, with the name \"a\""), qPrintable(result.reason));
    }

    void otherFileThatGotTheNewName_data()
    {
        QTest::addColumn<int>("error");
        QTest::newRow("EIO") << EIO;
        QTest::newRow("EEXIST") << EEXIST;
    }

    /// The same for a rename in the folder. `fileName` tells the place.
    void otherFileThatGotTheNewName()
    {
        QFETCH(const int, error);
        QVERIFY(put(at("z"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2") {
                putAnother(at("z"), "saved");
            }
            return 0;
        });
        FileCalls::setRenameFault([error](const Call&) {
            return error;
        });
        const FileActionResult result = wait((*m_actions)->rename("z", idOf("z"), QStringLiteral("a")));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        const bool isOlder = error == EEXIST; // the file at the name can be older then
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(result.fileName, QByteArray(isOlder ? "" : "a"));
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("saved"));
        QVERIFY2(tells(result, isOlder ? "It can have the name \"a\" now" : "It has the name \"a\" now"),
                 qPrintable(result.reason));
    }

    void restoreThatNobodyCanSee_data()
    {
        QTest::addColumn<bool>("isOther");
        QTest::newRow("no look at the desktop") << false;
        QTest::newRow("another file from the trash") << true;
    }

    /// The undo of the trash is done and reports a fault, and no look tells what came back. The
    /// trash is empty, and the reason must tell that.
    void restoreThatNobodyCanSee()
    {
        QFETCH(bool, isOther);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook([isOther, isDone = false](const Call& call) mutable {
            const bool isLook = isDone && call.function == "statx" && call.folder == desktop() && call.from == "a";
            if (call.function == "renameat2") {
                isDone = true;
                if (isOther) {
                    putAnother(trashed("a"), "saved");
                }
            }
            return isLook && !isOther ? EIO : 0;
        });
        FileCalls::setRenameFault([](const Call&) {
            return EIO;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        ENDS(result, OtherError);
        QCOMPARE(content(at("a")), QByteArray(isOther ? "saved" : "text"));
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
        QVERIFY(!result.failures[0].isInTrash);
        QVERIFY2(tells(result, "It is not in the trash any more"), qPrintable(result.reason));
    }

    void entryWithNoOrigin_data()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way : {"trash", "undo of a copy", "undo of a new text file"}) {
            QTest::newRow(way) << QByteArray(way);
        }
    }

    /// The trash has an entry with this name and no info file. The original goes just before the
    /// rename. The entry in the trash is of nobody here, so it stays.
    void entryWithNoOrigin()
    {
        QFETCH(QByteArray, way);
        QVERIFY(put(way == "trash" ? at("a") : from("a"), ""));
        if (way == "undo of a copy") {
            ENDS(wait((*m_actions)->copyHere(pathsOf({"a"}))), NoError);
        } else if (way != "trash") {
            ENDS(wait((*m_actions)->makeTextFile(QStringLiteral("a"))), NoError);
        }
        QVERIFY(putTrashed(trash(), "a", "old"));
        QVERIFY(::unlink(QByteArray(trash() + "/info/a.trashinfo").constData()) == 0);
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2") {
                clear(at("a"));
            }
            return 0;
        });
        const FileActionResult result = way == "trash" ? wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))) : undo();
        FileCalls::setHook({});
        ENDS(result, SourceMissing);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(names(trash() + "/files"), List{"a"});
        QCOMPARE(names(trash() + "/info"), List{"a 2.trashinfo"});
    }

    // ── Both are gone ──────────────────────────────────────────────────────

    void sourceGoesAndTheCopyFails_data()
    {
        QTest::addColumn<QByteArray>("how");
        for (const char* const how :
             {"full disk", "no look", "no look, copy", "cancel", "copy is deleted", "copy is replaced"}) {
            QTest::newRow(how) << QByteArray(how);
        }
    }

    /// Another program deletes the source during the copy, and no new one comes.
    void sourceGoesAndTheCopyFails()
    {
        QFETCH(QByteArray, how);
        QVERIFY(put(from("a"), "text") && put(from("b"), "b"));
        FileCalls::setDisks({{from(), 77, false}});
        std::atomic<quint64> id = 0;
        QSemaphore started;
        FileCalls::setHook([&, namings = 0](const Call& call) mutable {
            if (how.startsWith("no look") && !exists(from("a")) && call.function == "statx" && call.folder == from()
                && call.from == "a") {
                return EIO;
            }
            if (how == "full disk" || how.startsWith("no look") || how == "cancel") {
                if (!isWrite(call) || (!exists(from("a")) && how == "cancel") || !call.folder.endsWith("a")) {
                    return 0;
                }
                if (exists(from("a"))) {
                    clear(from("a"));
                    if (how == "cancel") {
                        started.acquire();
                        QMetaObject::invokeMethod(
                            &*m_actions->actions,
                            [&] {
                                (*m_actions)->cancel(id);
                            },
                            Qt::BlockingQueuedConnection);
                    }
                }
                // The first write is a reflink. One that works is complete before the cancel counts.
                return how == "cancel" ? EOPNOTSUPP : ENOSPC;
            }
            if (!isNaming(call) || ++namings > 2) {
                return 0;
            }
            if (namings == 1) {
                clear(from("a"));
                if (how == "copy is deleted") {
                    clear(at(call.from));
                }
                return EIO;
            }
            putAnother(at(call.from), "theirs");
            return 0;
        });
        id = how.endsWith("copy") ? (*m_actions)->copyHere(pathsOf({"a", "b"}))
                                  : (*m_actions)->moveHere(pathsOf({"a", "b"}));
        started.release();
        const FileActionResult result = wait(id);
        FileCalls::setHook({});
        QCOMPARE(result.error, how == "cancel" ? FileActionError::Canceled : FileActionError::SourceMissing);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].canOriginalBeThere, how.startsWith("no look"));
        QVERIFY(!result.failures[0].isNewComplete);
        QCOMPARE(result.failures[0].newName, QByteArray());
        const QString reason = result.failures[0].reason;
        QVERIFY2(reason.contains(QLatin1String("The old one is gone or cannot be read")), qPrintable(reason));
        QCOMPARE(content(at("a")), QByteArray(how == "copy is replaced" ? "theirs" : "(no file)"));
        QCOMPARE(content(how == "cancel" ? from("b") : at("b")), QByteArray("b"));
    }

    // ── The target folder ──────────────────────────────────────────────────

    /// The source is gone, and the folder moves while the disk refuses each name.
    void hiddenCopyInAMovedFolder()
    {
        QVERIFY(put(at("a"), "text") && putFolder(from("t")));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([namings = 0](const Call& call) mutable {
            if (!isNaming(call)) {
                return 0;
            }
            if (++namings == 1) {
                clear(at("a"));
            } else if (namings == 2) {
                ::rename(from("t").constData(), from("away").constData());
            }
            return EIO;
        });
        const FileActionResult result = wait((*m_actions)->moveTo({"a"}, idsOf({"a"}), from("t")));
        FileCalls::setHook({});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(result.failures[0].hiddenNames, names(from("away")));
        QCOMPARE(names(from("away")).size(), 1);
    }

    void staleFolder_data()
    {
        QTest::addColumn<bool>("isRename");
        QTest::newRow("copy") << false;
        QTest::newRow("rename") << true;
    }

    /// `ESTALE` is about the folder too when the folder is deleted.
    void staleFolder()
    {
        QFETCH(bool, isRename);
        QVERIFY(put(at("a"), "text") && putFolder(from("t")));
        if (!isRename) {
            FileCalls::setDisks({{from(), 77, false}});
        }
        FileCalls::setHook([isRename](const Call& call) {
            const bool isWrite =
                call.function == "write" || call.function == "copy_file_range" || call.function == "ioctl";
            if (isRename ? call.function != "renameat2" || call.to != "a" : !isWrite) {
                return 0;
            }
            clear(from("t"));
            return ESTALE;
        });
        const FileActionResult result = wait((*m_actions)->moveTo({"a"}, idsOf({"a"}), from("t")));
        FileCalls::setHook({});
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Deleted);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// `ESTALE` can be about the file of the copy. The folder is at its place.
    void staleFile()
    {
        QVERIFY(put(from("a"), "text") && put(from("b"), "b"));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([](const Call& call) {
            return isWrite(call) && call.folder.endsWith("a") ? ESTALE : 0;
        });
        const FileActionResult result = wait((*m_actions)->moveHere(pathsOf({"a", "b"})));
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::AtItsPlace);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QVERIFY2(!tells(result, "folder"), qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"b"});
    }

    // ── The undo of the trash ──────────────────────────────────────────────

    void entryThatStaysInTheTrash_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<bool>("isSeen");
        QTest::newRow("name is taken") << QByteArray("taken") << true;
        QTest::newRow("read error") << QByteArray("fault") << true;
        QTest::newRow("trash is a link") << QByteArray("link") << true;
        QTest::newRow("no look") << QByteArray("no look") << false;
        QTest::newRow("trash is a file") << QByteArray("file") << false;
        QTest::newRow("another file") << QByteArray("other") << false;
    }

    /// `isInTrash` is true only when a look after the failure found the entry.
    void entryThatStaysInTheTrash()
    {
        QFETCH(QByteArray, how);
        QFETCH(bool, isSeen);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const QByteArray moved = from("moved");
        if (how == "taken") {
            QVERIFY(put(at("a"), "theirs"));
        } else if (how == "link") {
            QVERIFY(::rename(trash().constData(), moved.constData()) == 0 && putLink(trash(), moved));
        } else if (how == "file") {
            clear(trash());
            QVERIFY(put(trash(), "no folder"));
        } else if (how == "other") {
            QVERIFY(putAnother(trashed("a"), "theirs"));
        }
        FileCalls::setHook([how, isDone = false](const Call& call) mutable {
            const bool isMove = call.function == "renameat2";
            isDone = isDone || isMove;
            const bool isLook = isDone && call.function == "statx" && call.from.endsWith("a");
            return (how == "fault" && isMove) || (how == "no look" && (isMove || isLook)) ? EIO : 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        const bool isThere = exists(trashed("a"));
        if (how == "link" || how == "file") {
            QVERIFY(::unlink(trash().constData()) == 0);
        }
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].isInTrash, isSeen);
        QVERIFY(!result.failures[0].canBeInTrash);
        QCOMPARE(result.error,
                 how == "taken"       ? FileActionError::Exists
                     : how == "file"  ? FileActionError::NotInTrash
                     : how == "other" ? FileActionError::ChangedSince
                                      : FileActionError::OtherError);
        QCOMPARE(isThere, how != "file");
        QCOMPARE(tells(result, "stays in the trash as "), isSeen);
        // With a file in place of the trash, nobody knows where the trash is.
        QCOMPARE(tells(result, "can be in the trash as "), how == "no look" || how == "file");
    }

    void entryThatGoesDuringTheLook_data()
    {
        QTest::addColumn<bool>("isLate");
        QTest::newRow("before the look") << false;
        QTest::newRow("at the look") << true;
    }

    /// `emptyTrash()` begins to delete the entry between the undo and its look. The look finds it,
    /// and nobody must trust in it.
    void entryThatGoesDuringTheLook()
    {
        QFETCH(bool, isLate);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        QVERIFY(put(at("a"), "theirs"));
        QSemaphore isListed;
        QSemaphore begins;
        QSemaphore isRemoving;
        QSemaphore ends;
        std::atomic<bool> isWaiting = false;
        std::atomic<bool> hasFailed = false;
        std::atomic<bool> hasBegun = false;
        std::atomic<bool> isHeld = false;
        FileCalls::setHook([&](const Call& call) {
            // With no space for a private name, the entry goes at its own name.
            if (call.function == "linkat" || (call.function == "openat" && !call.to.isEmpty())) {
                if (!isWaiting.exchange(true)) {
                    isListed.release();
                    begins.acquire();
                }
                return ENOSPC;
            }
            if (call.function == "unlinkat" && call.from == "a" && !isHeld.exchange(true)) {
                isRemoving.release();
                ends.acquire();
            } else if (call.function == "renameat2" && call.to == "a") {
                hasFailed = true;
            } else if (hasFailed && call.folder != desktop() // the undo still holds its lock there
                       && (!isLate || (call.function == "statx" && call.from == "a")) && !hasBegun.exchange(true)) {
                begins.release();
                isRemoving.acquire();
            }
            return 0;
        });
        const quint64 emptied = m_actions->actions.startEmpty();
        const bool isReady = waitFor(isListed);
        const FileActionResult result = undo();
        begins.release();
        ends.release();
        ENDS(wait(emptied), NoError);
        FileCalls::setHook({});
        QVERIFY(isReady && isHeld);
        ENDS(result, Exists);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(!result.failures[0].isInTrash);
        QVERIFY2(tells(result, "can be in the trash as "), qPrintable(result.reason));
        QVERIFY(!exists(trashed("a")));
        QCOMPARE(content(at("a")), QByteArray("theirs"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    FalseFaultTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_falsefault.moc"
