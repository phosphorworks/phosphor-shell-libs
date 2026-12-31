// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// What a failure tells when another program deletes or moves the source or the target
// folder during a move, or when a disk reports an error at the end.

#include "transfertest.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QMetaObject>

#include <algorithm>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// The times are from before the step of the disk, so the move needs no wait.
constexpr time_t kOldTime = 1'000'000'000;

const List kFiles{"1", "2", "3"};

bool putSource(const QByteArray& path, bool isFolder)
{
    if (!isFolder) {
        return put(path, "text") && setTime(path, kOldTime);
    }
    return putFolder(path)
        && std::ranges::all_of(kFiles,
                               [&](const QByteArray& name) {
                                   return put(path + '/' + name, "text") && setTime(path + '/' + name, kOldTime);
                               })
        && setTime(path, kOldTime);
}

bool isWhole(const QByteArray& path, bool isFolder)
{
    return isFolder ? names(path) == kFiles : content(path) == "text";
}

/// Another program gives the folder "Work" another place, or deletes it. The kernel shows
/// the path of a deleted folder with a text at its end, and another folder can have that name.
void change(const QByteArray& how)
{
    if (how.startsWith("deleted")) {
        clear(from("Work"));
        if (how != "deleted") {
            putFolder(from("Work (deleted)"));
        }
    } else {
        ::rename(from("Work").constData(), from("away").constData());
    }
}

/// The library removes a file of the source.
bool isRemovalIn(const Call& call, const QByteArray& folder)
{
    return call.function == "renameat2" && call.folder == folder && !isHidden(call.from) && isHidden(call.to);
}

/// A disk that has no count of the links of a folder.
void noLinksOfFolders(const QByteArray&, struct statx& info)
{
    if (S_ISDIR(info.stx_mode)) {
        info.stx_nlink = 0;
    }
}

} // namespace

class MoveResultsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    /// `Actions::wait()` looks each 10 ms, which is long for hundreds of actions.
    FileActionResult wait(quint64 id)
    {
        const QDeadlineTimer end(kTimeoutMs);
        while (!m_actions->actions.hasEnded(id) && !end.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 1000);
        }
        return m_actions->actions.wait(id);
    }
    FileActionResult moveHere(const List& names)
    {
        return wait((*m_actions)->moveHere(pathsOf(names)));
    }
    FileActionResult moveToWork()
    {
        return wait((*m_actions)->moveTo({"a"}, idsOf({"a"}), from("Work")));
    }

    void begin()
    {
        m_actions.reset();
        FileCalls::end();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from("Work")));
        FileCalls::setDisks({{from(), 77}});
        FileCalls::setSkipsSync(true);
        m_actions = std::make_unique<Session>();
    }

    static void addWays()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("way");
        for (const bool isFolder : {false, true}) {
            for (const char* const way : {"move", "undo", "copy", "move with a fault"}) {
                QTest::addRow("%s, %s", isFolder ? "folder" : "file", way) << isFolder << QByteArray(way);
            }
        }
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        begin();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(from());
        clear(desktop());
    }

    // ── The target folder ──────────────────────────────────────────────────

    void targetFolderDuringTheRemoval_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::newRow("moved") << QByteArray("moved");
        QTest::newRow("deleted") << QByteArray("deleted");
        QTest::newRow("deleted, other folder") << QByteArray("deleted, other folder");
    }

    /// A new file in the source ends the removal, also when the new one is there.
    void targetFolderDuringTheRemoval()
    {
        QFETCH(QByteArray, how);
        QVERIFY(putSource(at("a"), true));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "unlinkat" && call.folder == at("a")) {
                isDone = true;
                change(how);
                put(at("a/new"), "new");
            }
            return 0;
        });
        const FileActionResult result = moveToWork();
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QCOMPARE(result.failures[0].targetFolder,
                 how.startsWith("deleted") ? TargetFolder::Deleted : TargetFolder::Moved);
        QCOMPARE(content(at("a/new")), QByteArray("new"));
    }

    /// The folder moves after the look at its place, and then the user cancels the move.
    void targetFolderMovesBeforeACancel()
    {
        QVERIFY(putSource(at("a"), false));
        quint64 id = 0;
        bool isNamed = false;
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            isNamed = isNamed || (call.function == "fsync" && call.folder == from("Work"));
            if (isNamed && !isDone && call.function == "statx" && call.from == "a" && call.folder == from("Work")) {
                isDone = true;
                change("moved");
                QMetaObject::invokeMethod(
                    &*m_actions->actions,
                    [&] {
                        (*m_actions)->cancel(id);
                    },
                    Qt::BlockingQueuedConnection);
            }
            return 0;
        });
        id = (*m_actions)->moveTo({"a"}, idsOf({"a"}), from("Work"));
        const FileActionResult result = wait(id);
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(content(from("away/a")), QByteArray("text"));
    }

    void placeThatCannotBeRead_data()
    {
        QTest::addColumn<bool>("isNamed");
        QTest::addColumn<bool>("isDeleted");
        QTest::addColumn<bool>("hasLinks");
        for (const bool hasLinks : {true, false}) {
            const char* const disk = hasLinks ? "" : ", no count of links";
            for (const bool isNamed : {false, true}) {
                const char* const moment = isNamed ? "after the name" : "before the name";
                QTest::addRow("%s%s", moment, disk) << isNamed << false << hasLinks;
                QTest::addRow("%s, deleted%s", moment, disk) << isNamed << true << hasLinks;
            }
        }
    }

    /// The path of the target folder gives a read error. So nobody knows if it is there.
    void placeThatCannotBeRead()
    {
        QFETCH(bool, isNamed);
        QFETCH(bool, isDeleted);
        QFETCH(bool, hasLinks);
        QVERIFY(putSource(at("a"), false));
        if (!hasLinks) {
            FileCalls::setStat(noLinksOfFolders);
        }
        bool isNow = false;
        FileCalls::setHook([&](const Call& call) {
            // The last flush of the file, or that of the folder with the new name.
            if (!isNow && call.function == "fsync" && (call.folder == from("Work")) == isNamed) {
                isNow = true;
                if (isDeleted) {
                    change("deleted");
                }
            }
            return isNow && call.function == "openat" && call.from == from("Work") ? EIO : 0;
        });
        const FileActionResult result = moveToWork();
        QVERIFY(isNow);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.error, isNamed ? FileActionError::SourceKept : FileActionError::OtherError);
        QCOMPARE(failure.targetFolder, isDeleted ? TargetFolder::Deleted : TargetFolder::NotFound);
        QCOMPARE(failure.outcome, isNamed && !isDeleted ? FileOutcome::BothStay : FileOutcome::Unchanged);
        QVERIFY2(!failure.reason.contains(QLatin1String("not at its place")), qPrintable(failure.reason));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void nameThatLooksDeleted_data()
    {
        QTest::addColumn<bool>("isSwapped");
        QTest::newRow("read error, no count of links") << false;
        QTest::newRow("another folder at the look") << true;
    }

    /// The folder has a new name that ends as the path of a deleted folder. That alone is no
    /// proof, and neither is a disk that has no count of the links.
    void nameThatLooksDeleted()
    {
        QFETCH(bool, isSwapped);
        QVERIFY(putSource(at("a"), false));
        if (!isSwapped) {
            FileCalls::setStat(noLinksOfFolders);
        }
        FileCalls::setHook([isSwapped, isNow = false](const Call& call) mutable {
            const QByteArray looksDeleted = from("Work (deleted)");
            if (!isNow && call.function == "fsync" && call.folder == from("Work")) {
                isNow = true;
                ::rename(from("Work").constData(), looksDeleted.constData());
            }
            const bool isLook = isNow && call.function == "openat" && call.from == looksDeleted;
            if (isLook && isSwapped && !exists(from("aside"))) {
                ::rename(looksDeleted.constData(), from("aside").constData());
                putFolder(looksDeleted);
            }
            return isLook && !isSwapped ? EIO : 0;
        });
        const FileActionResult result = moveToWork();
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::NotFound);
        QCOMPARE(content(from(isSwapped ? "aside/a" : "Work (deleted)/a")), QByteArray("text"));
    }

    /// The reason speaks of the path, and not of a right to write.
    void pathWithNoRight()
    {
        QVERIFY(putSource(at("a"), false));
        FileCalls::setHook([isNow = false](const Call& call) mutable {
            isNow = isNow || (call.function == "fsync" && call.folder != from("Work"));
            return isNow && call.function == "openat" && call.from == from("Work") ? EACCES : 0;
        });
        const FileActionResult result = moveToWork();
        ENDS(result, NoPermission);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::NotFound);
        QVERIFY2(result.reason.contains(QLatin1String("target folder cannot be read")), qPrintable(result.reason));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void oldFolderThatCannotBeOpened_data()
    {
        QTest::addColumn<int>("error");
        QTest::newRow("missing") << ENOENT;
        QTest::newRow("read error") << EIO;
        QTest::newRow("no right") << EACCES;
        QTest::newRow("a file has its name") << ENOTDIR;
    }

    /// The undo cannot open the old folder, so it cannot know where that is.
    void oldFolderThatCannotBeOpened()
    {
        QFETCH(int, error);
        QVERIFY(put(from("Work/a"), "text"));
        ENDS(wait((*m_actions)->moveHere({from("Work/a")})), NoError);
        FileCalls::setHook([error](const Call& call) {
            return call.function == "openat" && call.from == from("Work") ? error : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::NotFound);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void oldFolderOfAnUndo_data()
    {
        QTest::addColumn<bool>("isDeleted");
        QTest::newRow("read error") << false;
        QTest::newRow("deleted") << true;
    }

    void undoTellsWhatIsBack_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isDone");
        QTest::newRow("all of it") << QByteArray("all") << true;
        QTest::newRow("another name") << QByteArray("name") << false;
        QTest::newRow("a fault of the disk") << QByteArray("fault") << false;
        QTest::newRow("no look at the other one") << QByteArray("no look") << false;
        QTest::newRow("the other one has a place that nobody sees") << QByteArray("away") << false;
        QTest::newRow("the other one stays") << QByteArray("both") << false;
        QTest::newRow("the folder is moved") << QByteArray("folder") << false;
    }

    /// Another program works on the entry while the undo gives it its old name. The undo is done
    /// only when the entry is back as it was, and nothing else is left to tell.
    void undoTellsWhatIsBack()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isDone);
        const QByteArray old = from("Work");
        QVERIFY(putSource(old + "/a", false));
        ENDS(moveHere({"Work/a"}), NoError);
        bool isNow = false;
        FileCalls::setHook([&](const Call& call) {
            if (!isNow && call.function == "renameat2" && call.folder == old && isHidden(call.from) && call.to == "a") {
                isNow = true;
                if (way == "both") {
                    put(at("a"), "changed");
                } else if (way == "away") {
                    ::rename(at("a").constData(), at("away").constData());
                } else {
                    clear(at("a"));
                }
                if (way == "name") {
                    put(old + "/a", "other");
                }
                return way == "name" ? 0 : EIO; // the name fails once, and the copy tries again
            }
            if (isNow && way == "folder" && call.function == "fsync" && call.folder == old) {
                ::rename(old.constData(), from("away").constData()); // it has its name now
            }
            const bool isFault = way == "fault" && call.function == "fsync" && call.folder == old;
            const bool isNoLook =
                way == "no look" && call.function == "statx" && call.folder == desktop() && call.from == "a";
            return isNow && (isFault || isNoLook || call.from == at("away")) ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        QVERIFY(isNow);
        QVERIFY(!(*m_actions)->canUndo());
        const QByteArray name = way == "name" ? "a 2" : "a";
        QCOMPARE(content((way == "folder" ? from("away") : old) + '/' + name), QByteArray("text"));
        QCOMPARE(exists(at("a")), way == "both");
        QCOMPARE(result.error, isDone ? FileActionError::NoError : FileActionError::SourceKept);
        QCOMPARE(result.fileNames, isDone ? List{"a"} : List());
        QCOMPARE(result.failures.size(), isDone ? 0 : 1);
        if (!isDone) {
            const FileActionFailure& failure = result.failures[0];
            QCOMPARE(failure.oldFolder, old);
            QCOMPARE(failure.oldName, QByteArray("a"));
            QCOMPARE(failure.canOriginalBeThere, way == "no look" || way == "away");
            QCOMPARE(failure.newName, name);
            QCOMPARE(failure.outcome, way == "both" ? FileOutcome::BothStay : FileOutcome::OriginalGone);
            QCOMPARE(failure.writeError, way == "fault" ? FileActionError::OtherError : FileActionError::NoError);
            QCOMPARE(failure.targetFolder, way == "folder" ? TargetFolder::Moved : TargetFolder::AtItsPlace);
        }
    }

    /// The old one has its hidden name for the removal, and then the disk cannot read it. The undo is
    /// not done, because the file is there two times.
    void undoTellsAHiddenOther()
    {
        const QByteArray old = from("Work");
        QVERIFY(putSource(old + "/a", false));
        ENDS(moveHere({"Work/a"}), NoError);
        QByteArray hidden;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.folder == desktop() && call.from == "a" && isHidden(call.to)) {
                hidden = call.to;
                return 0;
            }
            const bool isRead = call.folder == desktop() ? call.from == hidden : call.from.endsWith(hidden);
            return !hidden.isEmpty() && isRead ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        QVERIFY(!hidden.isEmpty());
        QVERIFY(exists(at(hidden)));
        QCOMPARE(content(old + "/a"), QByteArray("text"));
        QCOMPARE(result.error, FileActionError::SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(result.failures[0].hiddenNames, List{hidden});
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QVERIFY(result.failures[0].canOriginalBeThere);
        QVERIFY(result.failures[0].isNewComplete);
        QVERIFY(result.failures[0].isOriginalHidden);
        QVERIFY(!result.failures[0].hasHiddenCopy);
        QCOMPARE(result.hiddenNames, List{hidden});
    }

    void undoLeavesOnlyAHiddenOther_data()
    {
        QTest::addColumn<bool>("isReadable");
        QTest::newRow("the disk can read it") << true;
        QTest::newRow("the disk cannot read it") << false;
    }

    /// Another program deletes the new one while the old one has its hidden name, and the disk does not
    /// give the old one its name back. The only file is the old one, and the result must tell that.
    void undoLeavesOnlyAHiddenOther()
    {
        QFETCH(bool, isReadable);
        const QByteArray old = from("Work");
        QVERIFY(putSource(old + "/a", false));
        ENDS(moveHere({"Work/a"}), NoError);
        QByteArray hidden;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.folder == desktop() && call.from == "a" && isHidden(call.to)) {
                hidden = call.to;
                clear(old + "/a");
                return 0;
            }
            if (hidden.isEmpty()) {
                return 0;
            }
            const bool isOfHidden = call.folder == desktop() ? call.from == hidden : call.from.endsWith(hidden);
            const bool isChange = call.function == "renameat2" || call.function == "unlinkat";
            return isOfHidden && (isChange || !isReadable) ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        QVERIFY(exists(at(hidden)));
        QCOMPARE(names(old), List());
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.newName, QByteArray());
        QCOMPARE(failure.hiddenNames, List{hidden});
        QVERIFY(failure.isOriginalHidden);
        QVERIFY(!failure.hasHiddenCopy);
    }

    /// The disk refuses each name for the complete copy, and the other one changed since then. So both
    /// stay, and the copy has only its hidden name.
    void undoTellsAHiddenCopy()
    {
        const QByteArray old = from("Work");
        QVERIFY(putSource(old + "/a", false));
        ENDS(moveHere({"Work/a"}), NoError);
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "renameat2" || call.folder != old || !isHidden(call.from) || isHidden(call.to)) {
                return 0;
            }
            put(at("a"), "changed");
            return EIO;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        QCOMPARE(content(at("a")), QByteArray("changed"));
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.outcome, FileOutcome::Unchanged);
        QCOMPARE(failure.newName, QByteArray());
        QVERIFY(failure.hasHiddenCopy);
        QVERIFY(!failure.isOriginalHidden);
        QCOMPARE(failure.hiddenNames.size(), 1);
        QCOMPARE(content(old + '/' + failure.hiddenNames[0]), QByteArray("text"));
    }

    /// The move gave the entry a number, so its name in the target folder is not its old one.
    void undoTellsTheOldName()
    {
        const QByteArray old = from("Work");
        QVERIFY(put(at("a"), "other"));
        QVERIFY(putSource(old + "/a", false));
        const quint64 id = (*m_actions)->moveHere({old + "/a"});
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::KeepBoth);
        ENDS(wait(id), NoError);
        QVERIFY(exists(at("a 2")));
        QVERIFY(put(old + "/a", "new"));
        const FileActionResult result = wait((*m_actions)->undo());
        QCOMPARE(result.count, quint64(1));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("a 2"));
        QCOMPARE(result.failures[0].oldName, QByteArray("a"));
        QCOMPARE(result.failures[0].oldFolder, old);
    }

    /// The entries of one move can come from different folders. One that is not back has no new
    /// name.
    void undoTellsEachOldFolder()
    {
        QVERIFY(putSource(from("a"), false));
        QVERIFY(putSource(from("Work/b"), false));
        ENDS(moveHere({"a", "Work/b"}), NoError);
        QVERIFY(put(from("a"), "other"));
        QVERIFY(put(from("Work/b"), "other"));
        const FileActionResult result = wait((*m_actions)->undo());
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.failures[0].oldFolder, from());
        QCOMPARE(result.failures[1].oldFolder, from("Work"));
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.error, FileActionError::Exists);
            QCOMPARE(failure.newName, QByteArray());
        }
        QCOMPARE(names(desktop()), (List{"a", "b"}));
    }

    /// The undo has the old folder open, and then its disk gives an error.
    void oldFolderOfAnUndo()
    {
        QFETCH(bool, isDeleted);
        QVERIFY(put(from("Work/a"), "text"));
        ENDS(wait((*m_actions)->moveHere({from("Work/a")})), NoError);
        // The first look is for the count.
        FileCalls::setStatError([=, looks = 0](const QByteArray& path, int) mutable {
            if (path != from("Work") || ++looks != 2) {
                return 0;
            }
            if (isDeleted) {
                change("deleted");
            }
            return isDeleted ? ENOENT : EIO;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].targetFolder, isDeleted ? TargetFolder::Deleted : TargetFolder::NotFound);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    // ── The disk of the new one ────────────────────────────────────────────

    void lastWriteFails_data()
    {
        QTest::addColumn<QByteArray>("call");
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<int>("error");
        for (const int error : {EIO, ENOSPC}) {
            const char* const text = error == EIO ? "read error" : "full disk";
            QTest::addRow("move, flush of the file, %s", text) << QByteArray("file") << true << error;
            QTest::addRow("move, flush of the new folder, %s", text) << QByteArray("folder") << true << error;
            QTest::addRow("move, close, %s", text) << QByteArray("close") << true << error;
            QTest::addRow("move, flush of the name, %s", text) << QByteArray("name") << true << error;
            QTest::addRow("copy, close, %s", text) << QByteArray("close") << false << error;
        }
    }

    /// The original is gone then, so the user must know that the only copy can have a fault.
    void lastWriteFails()
    {
        QFETCH(QByteArray, call);
        QFETCH(bool, isMove);
        QFETCH(int, error);
        const bool isFolder = call == "folder";
        QVERIFY(putSource(from("a"), isFolder));
        bool isDone = false;
        bool isNameWritten = false;
        FileCalls::setHook([&](const Call& each) {
            isNameWritten = isNameWritten || (each.function == "fsync" && each.folder == desktop());
            const bool isNew =
                each.folder.startsWith(at(".phosphor-")) && !each.folder.sliced(desktop().size() + 1).contains('/');
            const bool isIt = call == "name" ? each.function == "fsync" && each.folder == desktop()
                                             : isNew && each.function == (call == "close" ? "close" : "fsync")
                    && (isFolder || content(each.folder) == "text");
            if (isDone || !isIt) {
                return 0;
            }
            isDone = true;
            clear(from("a"));
            return error;
        });
        const FileActionResult result = isMove ? moveHere({"a"}) : wait((*m_actions)->copyHere(pathsOf({"a"})));
        QVERIFY(isDone);
        const FileActionError expected = error == EIO ? FileActionError::OtherError : FileActionError::DiskFull;
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.error, isMove ? FileActionError::SourceKept : expected);
        QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        QCOMPARE(failure.writeError, expected);
        // After such an error, the disk can still lose what the copy wrote.
        QVERIFY2(!failure.isNewComplete, qPrintable(failure.reason));
        QVERIFY2(!failure.reason.contains(QLatin1String("The new one is complete")), qPrintable(failure.reason));
        QCOMPARE(isNameWritten, isMove);
        QCOMPARE(failure.newName, QByteArray("a"));
        QVERIFY(isWhole(at("a"), isFolder));
    }

    /// The user cancels the move after the last byte, and the source is gone. The disk has no
    /// fault then.
    void cancelIsNoFaultOfTheDisk()
    {
        QVERIFY(putSource(from("a"), false));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "close" && call.folder.startsWith(at(".phosphor-"))
                && content(call.folder) == "text";
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"a"}));
        const bool isReached = waitFor(gate.reached);
        clear(from("a"));
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = wait(id);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].writeError, FileActionError::NoError);
        QVERIFY(result.failures[0].isNewComplete);
    }

    void nameOfTheOnlyCopy_data()
    {
        QTest::addColumn<bool>("isFault");
        QTest::newRow("written") << false;
        QTest::newRow("fault") << true;
    }

    /// The source is gone before the copy has its name. The name is written to the disk too.
    void nameOfTheOnlyCopy()
    {
        QFETCH(bool, isFault);
        QVERIFY(putSource(from("a"), false));
        bool isNamed = false;
        bool isWritten = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && isHidden(call.from) && call.to == "a" && !isNamed) {
                isNamed = true;
                clear(from("a"));
                return EIO; // the first name fails, and the copy tries again
            }
            if (isNamed && call.function == "fsync" && call.folder == desktop()) {
                isWritten = true;
                return isFault ? EIO : 0;
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QVERIFY(isWritten);
        QCOMPARE(result.failures[0].writeError, isFault ? FileActionError::OtherError : FileActionError::NoError);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// After the last byte, the disk of the source gives an error, so the copy ends before it
    /// writes its content to the disk. The source is gone then.
    void contentOfTheOnlyCopy_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }
    void contentOfTheOnlyCopy()
    {
        QFETCH(bool, isFolder);
        int countOnly = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(putSource(from("a"), isFolder));
            bool isGone = false;
            bool isWritten = false;
            FileCalls::setStatError([&, looks = 0](const QByteArray& path, int) mutable {
                if (path != from("a") && !path.startsWith(from("a ("))) {
                    return 0;
                }
                if (++looks == number) {
                    isGone = true;
                    clear(from("a"));
                }
                return isGone ? ESTALE : 0;
            });
            FileCalls::setHook([&](const Call& call) {
                isWritten = isWritten
                    || (call.function == "fsync" && call.folder.startsWith(at(".phosphor-"))
                        && !call.folder.sliced(desktop().size() + 1).contains('/') && isWhole(call.folder, isFolder));
                return 0;
            });
            const FileActionResult result = moveHere({"a"});
            FileCalls::setHook({});
            FileCalls::setStatError({});
            isEnd = !isGone;
            if (isGone && isWhole(at("a"), isFolder)) {
                ++countOnly;
                const FileActionFailure failure = result.failures.value(0);
                QVERIFY2(isWritten || failure.writeError != FileActionError::NoError,
                         qPrintable(QStringLiteral("look %1: %2").arg(number).arg(result.reason)));
            }
        }
        QVERIFY(countOnly > 0);
    }

    // ── The new one ────────────────────────────────────────────────────────

    void newOneIsTaken_data()
    {
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<bool>("isReplaced");
        QTest::addColumn<bool>("isOldGone");
        for (const char* const fault : {"none", "flush", "folder moves", "first name"}) {
            for (const bool isReplaced : {false, true}) {
                for (const bool isOldGone : {false, true}) {
                    QTest::addRow("%s, %s, old one %s", fault, isReplaced ? "replaced" : "deleted",
                                  isOldGone ? "gone" : "there")
                        << QByteArray(fault) << isReplaced << isOldGone;
                }
            }
        }
    }

    /// Another program takes the new one away before its name is on the disk.
    void newOneIsTaken()
    {
        QFETCH(QByteArray, fault);
        QFETCH(bool, isReplaced);
        QFETCH(bool, isOldGone);
        QVERIFY(putSource(at("a"), false));
        bool isDone = false;
        FileCalls::setHook([&, hasFailed = false](const Call& call) mutable {
            if (fault == "first name" && !hasFailed && call.function == "renameat2" && isHidden(call.from)
                && call.to == "a") {
                hasFailed = true;
                put(at("a"), "changed"); // so the copy stays
                return EIO;
            }
            if (isDone || call.function != "fsync" || call.folder != from("Work")) {
                return 0;
            }
            isDone = true;
            clear(from("Work/a"));
            if (isReplaced) {
                put(from("Work/a"), "other");
            }
            if (isOldGone) {
                clear(at("a"));
            }
            if (fault == "folder moves") {
                change("moved");
            }
            return fault == "flush" ? EIO : 0;
        });
        const FileActionResult result = moveToWork();
        QVERIFY(isDone);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        const char* const reason = qPrintable(failure.reason);
        QCOMPARE(failure.outcome, isOldGone ? FileOutcome::OriginalGone : FileOutcome::Unchanged);
        QCOMPARE(failure.error, isOldGone ? FileActionError::SourceMissing : FileActionError::SourceKept);
        QVERIFY2(!failure.isNewComplete, reason);
        QCOMPARE(failure.newName, QByteArray());
        QCOMPARE(failure.writeError, FileActionError::NoError);
        QCOMPARE(failure.targetFolder, fault == "folder moves" ? TargetFolder::Moved : TargetFolder::AtItsPlace);
        QCOMPARE(result.fileNames, List());
        QVERIFY2(!failure.reason.contains(QLatin1String("both exist")), reason);
        QVERIFY2(!failure.reason.contains(QLatin1String("The new one is")), reason);
        QCOMPARE(content(from(fault == "folder moves" ? "away/a" : "Work/a")),
                 QByteArray(isReplaced ? "other" : "(no file)"));
    }

    void newOneCannotBeRead_data()
    {
        QTest::addColumn<bool>("isOldGone");
        QTest::addColumn<bool>("isNewGone");
        for (const bool isOldGone : {false, true}) {
            for (const bool isNewGone : {false, true}) {
                QTest::addRow("old one %s, new one %s", isOldGone ? "gone" : "there", isNewGone ? "gone" : "there")
                    << isOldGone << isNewGone;
            }
        }
    }

    /// The disk tells nothing about the new one, so nothing promises it.
    void newOneCannotBeRead()
    {
        QFETCH(bool, isOldGone);
        QFETCH(bool, isNewGone);
        QVERIFY(putSource(from("a"), false));
        FileCalls::setHook([=, isNow = false](const Call& call) mutable {
            if (!isNow && call.function == "fsync" && call.folder == desktop()) {
                isNow = true;
                if (isOldGone) {
                    clear(from("a"));
                }
                if (isNewGone) {
                    clear(at("a"));
                }
            }
            return isNow && call.function == "statx" && call.folder == desktop() && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.outcome, isOldGone ? FileOutcome::OriginalGone : FileOutcome::BothStay);
        QVERIFY2(!failure.isNewComplete, qPrintable(failure.reason));
        QVERIFY2(!failure.reason.contains(QLatin1String("both exist")), qPrintable(failure.reason));
        QVERIFY2(!failure.reason.contains(QLatin1String("The new one is")), qPrintable(failure.reason));
    }

    /// The disk gives each name its own number, so the new one can be that of another program.
    void newOneWithNoSureNumber()
    {
        QVERIFY(putSource(from("a"), false));
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path.startsWith(QByteArray(desktop() + '/'))) {
                info.stx_ino = qHashMulti(1, path, info.stx_ino);
            }
        });
        FileCalls::setHook([](const Call& call) {
            if (call.function == "fsync" && call.folder == desktop()) {
                clear(from("a"));
            }
            return call.function == "renameat2" && call.folder == desktop() ? EINVAL : 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QVERIFY2(!result.failures[0].isNewComplete, qPrintable(result.reason));
    }

    // ── The source ─────────────────────────────────────────────────────────

    void sourceThatCannotBeRead_data()
    {
        QTest::addColumn<QByteArray>("moment");
        QTest::addColumn<bool>("isGone");
        for (const char* const moment : {"after the copy", "after a fault", "during the removal"}) {
            for (const bool isGone : {false, true}) {
                QTest::addRow("%s, %s", moment, isGone ? "gone" : "there") << QByteArray(moment) << isGone;
            }
        }
    }

    /// The disk of the source gives an error for its name. Only an entry that has a place
    /// counts as there.
    void sourceThatCannotBeRead()
    {
        QFETCH(QByteArray, moment);
        QFETCH(bool, isGone);
        QVERIFY(putSource(from("a"), false));
        bool isNow = false;
        FileCalls::setHook([&, hasFailed = false](const Call& call) mutable {
            const bool isFault = moment == "after a fault" && !hasFailed && call.function == "renameat2"
                && isHidden(call.from) && call.to == "a";
            const bool isIt = moment == "after the copy" ? call.function == "fsync" && call.folder == desktop()
                : moment == "after a fault"              ? isFault
                                                         : isRemovalIn(call, from());
            if (!isNow && isIt) {
                isNow = true;
                if (isGone) {
                    clear(from("a"));
                }
            }
            if (isFault) {
                hasFailed = true;
                return EIO;
            }
            return isNow && call.folder == from() && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = moveHere({"a"});
        QVERIFY(isNow);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, isGone ? FileOutcome::OriginalGone : FileOutcome::BothStay);
        QCOMPARE(result.failures[0].canOriginalBeThere, isGone);
        QCOMPARE(result.failures[0].isNewComplete, isGone);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void originalWithAFreeName_data()
    {
        QTest::addColumn<bool>("isDeleted");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("hasLinks");
        QTest::newRow("deleted file") << true << false << true;
        QTest::newRow("deleted folder") << true << true << true;
        QTest::newRow("deleted folder, no count of links") << true << true << false;
        QTest::newRow("file at another place") << false << false << true;
        QTest::newRow("folder at another place") << false << true << true;
    }

    /// The name of the original is free after the copy. Only the open entry tells if it is deleted,
    /// and the disk does not show another place. A folder that loses a folder in it loses a link too.
    void originalWithAFreeName()
    {
        QFETCH(bool, isDeleted);
        QFETCH(bool, isFolder);
        QFETCH(bool, hasLinks);
        QVERIFY(putSource(from("a"), isFolder) && (!isFolder || putFolder(from("a/inside"))));
        if (!hasLinks) {
            FileCalls::setStat(noLinksOfFolders);
        }
        FileCalls::setHook([isDeleted, isNow = false](const Call& call) mutable {
            if (!isNow && call.function == "fsync" && call.folder == desktop()) {
                isNow = true;
                clear(from("a/inside"));
                isDeleted ? clear(from("a")) : void(::rename(from("a").constData(), from("away").constData()));
            }
            return isNow && call.from == from("away") ? EIO : 0;
        });
        const FileActionResult result = moveHere({"a"});
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QCOMPARE(exists(from("away")), !isDeleted);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].canOriginalBeThere, !isDeleted || !hasLinks);
    }

    /// The original has its hidden name for the removal, and then the disk cannot read it. The
    /// original is there, so the result must not promise that it is gone.
    void moveTellsAHiddenOriginal()
    {
        QVERIFY(putSource(from("a"), false));
        QByteArray hidden;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.folder == from() && call.from == "a" && isHidden(call.to)) {
                hidden = call.to;
                return 0;
            }
            const bool isRead = call.folder == from() ? call.from == hidden : call.from.endsWith(hidden);
            return !hidden.isEmpty() && isRead ? EIO : 0;
        });
        const FileActionResult result = moveHere({"a"});
        FileCalls::setHook({});
        QVERIFY(!hidden.isEmpty());
        QVERIFY(exists(from(hidden)));
        ENDS(result, SourceKept);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        QVERIFY(failure.canOriginalBeThere);
        QVERIFY(failure.isOriginalHidden);
        QCOMPARE(failure.hiddenNames, List{hidden});
    }

    /// The flush of the name can take seconds, and the source goes in that time.
    void sourceIsDeletedDuringTheFlush()
    {
        QVERIFY(putSource(from("a"), false));
        FileCalls::setHook([isNamed = false](const Call& call) mutable {
            if (!isNamed && call.function == "renameat2" && isHidden(call.from) && call.to == "a") {
                isNamed = true;
                put(from("a"), "text changed");
                return EIO;
            }
            if (isNamed && call.function == "fsync" && call.folder == desktop()) {
                clear(from("a"));
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// Another program saves the source as a new file. The name has a file of the user, so both
    /// are there.
    void sourceThatIsSavedAsANewFile()
    {
        QVERIFY(putSource(from("a"), false));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == desktop()) {
                isDone = true;
                putAnother(from("a"), "saved");
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from("a")), QByteArray("saved"));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// The disk has no count of the links, and the source is deleted during its removal. Each
    /// look at the new one fails in turn.
    void lostSourceAndOneError()
    {
        int countLooks = 0;
        for (int number = 1; number == 1 || countLooks >= number - 1; ++number) {
            begin();
            QVERIFY(putSource(from("a"), true));
            FileCalls::setStat(noLinksOfFolders);
            countLooks = 0;
            FileCalls::setHook([&, isGone = false](const Call& call) mutable {
                if (!isGone && isRemovalIn(call, from("a"))) {
                    isGone = true;
                    clear(from("a"));
                }
                const bool isLook = isGone && call.function == "statx" && call.folder == desktop() && call.from == "a";
                return isLook && ++countLooks == number ? EIO : 0;
            });
            const FileActionResult result = moveHere({"a"});
            FileCalls::setHook({});
            const QString what = QStringLiteral("look %1: %2").arg(number).arg(result.reason);
            QCOMPARE(result.failures.size(), 1);
            QVERIFY2(result.failures[0].outcome == FileOutcome::OriginalGone, qPrintable(what));
        }
        QVERIFY(countLooks > 0);
    }

    void lostSourceAndNoLook_data()
    {
        QTest::addColumn<bool>("isNewThere");
        QTest::newRow("new one is there") << true;
        QTest::newRow("new one is gone too") << false;
    }

    /// As above, and the disk gives a read error at the name of the source. Nobody must hear
    /// that the source stays, also when the move removed a file of it before.
    void lostSourceAndNoLook()
    {
        QFETCH(bool, isNewThere);
        QVERIFY(putSource(from("a"), true));
        FileCalls::setStat(noLinksOfFolders);
        FileCalls::setHook([isNewThere, countFiles = 0, isGone = false](const Call& call) mutable {
            if (!isGone && isRemovalIn(call, from("a")) && ++countFiles == 2) {
                isGone = true;
                clear(from("a"));
                if (!isNewThere) {
                    clear(at("a"));
                }
            }
            return isGone && call.function == "statx" && call.folder == from() && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = moveHere({"a"});
        FileCalls::setHook({});
        QVERIFY(!exists(from("a")));
        QCOMPARE(result.error, isNewThere ? FileActionError::SourceKept : FileActionError::SourceMissing);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray(isNewThere ? "a" : ""));
    }

    /// Another program deletes the source before each call in turn. When the new one has not
    /// each file, the result must not promise it.
    void sourceIsDeleted_data()
    {
        addWays();
    }
    void sourceIsDeleted()
    {
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, way);
        const bool isUndo = way == "undo";
        const QByteArray here = isUndo ? at("a") : from("a");
        const QByteArray there = isUndo ? from("a") : at("a");
        int countWhole = 0;
        int countNotWhole = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(putSource(from("a"), isFolder));
            if (isUndo) {
                ENDS(moveHere({"a"}), NoError);
            }
            int count = 0;
            QByteArray last;
            FileCalls::setHook([&, hasFailed = false](const Call& call) mutable {
                if (++count == number) {
                    clear(here);
                    last = call.function;
                }
                if (way == "move with a fault" && !hasFailed && isHidden(call.from) && call.function == "renameat2"
                    && call.to == "a") {
                    hasFailed = true;
                    return EIO;
                }
                return 0;
            });
            const FileActionResult result = wait(isUndo              ? (*m_actions)->undo()
                                                     : way == "copy" ? (*m_actions)->copyHere(pathsOf({"a"}))
                                                                     : (*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            isEnd = count < number;
            if (result.failures.isEmpty()) {
                if (isUndo) {
                    // The undo is done, so nothing can be lost.
                    QVERIFY2(isWhole(there, isFolder), qPrintable(QString::number(number)));
                    QVERIFY(!exists(here));
                    ++countWhole;
                }
                continue;
            }
            const FileActionFailure& failure = result.failures[0];
            if (failure.outcome != FileOutcome::OriginalGone) {
                // The error tells it when the work did not begin. The last call closes the
                // source, after the last look.
                const bool isAfterTheLook = count == number && last == "close";
                QVERIFY2(exists(here) || isAfterTheLook || failure.error == FileActionError::SourceMissing,
                         qPrintable(failure.reason + QLatin1Char(' ') + QString::fromUtf8(last)));
                continue;
            }
            const bool isAll = isWhole(there, isFolder);
            const QString what = QStringLiteral("call %1: %2").arg(number).arg(failure.reason);
            QVERIFY2(isAll || !failure.isNewComplete, qPrintable(what));
            QVERIFY2(!failure.canOriginalBeThere, qPrintable(what));
            QCOMPARE(failure.reason.contains(QLatin1String("The new one is complete")), failure.isNewComplete);
            countWhole += failure.isNewComplete ? 1 : 0;
            countNotWhole += isAll ? 0 : 1;
        }
        // A copy does not know what the source had before.
        QCOMPARE(countWhole > 0, way != "copy");
        QVERIFY(!isFolder || way == "copy" || countNotWhole > 0);
    }

    /// Another program gives the source another name before each call in turn. The original is
    /// there, so the result must not say that it is gone.
    void sourceIsRenamed_data()
    {
        addWays();
    }
    void sourceIsRenamed()
    {
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, way);
        const bool isUndo = way == "undo";
        const QByteArray folder = isUndo ? desktop() : from();
        const QByteArray there = isUndo ? from("a") : at("a");
        int countBoth = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(putSource(from("a"), isFolder));
            if (isUndo) {
                ENDS(moveHere({"a"}), NoError);
            }
            int count = 0;
            bool isAway = false;
            FileCalls::setHook([&](const Call& call) {
                // For a copy, a fault of the name makes the library look at the source.
                if (way == "copy" && isAway && call.function == "renameat2" && call.to == "a") {
                    isAway = false;
                    return EIO;
                }
                if (++count == number) {
                    isAway =
                        ::rename(QByteArray(folder + "/a").constData(), QByteArray(folder + "/b").constData()) == 0;
                }
                return 0;
            });
            const FileActionResult result = wait(isUndo              ? (*m_actions)->undo()
                                                     : way == "copy" ? (*m_actions)->copyHere(pathsOf({"a"}))
                                                                     : (*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            isEnd = count < number;
            if (result.failures.isEmpty() || !exists(folder + "/b")) {
                continue;
            }
            const FileActionFailure& failure = result.failures[0];
            const QString what = QStringLiteral("call %1: %2").arg(number).arg(failure.reason);
            QVERIFY2(failure.outcome != FileOutcome::OriginalGone, qPrintable(what));
            if (failure.outcome == FileOutcome::BothStay) {
                ++countBoth;
                QVERIFY2(isWhole(folder + "/b", isFolder) && exists(there), qPrintable(what));
            }
        }
        QVERIFY(countBoth > 0);
    }

    /// The file has two names. One gets another name, and the other one goes. Then the count of
    /// the links is less by one, as after a deletion.
    void renamedFileWithTwoNames()
    {
        QVERIFY(put(from("a"), "text") && ::link(from("a").constData(), from("second").constData()) == 0
                && setTime(from("a"), kOldTime));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && isRemovalIn(call, from())) {
                isDone = true;
                ::rename(from("a").constData(), from("c").constData());
                ::unlink(from("second").constData());
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        QCOMPARE(content(from("c")), QByteArray("text"));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
    }

    /// Another entry has the name for the copy only, and the recorded one is deleted then. The
    /// other one is still there, but it is not the original.
    void otherEntryIsNotTheOriginal()
    {
        QVERIFY(putSource(from("a"), false) && put(from("other"), "text 2") && setTime(from("other"), kOldTime));
        // The library records "a" twice when its last change is in the present step of the clock.
        QVERIFY(FileCalls::waitForALaterTime(root(), from("a")));
        bool isExchanged = false;
        FileCalls::setHook([&, opens = 0](const Call& call) mutable {
            // The count opens the name, then the record, and then the transfer.
            if (call.function == "openat" && call.from == "a" && call.folder == from() && ++opens == 3) {
                isExchanged = true;
                ::rename(from("a").constData(), from("aside").constData());
                ::rename(from("other").constData(), from("a").constData());
            } else if (isExchanged && call.function == "fsync" && call.folder == desktop()) {
                ::rename(from("a").constData(), from("other").constData());
                clear(from("aside"));
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(content(at("a")), QByteArray("text 2"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        // Nothing has the original open, so a free name proves nothing.
        QVERIFY(result.failures[0].canOriginalBeThere);
        QVERIFY(!result.failures[0].isNewComplete);
    }

    // ── A disk with no count of links ──────────────────────────────────────

    void sourceOfADiskWithNoLinks_data()
    {
        QTest::addColumn<bool>("isDeleted");
        QTest::addColumn<bool>("isStarted");
        for (const bool isDeleted : {false, true}) {
            QTest::addRow("%s, at the start", isDeleted ? "deleted" : "renamed") << isDeleted << false;
            QTest::addRow("%s, in the middle", isDeleted ? "deleted" : "renamed") << isDeleted << true;
        }
    }

    /// The disk cannot tell that the source is deleted, so the move is no success.
    void sourceOfADiskWithNoLinks()
    {
        QFETCH(bool, isDeleted);
        QFETCH(bool, isStarted);
        QVERIFY(putSource(from("a"), true));
        FileCalls::setStat(noLinksOfFolders);
        FileCalls::setHook([=, count = 0](const Call& call) mutable {
            if (isRemovalIn(call, from("a")) && ++count == (isStarted ? 2 : 1)) {
                isDeleted ? clear(from("a")) : void(::rename(from("a").constData(), from("b").constData()));
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, SourceKept);
        const FileActionFailure& failure = result.failures[0];
        if (isDeleted) {
            QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
            QVERIFY(failure.isNewComplete);
        } else {
            QCOMPARE(failure.outcome, isStarted ? FileOutcome::OriginalPartial : FileOutcome::BothStay);
            QCOMPARE(names(from("b")).size(), isStarted ? 2 : 3);
        }
        QCOMPARE(names(at("a")), kFiles);
    }

    void targetOfADiskWithNoLinks_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::newRow("moved") << QByteArray("moved");
        QTest::newRow("deleted") << QByteArray("deleted");
    }

    void targetOfADiskWithNoLinks()
    {
        QFETCH(QByteArray, how);
        QVERIFY(putSource(at("a"), false));
        FileCalls::setStat(noLinksOfFolders);
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == from("Work")) {
                isDone = true;
                change(how);
            }
            return 0;
        });
        const FileActionResult result = moveToWork();
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].targetFolder,
                 how.startsWith("deleted") ? TargetFolder::Deleted : TargetFolder::Moved);
    }

    /// The folder is there, and only the file is missing.
    void missingFileOnADiskWithNoLinks()
    {
        FileCalls::setStat(noLinksOfFolders);
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" ? ENOENT : 0;
        });
        QVERIFY(put(at("a"), "text"));
        const FileActionResult result = wait((*m_actions)->rename("a", FileCalls::idAt(at("a")), QStringLiteral("b")));
        QVERIFY2(result.error != FileActionError::FolderUnusable, qPrintable(result.reason));
        QCOMPARE(result.folderState, FolderState::Ready);
    }

    // ── Hidden names ───────────────────────────────────────────────────────

    /// The library looks at the clock while the file has its hidden name. Another program
    /// replaces the test file of that look, and deletes the source. The move is complete, and
    /// the test file stays.
    void testFileThatStaysAfterASuccess()
    {
        QVERIFY(put(from("a"), "text") && setTime(from("a"), ::time(nullptr) + 7200));
        QByteArray aside;
        QByteArray left;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "renameat2" || call.folder != from() || !isHidden(call.to)) {
                return 0;
            }
            if (call.from == "a") {
                aside = call.to;
            } else if (!aside.isEmpty() && left.isEmpty() && isHidden(call.from)) {
                left = call.to;
                putAnother(from(call.from), "precious");
                clear(from(aside));
            }
            return 0;
        });
        const FileActionResult result = moveHere({"a"});
        ENDS(result, NoError);
        QVERIFY(!left.isEmpty());
        QCOMPARE(content(at("a")), QByteArray("text"));
        const List stays = names(from());
        QCOMPARE(stays.size(), 2); // with "Work"
        QCOMPARE(result.hiddenNames, List{stays[0]});
        QVERIFY(result.reason.contains(QString::fromUtf8(stays[0])));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveResultsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_moveresults.moc"
