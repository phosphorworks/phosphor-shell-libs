// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A move to another disk: a copy, and then the removal of the source. No fault and
// no other program may lead to a file that is at neither place.

#include "transfertest.h"

#include <QCoreApplication>

#include <algorithm>

#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

bool isInSource(const Call& call)
{
    return call.folder == from() || call.folder.startsWith(QByteArray(from() + '/'));
}

/// A call of the removal of the source. The library also tries the rename of the
/// disk with a hidden file next to the source, which is none.
bool removes(const Call& call)
{
    const bool isTrial = isHidden(call.from) && call.folder == from();
    return isInSource(call) && !isTrial
        && (call.function == "unlinkat" || (call.function == "renameat2" && isHidden(call.to)));
}

/// The folder "top" with files on two levels.
bool putTop()
{
    return putFolder(from("top/in")) && put(from("top/in/x"), "x") && put(from("top/y"), "y")
        && putLink(from("top/l"), "in/x");
}

bool isTop(const QByteArray& path)
{
    return names(path) == List{"in", "l", "y"} && names(path + "/in") == List{"x"} && content(path + "/in/x") == "x"
        && content(path + "/y") == "y" && linkText(path + "/l") == "in/x";
}

} // namespace

class MoveDiskTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult move(const List& names)
    {
        return m_actions->actions.wait((*m_actions)->moveHere(pathsOf(names)));
    }
    FileActionResult undo()
    {
        return m_actions->actions.wait((*m_actions)->undo());
    }

    /// The copy is complete, the source is there, and the result says so. It also says when another
    /// program took a part of the source away.
    void bothExist(const FileActionResult& result, bool isWhole = true)
    {
        ENDS(result, SourceKept);
        QCOMPARE(result.fileNames, List{"top"});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("top"));
        QCOMPARE(result.failures[0].outcome, isWhole ? FileOutcome::BothStay : FileOutcome::OriginalPartial);
        QCOMPARE(result.reason.contains(QLatin1String("both exist")), isWhole);
        QCOMPARE(names(desktop()), List{"top"});
        QVERIFY(isTop(at("top")));
        QVERIFY(!(*m_actions)->canUndo());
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
        FileCalls::setDisks({{from(), 77}});
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(from());
        clear(desktop()); // also what a test locked before it failed
    }

    void entriesMove()
    {
        QVERIFY(putTop() && put(from("a"), "text") && ::chmod(from("a").constData(), 0640) == 0
                && setTime(from("a"), 1000) && putLink(from("l"), "nowhere"));
        // Two names of one file, and the removal of one changes the other.
        QVERIFY(::link(from("top/y").constData(), from("top/in/y").constData()) == 0);
        const FileActionResult result = move({"top", "a", "l"});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, (List{"top", "a", "l"}));
        QCOMPARE(names(from()), List());
        QCOMPARE(names(desktop()), (List{"a", "l", "top"}));
        QCOMPARE(content(at("top/in/y")), QByteArray("y"));
        QCOMPARE(modeOf(at("a")) & 07777, mode_t(0640));
        QCOMPARE(statOf(at("a")).st_mtime, time_t(1000));
        QCOMPARE(names(trash() + "/files"), List()); // the source is no trash
        // The undo is the same move, with what changed since then.
        QVERIFY(put(at("top/in/new"), "new") && put(at("a"), "with my edits"));
        const FileActionResult undone = undo();
        ENDS(undone, NoError);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(from("a")), QByteArray("with my edits"));
        QCOMPARE(content(from("top/in/new")), QByteArray("new"));
        QCOMPARE(content(from("top/in/x")), QByteArray("x"));
        QCOMPARE(linkText(from("l")), QByteArray("nowhere"));
    }

    /// Each file and each folder is on the disk before the first file goes.
    void copyIsWrittenBeforeTheRemoval()
    {
        QVERIFY(putTop());
        List synced;
        bool isEarly = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "fsync" && !isInSource(call)) {
                synced.append(call.folder);
                // The last one is the folder that has the new name in its list.
                isEarly = isEarly || exists(at("top")) != (call.folder == desktop());
            } else if (removes(call)) {
                isEarly = isEarly || synced.size() != 5 || synced.constLast() != desktop();
            }
            return 0;
        });
        ENDS(move({"top"}), NoError);
        QVERIFY(!isEarly);
        QCOMPARE(synced.size(), 5);
        // Each folder comes after its content. The copy still had its hidden name.
        List inCopy;
        for (const QByteArray& path : synced.first(4)) {
            const qsizetype end = path.indexOf('/', desktop().size() + 1);
            inCopy.append(end < 0 ? QByteArray() : path.sliced(end));
        }
        QCOMPARE(inCopy.constLast(), QByteArray());
        QVERIFY(inCopy.indexOf("/in/x") < inCopy.indexOf("/in"));
        std::ranges::sort(inCopy);
        QCOMPARE(inCopy, (List{"", "/in", "/in/x", "/y"}));
        QCOMPARE(names(from()), List());
    }

    void missingRightIsFoundBeforeTheCopy_data()
    {
        QTest::addColumn<QByteArray>("folder");
        QTest::newRow("folder that holds it") << QByteArray();
        QTest::newRow("the folder") << QByteArray("top");
        QTest::newRow("a folder in it") << QByteArray("top/in");
    }

    void missingRightIsFoundBeforeTheCopy()
    {
        QFETCH(QByteArray, folder);
        QVERIFY(putTop());
        FileCalls::setLockedFolder(from(folder));
        int made = 0;
        FileCalls::setHook([&made](const Call& call) {
            made += call.function == "mkdirat" || call.function == "ioctl" ? 1 : 0;
            return 0;
        });
        ENDS(move({"top"}), NoPermission);
        QCOMPARE(made, 0);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
    }

    void unsafeSourceDiskIsRefusedBeforeTheCopy()
    {
        QVERIFY(putTop());
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && isInSource(call) && call.folder == from() && isHidden(call.from)
                ? EINVAL
                : 0;
        });
        ENDS(move({"top"}), NotSupported);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(from()), List{"top"});
        QCOMPARE(names(desktop()), List());
    }

    void testFileThatIsReplacedStays()
    {
        QVERIFY(putTop());
        ReplacedTestFile other;
        other.watch(0, 0);
        const FileActionResult result = move({"top"});
        QVERIFY(other.isThere());
        ENDS(result, OtherError);
        QCOMPARE(other.folder, from());
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
    }

    void whatCannotBeCopiedStays()
    {
        QVERIFY(putTop() && ::mkfifo(from("top/in/pipe").constData(), 0600) == 0);
        ENDS(move({"top"}), SpecialFile);
        QCOMPARE(names(from("top/in")), (List{"pipe", "x"}));
        QCOMPARE(names(desktop()), List());
        QVERIFY(::unlink(from("top/in/pipe").constData()) == 0);
        FileCalls::setDisks({{from("top/in"), 78}, {from(), 77}});
        ENDS(move({"top"}), OtherMount);
        // The top of a disk cannot go.
        FileCalls::setDisks({{from("top"), 78}, {from(), 77}});
        ENDS(move({"top"}), OtherMount);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
    }

    // ── The source changes ─────────────────────────────────────────────────

    /// The change comes after the copy, and before the source goes.
    void sourceThatChangesStaysWhole_data()
    {
        QTest::addColumn<QByteArray>("change");
        for (const char* const change : {"write", "same size and time", "replace", "new", "remove", "link"}) {
            QTest::newRow(change) << QByteArray(change);
        }
    }

    void sourceThatChangesStaysWhole()
    {
        QFETCH(QByteArray, change);
        QVERIFY(putTop() && setTime(from("top/y"), 1000));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (isDone || call.function != "fsync" || call.folder != desktop()) {
                return 0;
            }
            isDone = true;
            if (change == "write") {
                put(from("top/y"), "precious");
            } else if (change == "same size and time") {
                put(from("top/y"), "z");
                setTime(from("top/y"), 1000);
            } else if (change == "replace") {
                putAnother(from("top/in/x"), "z");
            } else if (change == "new") {
                put(from("top/in/new"), "precious");
            } else if (change == "remove") {
                ::unlink(from("top/y").constData());
            } else {
                ::unlink(from("top/l").constData());
                putLink(from("top/l"), "in/y");
            }
            return 0;
        });
        bothExist(move({"top"}), change != "remove");
        if (QTest::currentTestFailed()) {
            return;
        }
        QCOMPARE(names(from("top")), change == "remove" ? (List{"in", "l"}) : (List{"in", "l", "y"}));
        QCOMPARE(names(from("top/in")), change == "new" ? (List{"new", "x"}) : List{"x"});
        if (change == "write") {
            QCOMPARE(content(from("top/y")), QByteArray("precious"));
        }
    }

    void fileThatDisappears_data()
    {
        QTest::addColumn<bool>("isUndo");
        QTest::newRow("move") << false;
        QTest::newRow("undo") << true;
    }

    /// The file goes after the record of the source has the list of its folder, and before the record opens the
    /// file. The entry itself is still there.
    void fileThatDisappears()
    {
        QFETCH(bool, isUndo);
        QVERIFY(putTop());
        if (isUndo) {
            ENDS(move({"top"}), NoError);
        }
        const QByteArray source = isUndo ? at("top") : from("top");
        // The count of the progress opens the file first, and it tells no lost file. The record is the second.
        std::atomic<int> opens = 0;
        std::atomic<bool> isGone = false;
        FileCalls::setHook([&opens, &isGone, source](const Call& call) {
            if (call.function == "openat" && call.from == "y" && call.folder == source && ++opens == 2) {
                isGone = ::unlink(QByteArray(source + "/y").constData()) == 0;
            }
            return 0;
        });
        const FileActionResult result = isUndo ? undo() : move({"top"});
        QVERIFY(isGone);
        ENDS(result, ChangedSince);
        QVERIFY2(result.reason.contains(QLatin1String("another program changed \"top/y\"")), qPrintable(result.reason));
        QCOMPARE(names(source), (List{"in", "l"}));
        QCOMPARE(names(source + "/in"), List{"x"});
        QCOMPARE(names(isUndo ? from() : desktop()), List());
    }

    /// The change comes in the middle of the removal.
    void lateFileStays_data()
    {
        QTest::addColumn<QByteArray>("change");
        for (const char* const change :
             {"write", "same size and time", "write to a file with two names", "replace", "new"}) {
            QTest::newRow(change) << QByteArray(change);
        }
    }

    void lateFileStays()
    {
        QFETCH(QByteArray, change);
        QVERIFY(putFolder(from("top/in")) && put(from("top/in/x"), "old text") && put(from("top/in/y"), "old text")
                && setTime(from("top/in/x"), 1000) && setTime(from("top/in/y"), 1000));
        if (change.contains("two names")) {
            QVERIFY(::link(from("top/in/x").constData(), from("x2").constData()) == 0);
            QVERIFY(::link(from("top/in/y").constData(), from("y2").constData()) == 0);
        }
        QByteArray other;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            // Just before the first file goes. The other one is still there.
            if (isDone || !removes(call)) {
                return 0;
            }
            isDone = true;
            other = call.from == "x" ? "y" : "x";
            if (change.startsWith("write")) {
                put(from("top/in/" + other), "precious");
            } else if (change == "same size and time") {
                put(from("top/in/" + other), "precious");
                setTime(from("top/in/" + other), 1000);
            } else if (change == "replace") {
                putAnother(from("top/in/" + other), "precious");
            } else {
                other = "new";
                put(from("top/in/new"), "precious");
            }
            return 0;
        });
        const FileActionResult result = move({"top"});
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top/in")), List{other});
        QCOMPARE(content(from("top/in/" + other)), QByteArray("precious"));
        QCOMPARE(names(at("top/in")), (List{"x", "y"}));
        QCOMPARE(content(at("top/in/x")), QByteArray("old text"));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// Another file gets the name between the check and the removal.
    void fileThatTakesTheNameStays()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && removes(call)) {
                isDone = true;
                putAnother(from("a"), "precious");
            }
            return 0;
        });
        ENDS(move({"a"}), SourceKept);
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray("precious"));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// The copy is gone or is another file, so the source is the only one.
    /// A program with the open file writes after the file got its hidden name.
    void fileThatChangesUnderItsHiddenNameStays()
    {
        QVERIFY(put(from("a"), "text") && setTime(from("a"), 1000));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            const QByteArray path = call.folder + '/' + call.from;
            if (!isDone && call.function == "statx" && isInSource(call) && isHidden(call.from)
                && content(path) == "text") {
                isDone = true;
                put(path, "TEXT");
            }
            return 0;
        });
        ENDS(move({"a"}), SourceKept);
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray("TEXT"));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }
    /// As in /tmp: only the owner of a file can take it away.
    void fileOfAnotherInAStickyFolderIsRefused()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setUser(1234); // root can take each file away
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path == from() || path == from("a")) {
                info.stx_uid = 4321;
                info.stx_mode |= path == from() ? S_ISVTX : 0;
            }
        });
        int made = 0;
        FileCalls::setHook([&made](const Call& call) {
            made += call.function == "ioctl" ? 1 : 0;
            return 0;
        });
        ENDS(move({"a"}), NoPermission);
        QCOMPARE(made, 0);
        QCOMPARE(content(from("a")), QByteArray("text"));
        QCOMPARE(names(desktop()), List());
    }
    void sourceStaysWhenTheCopyIsGone_data()
    {
        QTest::addColumn<bool>("isReplaced");
        QTest::newRow("removed") << false;
        QTest::newRow("replaced") << true;
    }

    void sourceStaysWhenTheCopyIsGone()
    {
        QFETCH(bool, isReplaced);
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "fsync" && call.folder == desktop()) {
                if (isReplaced) {
                    putAnother(at("a"), "another");
                } else {
                    ::unlink(at("a").constData());
                }
            }
            return 0;
        });
        ENDS(move({"a"}), SourceKept);
        QCOMPARE(content(from("a")), QByteArray("text"));
    }

    /// The user deletes the new one while the source is compared with the copy. Then the
    /// source is the only one.
    void copyThatGoesDuringTheComparison_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<QByteArray>("change");
        for (const char* const name : {"a", "top"}) {
            for (const bool isUndo : {false, true}) {
                for (const char* const change : {"removed", "replaced", "folder moved"}) {
                    QTest::addRow("%s, %s, %s", name, isUndo ? "undo" : "move", change)
                        << QByteArray(name) << isUndo << QByteArray(change);
                }
            }
        }
    }

    void copyThatGoesDuringTheComparison()
    {
        QFETCH(QByteArray, name);
        QFETCH(bool, isUndo);
        QFETCH(QByteArray, change);
        QVERIFY(putTop() && put(from("a"), "text"));
        if (isUndo) {
            ENDS(move({name}), NoError);
        }
        const QByteArray source = isUndo ? desktop() : from();
        const QByteArray target = isUndo ? from() : desktop();
        const QByteArray away = root() + "/away";
        FileCalls::setDisks({{from(), 77}, {isUndo ? away : from(), 77}}); // a folder that moves stays on its disk
        bool isDone = false;
        FileCalls::setHook([&, isNamed = false](const Call& call) mutable {
            isNamed = isNamed || (call.function == "fsync" && call.folder == target);
            // The look at the new one is in its own folder.
            if (isDone || !isNamed || (call.folder != source && !call.folder.startsWith(QByteArray(source + '/')))) {
                return 0;
            }
            isDone = true;
            if (change == "folder moved") {
                ::rename(target.constData(), away.constData());
                return 0;
            }
            clear(target + '/' + name);
            if (change == "replaced") {
                put(target + '/' + name, "another");
            }
            return 0;
        });
        const FileActionResult result = isUndo ? undo() : move({name});
        FileCalls::setHook({});
        QVERIFY(isDone);
        if (change == "folder moved") {
            QVERIFY(::rename(away.constData(), target.constData()) == 0);
        }
        ENDS(result, SourceKept);
        QVERIFY(name == "a" ? content(source + "/a") == "text" : isTop(source + "/top"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, change == "folder moved" ? FileOutcome::BothStay : FileOutcome::Unchanged);
        QVERIFY(change != "replaced" || content(target + '/' + name) == "another");
        QVERIFY(!(*m_actions)->canUndo());
    }

    void copyThatGoesDuringTheRemoval_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("isReplaced");
        QTest::addColumn<bool>("isLate");
        for (const char* const name : {"a", "top"}) {
            for (const bool isUndo : {false, true}) {
                for (const bool isReplaced : {false, true}) {
                    for (const bool isLate : {false, true}) {
                        if (isLate && QByteArray(name) == "a") {
                            continue;
                        }
                        QTest::addRow("%s, %s, %s, %s", name, isUndo ? "undo" : "move",
                                      isReplaced ? "replaced" : "removed", isLate ? "first file" : "before it")
                            << QByteArray(name) << isUndo << isReplaced << isLate;
                    }
                }
            }
        }
    }

    /// The user deletes the new one after the last look before the removal, or while the
    /// first file goes. The removal stops there, because the rest is the only one.
    void copyThatGoesDuringTheRemoval()
    {
        QFETCH(QByteArray, name);
        QFETCH(bool, isUndo);
        QFETCH(bool, isReplaced);
        QFETCH(bool, isLate);
        QVERIFY(putTop() && put(from("a"), "text"));
        if (isUndo) {
            ENDS(move({name}), NoError);
        }
        const QByteArray source = isUndo ? desktop() : from();
        const QByteArray target = isUndo ? from() : desktop();
        bool isDone = false;
        FileCalls::setHook([&, isNamed = false, looks = 0](const Call& call) mutable {
            isNamed = isNamed || (call.function == "fsync" && call.folder == target);
            if (!isNamed || isDone) {
                return 0;
            }
            if (call.function == "statx" && call.folder == target && call.from == name) {
                ++looks;
                return 0;
            }
            const bool isSource = call.folder == source || call.folder.startsWith(QByteArray(source + '/'));
            if (!isSource || looks < 2 || (isLate && call.function != "unlinkat")) {
                return 0;
            }
            isDone = true;
            clear(target + '/' + name);
            if (isReplaced) {
                put(target + '/' + name, "another");
            }
            return 0;
        });
        const FileActionResult result = isUndo ? undo() : move({name});
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, isLate ? FileOutcome::OriginalPartial : FileOutcome::Unchanged);
        QVERIFY(!result.failures[0].isNewComplete);
        QVERIFY(result.reason.contains(QLatin1String("the new one")));
        if (isLate) {
            const QByteArray top = source + "/top";
            const int count =
                int(exists(top + "/y")) + int(exists(top + "/in/x")) + int(linkText(top + "/l") == "in/x");
            QCOMPARE(count, 2);
        } else {
            QVERIFY(name == "a" ? content(source + "/a") == "text" : isTop(source + "/top"));
        }
        QVERIFY(!isReplaced || content(target + '/' + name) == "another");
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The right goes after the copy. A removal would then empty the folder in part.
    void rightThatGoesLateLeavesBoth_data()
    {
        QTest::addColumn<QByteArray>("folder");
        QTest::newRow("folder that holds it") << QByteArray();
        QTest::newRow("the folder") << QByteArray("top");
        QTest::newRow("a folder in it") << QByteArray("top/in");
    }

    void rightThatGoesLateLeavesBoth()
    {
        QFETCH(QByteArray, folder);
        QVERIFY(putTop());
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "fsync" && call.folder == desktop()) {
                FileCalls::setLockedFolder(from(folder));
            }
            return 0;
        });
        const FileActionResult result = move({"top"});
        bothExist(result);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QVERIFY2(result.reason.contains(QLatin1String("no right")), qPrintable(result.reason));
        QVERIFY(isTop(from("top")));
    }

    // ── The flush of the source ────────────────────────────────────────────

    /// The record is older than the flush, so a change at the flush is seen.
    void sourceIsRecordedBeforeItsFlush_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("the file") << QByteArray("top/y") << FileActionError::ChangedSince;
        QTest::newRow("a new file") << QByteArray("top/new") << FileActionError::SourceKept;
    }

    void sourceIsRecordedBeforeItsFlush()
    {
        QFETCH(QByteArray, change);
        QFETCH(FileActionError, expected);
        QVERIFY(putTop());
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "sync_file_range" && call.folder == from("top/y")) {
                put(from(change), "Z");
            }
            return 0;
        });
        const FileActionResult result = move({"top"});
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QCOMPARE(content(from(change)), QByteArray("Z"));
        QCOMPARE(names(desktop()), expected == FileActionError::SourceKept ? List{"top"} : List());
    }

    /// Only the content of a mapped file can change with no sign. A flush of the folders
    /// takes long and shows nothing more.
    void onlyTheFilesOfTheSourceAreFlushed()
    {
        QVERIFY(putTop());
        List folders;
        List files;
        FileCalls::setHook([&](const Call& call) {
            if (isInSource(call) && (call.function == "sync_file_range" || call.function == "fsync")) {
                (call.function == "fsync" ? folders : files).append(call.folder);
            }
            return 0;
        });
        ENDS(move({"top"}), NoError);
        std::ranges::sort(files);
        QCOMPARE(files, (List{from("top/in/x"), from("top/y")}));
        QCOMPARE(folders, List());
        QVERIFY(isTop(at("top")));
    }

    void copyDoesNotFlushTheSource()
    {
        QVERIFY(putTop());
        int count = 0;
        FileCalls::setHook([&count](const Call& call) {
            count += call.function == "sync_file_range" || call.function == "fsync" ? 1 : 0;
            return 0;
        });
        ENDS(m_actions->actions.wait((*m_actions)->copyHere(pathsOf({"top"}))), NoError);
        QCOMPARE(count, 0);
        QVERIFY(isTop(at("top")));
    }

    void fileThatIsOnlyReadableMoves()
    {
        QVERIFY(put(from("a"), "text") && ::chmod(from("a").constData(), 0400) == 0);
        ENDS(move({"a"}), NoError);
        QCOMPARE(names(from()), List());
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void flushThatFails_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("isMoved");
        for (const int error : {EIO, ENODEV, EINVAL, EROFS, ENOSYS, ESPIPE, EOPNOTSUPP}) {
            QTest::newRow(::strerrorname_np(error)) << error << (error != EIO && error != ENODEV);
        }
    }

    void flushThatFails()
    {
        QFETCH(int, error);
        QFETCH(bool, isMoved);
        QVERIFY(putTop());
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == "sync_file_range" && call.folder == from("top/y");
            count += isIt ? 1 : 0;
            return isIt ? error : 0;
        });
        const FileActionResult result = move({"top"});
        QCOMPARE(count, 1);
        QCOMPARE(names(from()), isMoved ? List() : List{"top"});
        QCOMPARE(names(desktop()), isMoved ? List{"top"} : List());
        QVERIFY(isTop(isMoved ? at("top") : from("top")));
        if (isMoved) {
            ENDS(result, NoError);
        } else {
            ENDS(result, OtherError);
            QCOMPARE(result.failures.size(), 1);
            QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        }
    }

    void flushOnAFullDiskSaysSo()
    {
        QVERIFY(put(from("a"), "text"));
        for (const int error : {ENOSPC, EDQUOT}) {
            FileCalls::setHook([error](const Call& call) {
                return call.function == "sync_file_range" ? error : 0;
            });
            const FileActionResult result = move({"a"});
            ENDS(result, DiskFull);
            QVERIFY2(result.reason.contains(QLatin1String("its own disk is full")), qPrintable(result.reason));
            QCOMPARE(content(from("a")), QByteArray("text"));
            QCOMPARE(names(desktop()), List());
        }
    }

    void newEntryKeepsItsNumberUntilTheEnd_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("file") << QByteArray("a");
        QTest::newRow("folder") << QByteArray("top");
    }

    /// FAT gives a file another inode number when the kernel had to forget it, and that
    /// happens only while no program has it open. The fake does the same. It begins with
    /// the comparison of the source, which can take long.
    void newEntryKeepsItsNumberUntilTheEnd()
    {
        QFETCH(QByteArray, name);
        QVERIFY(put(from("a"), "text") && putTop());
        std::atomic_bool isForgotten = false;
        FileCalls::setForgets(at(name), isForgotten);
        FileCalls::setHook([&, isNamed = false](const Call& call) mutable {
            isNamed = isNamed || (call.function == "fsync" && call.folder == desktop());
            isForgotten = isForgotten || (isNamed && isInSource(call));
            return 0;
        });
        const FileActionResult result = move({name});
        QVERIFY(isForgotten);
        ENDS(result, NoError);
        QVERIFY(!exists(from(name)));
        QVERIFY(name == "a" ? content(at("a")) == "text" : isTop(at("top")));
    }

    /// The disk of the target gives each name its own inode number, so nobody can
    /// tell if the copy is still there.
    void sourceStaysWhenTheDiskCannotTell()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && !isInSource(call) ? EINVAL : 0;
        });
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path.startsWith(desktop()) && !S_ISDIR(info.stx_mode)) {
                info.stx_ino = qHash(path, 1);
            }
        });
        const FileActionResult result = move({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(content(from("a")), QByteArray("text"));
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(names(desktop()), List{"a"});
    }

    /// The target folder gets another place, such as the trash. The source is not
    /// removed for a copy that the user does not see there.
    void sourceStaysWhenTheTargetMovesAway_data()
    {
        QTest::addColumn<bool>("isNamed");
        QTest::addColumn<bool>("hasNewFolder");
        QTest::newRow("before the name") << false << false;
        QTest::newRow("before the name, with a new folder") << false << true;
        QTest::newRow("after the name") << true << false;
        QTest::newRow("after the name, with a new folder") << true << true;
    }

    void sourceStaysWhenTheTargetMovesAway()
    {
        QFETCH(bool, isNamed);
        QFETCH(bool, hasNewFolder);
        QVERIFY(put(at("a"), "text") && put(at("b"), "text") && putFolder(from("t")));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            const bool isIt = call.function == "fsync" && (call.folder == from("t")) == isNamed;
            if (!isDone && isIt) {
                isDone = true;
                ::rename(from("t").constData(), from("gone").constData());
                if (hasNewFolder) {
                    putFolder(from("t"));
                }
            }
            return 0;
        });
        const FileActionResult result =
            m_actions->actions.wait((*m_actions)->moveTo({"a", "b"}, idsOf({"a", "b"}), from("t")));
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.failures[0].error, isNamed ? FileActionError::SourceKept : FileActionError::FolderUnusable);
        QCOMPARE(result.failures[1].error, FileActionError::FolderUnusable);
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QCOMPARE(names(from("gone")), isNamed ? List{"a"} : List());
        QCOMPARE(names(from("t")), List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    // ── Faults ─────────────────────────────────────────────────────────────

    void syncThatFails_data()
    {
        QTest::addColumn<int>("number");
        for (int number = 1; number <= 5; ++number) {
            QTest::addRow("%d", number) << number;
        }
    }

    void syncThatFails()
    {
        QFETCH(int, number);
        QVERIFY(putTop());
        FileCalls::setHook([=, count = 0](const Call& call) mutable {
            return call.function == "fsync" && !isInSource(call) && ++count == number ? EIO : 0;
        });
        const FileActionResult result = move({"top"});
        QVERIFY(isTop(from("top")));
        if (number < 5) {
            ENDS(result, OtherError);
            QCOMPARE(names(desktop()), List());
        } else {
            bothExist(result); // the name was given before
        }
    }

    void copyThatFailsLeavesTheSource()
    {
        QVERIFY(putTop());
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.to == "y" && !isInSource(call) ? ENOSPC : 0;
        });
        ENDS(move({"top"}), DiskFull);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
    }

    void removalThatFails_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("aside") << QByteArray("renameat2");
        QTest::newRow("unlink") << QByteArray("unlinkat");
    }

    void removalThatFails()
    {
        QFETCH(QByteArray, function);
        QVERIFY(putTop());
        FileCalls::setHook([=](const Call& call) {
            return removes(call) && call.function == function && call.folder != from() ? EIO : 0;
        });
        bothExist(move({"top"}));
        QVERIFY(isTop(from("top"))); // also no hidden name
    }

    // ── Stop ───────────────────────────────────────────────────────────────

    void cancelBeforeTheNameLeavesTheSource()
    {
        QVERIFY(putTop() && put(from("a"), "text"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "fsync" && call.folder != desktop();
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"top", "a"}));
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        ENDS(m_actions->actions.wait(id), Canceled);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(from()), (List{"a", "top"}));
        QCOMPARE(names(desktop()), List());
    }

    /// The entry with its new name comes to its end, and the next one stays.
    void cancelBeforeTheRemovalLeavesBoth_data()
    {
        QTest::addColumn<bool>("isLast");
        QTest::newRow("last entry") << true;
        QTest::newRow("another one waits") << false;
    }

    void cancelBeforeTheRemovalLeavesBoth()
    {
        QFETCH(bool, isLast);
        QVERIFY(putTop() && put(from("z"), "text"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "fsync" && call.folder == desktop(); // the copy has its name
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf(isLast ? List{"top"} : List{"top", "z"}));
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        QCOMPARE(result.error, isLast ? FileActionError::SourceKept : FileActionError::Canceled);
        QCOMPARE(result.fileNames, List{"top"});
        QVERIFY(!result.failures.isEmpty());
        QCOMPARE(result.failures[0].error, FileActionError::SourceKept);
        QCOMPARE(result.failures[0].fileName, from("top"));
        QVERIFY2(result.failures[0].reason.contains(QLatin1String("canceled"))
                     && result.failures[0].reason.contains(QLatin1String("both exist")),
                 qPrintable(result.failures[0].reason));
        QVERIFY(isTop(at("top")));
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(from()), (List{"top", "z"}));
        QCOMPARE(names(desktop()), List{"top"});
        QVERIFY(!(*m_actions)->canUndo());
    }

    void cancelDuringTheRemovalEndsTheEntry()
    {
        QVERIFY(putTop() && put(from("z"), "text"));
        Gate gate;
        gate.hold(removes);
        const quint64 id = (*m_actions)->moveHere(pathsOf({"top", "z"}));
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(result, Canceled);
        QCOMPARE(result.fileNames, List{"top"});
        QVERIFY(isTop(at("top")));
        QCOMPARE(names(from()), List{"z"});
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
    }

    /// The program ends in the middle of the removal.
    void destructorLeavesNoFileAtNeitherPlace()
    {
        QVERIFY(putTop());
        QSemaphore started;
        std::atomic<bool> isEnding = false;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (!isDone && removes(call)) {
                isDone = true;
                started.release();
                FileCalls::waitUntilMainWaits(isEnding);
            }
            return 0;
        });
        (*m_actions)->moveHere(pathsOf({"top"}));
        const bool isStarted = waitFor(started);
        isEnding = true;
        m_actions->actions.end();
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY(isStarted);
        QCOMPARE(names(desktop()), List{"top"});
        QVERIFY(isTop(at("top")));
        QVERIFY(exists(from("top"))); // the removal stopped
        QCOMPARE(names(from()), List{"top"});
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    /// The undo is as safe as the move.
    /// The undo makes the folder again, and a folder with setgid gives the bit to it.
    void undoKeepsTheSetgidOfTheOldPlace()
    {
        QVERIFY(putTop() && ::chmod(from("top").constData(), 0755) == 0);
        ENDS(move({"top"}), NoError);
        QCOMPARE(modeOf(at("top")) & 07777, mode_t(0755));
        if (::chmod(from().constData(), 02755) != 0) {
            QCOMPARE(errno, EPERM);
            QSKIP("no folder can get setgid here");
        }
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
        QCOMPARE(modeOf(from("top")) & 07777, mode_t(02755));
    }

    void undoThatFailsLeavesTheEntry_data()
    {
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("full disk") << QByteArray("full") << FileActionError::DiskFull;
        QTest::newRow("name taken") << QByteArray("taken") << FileActionError::Exists;
        QTest::newRow("taken at the end") << QByteArray("late") << FileActionError::Exists;
        QTest::newRow("cancel") << QByteArray("cancel") << FileActionError::Canceled;
    }

    void undoThatFailsLeavesTheEntry()
    {
        QFETCH(QByteArray, fault);
        QFETCH(FileActionError, expected);
        QVERIFY(putTop());
        ENDS(move({"top"}), NoError);
        QVERIFY(fault != "taken" || put(from("top"), "precious"));
        Gate gate;
        if (fault == "cancel") {
            gate.hold([](const Call& call) {
                return call.function == "ioctl";
            });
        } else {
            FileCalls::setHook([=](const Call& call) {
                if (fault == "late" && call.function == "renameat2" && call.to == "top" && isInSource(call)) {
                    put(from("top"), "precious");
                }
                return fault == "full" && call.function == "openat" && call.to == "y" && isInSource(call) ? ENOSPC : 0;
            });
        }
        const quint64 id = (*m_actions)->undo();
        if (fault == "cancel") {
            const bool isReached = waitFor(gate.reached);
            (*m_actions)->cancel(id);
            gate.goOn.release();
            QVERIFY(isReached);
        }
        const FileActionResult undone = m_actions->actions.wait(id);
        QVERIFY2(undone.error == expected, qPrintable(undone.reason));
        QVERIFY(undone.isUndo);
        QVERIFY(isTop(at("top")));
        const bool isTaken = fault == "taken" || fault == "late";
        QCOMPARE(names(from()), isTaken ? List{"top"} : List());
        QVERIFY(!isTaken || content(from("top")) == "precious");
    }

    void undoHasProgressAndStopsNoOtherAction()
    {
        QVERIFY(putTop());
        ENDS(move({"top"}), NoError);
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "ioctl";
        });
        const quint64 id = (*m_actions)->undo();
        const bool isReached = waitFor(gate.reached);
        const FileActionError other = m_actions->actions.wait((*m_actions)->makeFolder(QStringLiteral("folder"))).error;
        const bool isRunning = !m_actions->actions.hasEnded(id);
        gate.goOn.release();
        QVERIFY(isReached && isRunning);
        QCOMPARE(other, FileActionError::NoError);
        ENDS(m_actions->actions.wait(id), NoError);
        const auto last = progress.last().at(0).value<FileTransferProgress>();
        QCOMPARE(last.id, id);
        QVERIFY(last.isTotalKnown);
        QCOMPARE(last.bytesTotal, quint64(2));
        QCOMPARE(last.bytesDone, quint64(2));
        QCOMPARE(last.entriesDone, quint64(5));
        QCOMPARE((*m_actions)->undoAction(), FileAction::NewFolder);
    }

    void undoOfAReplacementBringsTheOldBack()
    {
        QVERIFY(putTop() && put(at("top"), "old"));
        quint64 id = (*m_actions)->moveHere(pathsOf({"top"}));
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_actions->actions.wait(id), NoError);
        QCOMPARE(content(trashed("top")), QByteArray("old"));
        QCOMPARE(names(from()), List());
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
        QCOMPARE(content(at("top")), QByteArray("old"));

        // The first part of the undo fails.
        id = (*m_actions)->moveHere(pathsOf({"top"}));
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_actions->actions.wait(id), NoError);
        QVERIFY(put(from("top"), "precious"));
        ENDS(undo(), Exists);
        QVERIFY(isTop(at("top")));
        QCOMPARE(content(trashed("top")), QByteArray("old"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveDiskTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_movedisk.moc"
