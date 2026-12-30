// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What a failure of a copy or a move tells about the new entry: its name, and where its
// folder is when another program moved or deleted it.

#include "transfertest.h"

#include <QCoreApplication>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// The copy is at its hidden name, and gets its real one now.
bool isNaming(const Call& call)
{
    return call.function == "renameat2" && isHidden(call.from) && !isHidden(call.to);
}

/// Another program gives the folder "Work" another place, or deletes it.
void change(const QByteArray& how)
{
    const QByteArray work = from("Work");
    if (how == "deleted") {
        clear(work);
        return;
    }
    putFolder(from("other"));
    ::rename((how == "above" ? from("in") : work).constData(), from("other/Work").constData());
    if (how == "replaced") {
        putFolder(work);
    }
}

} // namespace

class TargetFolderTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult transfer(bool isMove, const List& names, const QByteArray& to)
    {
        return m_actions->actions.wait(isMove ? (*m_actions)->moveTo(names, idsOf(names), to)
                                              : (*m_actions)->copyTo(names, to));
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
        QVERIFY(putFolder(from("Work")));
        FileCalls::setDisks({{from(), 77}});
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(from());
        clear(desktop());
    }

    void onlyAHiddenCopyIsLeft_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isCancel");
        QTest::addColumn<QByteArray>("how");
        for (const bool isMove : {false, true}) {
            for (const char* const how : {"moved", "replaced", "deleted"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", how) << isMove << false << QByteArray(how);
            }
            QTest::addRow("%s, moved, cancel", isMove ? "move" : "copy") << isMove << true << QByteArray("moved");
        }
    }

    /// The original is gone, and the copy cannot get its name in a folder at another place.
    void onlyAHiddenCopyIsLeft()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isCancel);
        QFETCH(QByteArray, how);
        QVERIFY(put(at("a"), "text"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "close" && call.folder.startsWith(from("Work/.phosphor-"))
                && content(call.folder) == "text";
        });
        const quint64 id = isMove ? (*m_actions)->moveTo({"a"}, idsOf({"a"}), from("Work"))
                                  : (*m_actions)->copyTo({"a"}, from("Work"));
        const bool isReached = waitFor(gate.reached);
        clear(at("a"));
        change(how);
        if (isCancel) {
            (*m_actions)->cancel(id);
        }
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        const bool isDeleted = how == "deleted";
        QCOMPARE(result.error,
                 isCancel        ? FileActionError::Canceled
                     : isDeleted ? FileActionError::SourceMissing
                                 : FileActionError::FolderUnusable);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        QCOMPARE(failure.targetFolder, isDeleted ? TargetFolder::Deleted : TargetFolder::Moved);
        QCOMPARE(failure.newName, QByteArray());
        QCOMPARE(result.fileNames, List());
        if (isDeleted) {
            QCOMPARE(failure.hiddenNames, List());
            QVERIFY(!failure.isNewComplete);
            return;
        }
        QCOMPARE(failure.isNewComplete, isMove);
        QCOMPARE(failure.hiddenNames, names(from("other/Work")));
        QCOMPARE(failure.hiddenNames.size(), 1);
        QCOMPARE(content(from("other/Work/") + failure.hiddenNames[0]), QByteArray("text"));
    }

    void partInAMovedFolder_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }

    /// The disk is full, and the part of the copy cannot go away. The folder has another place by
    /// then, and the result must tell that, because the hidden part is there.
    void partInAMovedFolder()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([isMoved = false](const Call& call) mutable {
            const bool isWrite =
                call.function == "write" || call.function == "copy_file_range" || call.function == "ioctl";
            if (isWrite && call.folder.contains("Work/.phosphor-")) {
                if (!isMoved) {
                    isMoved = true;
                    change("moved");
                }
                return ENOSPC;
            }
            return call.function == "unlinkat" && isMoved && isHidden(call.from) ? EACCES : 0;
        });
        const FileActionResult result = transfer(isMove, {"a"}, from("Work"));
        FileCalls::setHook({});
        ENDS(result, DiskFull);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].hiddenNames, names(from("other/Work")));
        QCOMPARE(result.failures[0].hiddenNames.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void folderIsDeletedDuringTheTransfer_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isFolder");
        for (const char* const way : {"copy", "move to another disk", "move on one disk"}) {
            QTest::addRow("%s, file", way) << QByteArray(way) << false;
            QTest::addRow("%s, folder", way) << QByteArray(way) << true;
        }
    }

    /// Another program deletes the target folder before each call in turn.
    void folderIsDeletedDuringTheTransfer()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isFolder);
        int countDeleted = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            cleanup();
            init();
            QVERIFY(!isFolder || putFolder(at("a")));
            QVERIFY(put(at(isFolder ? "a/x" : "a"), "text"));
            if (way == "move on one disk") {
                FileCalls::setDisks({});
            }
            int count = 0;
            FileCalls::setHook([&](const Call&) {
                if (++count == number) {
                    clear(from("Work"));
                }
                return 0;
            });
            const FileActionResult result = transfer(way != "copy", {"a"}, from("Work"));
            FileCalls::setHook({});
            isEnd = count < number;
            if (result.error == FileActionError::FolderUnusable && !result.failures.isEmpty()) {
                ++countDeleted;
                QVERIFY2(result.failures[0].targetFolder == TargetFolder::Deleted,
                         qPrintable(QStringLiteral("call %1: %2").arg(number).arg(result.reason)));
                QCOMPARE(content(at(isFolder ? "a/x" : "a")), QByteArray("text"));
            }
        }
        QVERIFY(countDeleted > 0);
    }

    void folderChangesAfterTheName_data()
    {
        QTest::addColumn<bool>("isGone");
        QTest::addColumn<QByteArray>("how");
        for (const bool isGone : {false, true}) {
            for (const char* const how : {"moved", "replaced", "deleted"}) {
                QTest::addRow("%s, original is %s", how, isGone ? "gone" : "there") << isGone << QByteArray(how);
            }
        }
    }

    /// The copy of a move has its name, and the original must stay then.
    void folderChangesAfterTheName()
    {
        QFETCH(bool, isGone);
        QFETCH(QByteArray, how);
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == from("Work")) {
                isDone = true;
                change(how);
                if (isGone) {
                    clear(at("a"));
                }
            }
            return 0;
        });
        const FileActionResult result = transfer(true, {"a"}, from("Work"));
        const bool isDeleted = how == "deleted";
        const FileActionError expected =
            isDeleted && isGone ? FileActionError::SourceMissing : FileActionError::SourceKept;
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.targetFolder, isDeleted ? TargetFolder::Deleted : TargetFolder::Moved);
        QCOMPARE(failure.newName, QByteArray(isDeleted ? "" : "a"));
        QCOMPARE(result.fileNames, isDeleted ? List() : List{"a"});
        QCOMPARE(failure.outcome,
                 isGone          ? FileOutcome::OriginalGone
                     : isDeleted ? FileOutcome::Unchanged
                                 : FileOutcome::BothStay);
        QCOMPARE(exists(at("a")), !isGone);
        QVERIFY(isDeleted || content(from("other/Work/a")) == "text");
    }

    void folderChangesBetweenTheEntries_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isOneDisk");
        QTest::addColumn<QByteArray>("how");
        for (const char* const how : {"moved", "replaced", "deleted"}) {
            QTest::addRow("copy, %s", how) << false << false << QByteArray(how);
            QTest::addRow("move to another disk, %s", how) << true << false << QByteArray(how);
            QTest::addRow("move on one disk, %s", how) << true << true << QByteArray(how);
        }
    }

    /// One entry is done, and the others tell why they failed.
    void folderChangesBetweenTheEntries()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isOneDisk);
        QFETCH(QByteArray, how);
        for (const char* const name : {"a", "b", "c", "d"}) {
            QVERIFY(put(at(name), "text"));
        }
        QVERIFY(put(from("Work/c"), "other"));
        if (isOneDisk) {
            FileCalls::setDisks({});
        }
        const List names{"a", "b", "c", "d"};
        const quint64 id = isMove ? (*m_actions)->moveTo(names, idsOf(names), from("Work"))
                                  : (*m_actions)->copyTo(names, from("Work"));
        const FileConflict asked = m_actions->conflict(id);
        QCOMPARE(asked.fileName, QByteArray("c"));
        change(how);
        (*m_actions)->answer(asked.question, FileConflictAnswer::KeepBoth);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.folderState, FolderState::Missing);
        QCOMPARE(result.fileNames, (List{"a", "b"}));
        QCOMPARE(result.failures.size(), 2);
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.error, FileActionError::FolderUnusable);
            QCOMPARE(failure.targetFolder, how == "deleted" ? TargetFolder::Deleted : TargetFolder::Moved);
            QCOMPARE(failure.newName, QByteArray());
        }
        QCOMPARE(content(at("d")), QByteArray("text"));
    }

    /// A folder above the target moves. The path of the target leads to nothing then too.
    void folderAboveMoves()
    {
        QVERIFY(putFolder(from("in/Work")) && put(at("a"), "text"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == from("in/Work")) {
                isDone = true;
                change("above");
            }
            return 0;
        });
        const FileActionResult result = transfer(true, {"a"}, from("in/Work"));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(content(from("other/Work/Work/a")), QByteArray("text"));
    }

    /// A failure of the source, or of a disk, is none of the target folder.
    void otherFaultsDoNotCount_data()
    {
        QTest::addColumn<QByteArray>("fault");
        for (const char* const fault : {"source is gone", "folder of the source is gone", "disk", "full disk"}) {
            QTest::newRow(fault) << QByteArray(fault);
        }
    }

    void otherFaultsDoNotCount()
    {
        QFETCH(QByteArray, fault);
        QVERIFY(putFolder(from("s")) && put(from("s/a"), "text"));
        FileCalls::setDisks({{from("s"), 78}});
        if (fault == "source is gone") {
            clear(from("s/a"));
        } else if (fault == "folder of the source is gone") {
            clear(from("s"));
        }
        FileCalls::setHook([=](const Call& call) {
            const bool isIt = isNaming(call);
            return !isIt ? 0 : fault == "disk" ? EIO : fault == "full disk" ? ENOSPC : 0;
        });
        const FileActionResult result = m_actions->actions.wait((*m_actions)->moveHere({from("s/a")}));
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::AtItsPlace);
        QCOMPARE(result.failures[0].newName, QByteArray());
    }

    void undoToAFolderThatIsNotThere_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::newRow("moved") << QByteArray("moved");
        QTest::newRow("deleted") << QByteArray("deleted");
    }

    /// Nobody had the old folder open, so nothing tells what happened to it.
    void undoToAFolderThatIsNotThere()
    {
        QFETCH(QByteArray, how);
        QVERIFY(put(from("Work/a"), "text"));
        ENDS(m_actions->actions.wait((*m_actions)->moveHere({from("Work/a")})), NoError);
        change(how);
        const FileActionResult result = m_actions->actions.wait((*m_actions)->undo());
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::NotFound);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    // ── The name of the new entry ──────────────────────────────────────────

    void newNameOfSeveralEntries_data()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way : {"copy", "move", "undo"}) {
            QTest::newRow(way) << QByteArray(way);
        }
    }

    /// The originals are gone, and the second new one has a number, because another program
    /// took its name.
    void newNameOfSeveralEntries()
    {
        QFETCH(QByteArray, way);
        const bool isUndo = way == "undo";
        const List all{"a", "b", "c"};
        for (const QByteArray& name : all) {
            QVERIFY(put(from(name), "text " + name));
        }
        if (isUndo) {
            ENDS(m_actions->actions.wait((*m_actions)->moveHere(pathsOf(all))), NoError);
        }
        const QByteArray source = isUndo ? desktop() : from();
        const QByteArray target = isUndo ? from() : desktop();
        List seen;
        FileCalls::setHook([&](const Call& call) {
            if (!isNaming(call) || call.folder != target || seen.contains(call.to) || !all.contains(call.to)) {
                return 0;
            }
            seen.append(call.to);
            clear(source + '/' + call.to);
            if (call.to == "b") {
                put(target + "/b", "other");
                return 0;
            }
            return EIO;
        });
        const FileActionResult result =
            m_actions->actions.wait(isUndo              ? (*m_actions)->undo()
                                        : way == "copy" ? (*m_actions)->copyHere(pathsOf(all))
                                                        : (*m_actions)->moveHere(pathsOf(all)));
        FileCalls::setHook({});
        QCOMPARE(names(target).size(), isUndo ? 5 : 4); // with "Work"
        // A copy with a free number is no failure. For an undo, only a wrong name is one.
        QCOMPARE(result.failures.size(), isUndo ? 1 : way == "copy" ? 2 : 3);
        if (isUndo) {
            QCOMPARE(result.fileNames, (List{"a", "c"}));
            QCOMPARE(result.failures[0].fileName, QByteArray("b"));
        }
        for (const FileActionFailure& failure : result.failures) {
            const QByteArray name = failure.fileName.sliced(failure.fileName.lastIndexOf('/') + 1);
            const QByteArray expected = name == "b" ? "b 2" : name;
            QCOMPARE(failure.newName, expected);
            QCOMPARE(content(target + '/' + expected), "text " + name);
            QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        }
    }

    void newEntryThatIsTakenAway_data()
    {
        QTest::addColumn<bool>("isReplaced");
        QTest::addColumn<bool>("isInTheRemoval");
        QTest::newRow("gone before the removal") << false << false;
        QTest::newRow("replaced before the removal") << true << false;
        QTest::newRow("gone in the removal") << false << true;
        QTest::newRow("replaced in the removal") << true << true;
    }

    /// Another program takes the new one of a move away. It is not done then.
    void newEntryThatIsTakenAway()
    {
        QFETCH(bool, isReplaced);
        QFETCH(bool, isInTheRemoval);
        QVERIFY(putFolder(from("a")) && put(from("a/1"), "1") && put(from("a/2"), "2") && put(from("b"), "b"));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            const bool isIt = isInTheRemoval ? call.function == "unlinkat" && call.folder == from("a")
                                             : call.function == "fsync" && call.folder == desktop();
            if (!isDone && isIt && exists(at("a"))) {
                isDone = true;
                clear(at("a"));
                if (isReplaced) {
                    put(at("a"), "other");
                }
            }
            return 0;
        });
        const FileActionResult result = m_actions->actions.wait((*m_actions)->moveHere(pathsOf({"a", "b"})));
        ENDS(result, SourceKept);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(result.count, quint64(1));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("a"));
        QCOMPARE(result.failures[0].newName, QByteArray());
        QCOMPARE(result.failures[0].outcome, isInTheRemoval ? FileOutcome::OriginalPartial : FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::AtItsPlace);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TargetFolderTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_targetfolder.moc"
