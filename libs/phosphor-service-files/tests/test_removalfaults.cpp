// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A disk that deletes an entry and still reports an error, as when it loses the answer of its
// server. The removal of the source after a copy, the undo of a new entry and the test files of the
// library must tell what is really there.

#include "transfertest.h"

#include <QCoreApplication>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>

#include <linux/magic.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// Does what the call would do.
bool removeNow(const Call& call)
{
    const QByteArray path = call.folder + '/' + call.from;
    return ::unlink(path.constData()) == 0 || ::rmdir(path.constData()) == 0;
}

/// A file that the library makes only to test the disk.
bool isTestFile(const Call& call)
{
    const struct stat info = statOf(call.folder + '/' + call.from);
    return isHidden(call.from) && S_ISREG(info.st_mode) && info.st_size == 0;
}

} // namespace

class RemovalFaultsTest : public QObject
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
    FileActionResult move(const QByteArray& name) const
    {
        return wait((*m_actions)->moveHere(pathsOf({name})));
    }

    /// Starts the action on the entry "a".
    quint64 start(const QByteArray& way) const
    {
        FileActions& actions = *m_actions->actions;
        return way == "new folder" ? actions.makeFolder(QStringLiteral("n"))
            : way == "new link"    ? actions.makeLink("a", QStringLiteral("n"))
            : way == "trash"       ? actions.moveToTrash({"a"}, idsOf({"a"}))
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

    void eachRemovalWithAFalseFault_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("ofTestFiles");
        QTest::addColumn<int>("error");
        // The other actions remove nothing.
        for (const int error : {EIO, ENOENT, ESTALE}) {
            for (const char* const way : {"other disk", "folder to another disk"}) {
                for (const bool ofTestFiles : {false, true}) {
                    const char* const what = ofTestFiles ? "test files" : "entries";
                    QTest::addRow("%s, %s, error %d", way, what, error)
                        << QByteArray(way) << false << ofTestFiles << error;
                    QTest::addRow("undo: %s, %s, error %d", way, what, error)
                        << QByteArray(way) << true << ofTestFiles << error;
                }
            }
            for (const char* const way : {"new folder", "new link", "trash"}) {
                QTest::addRow("undo: %s, error %d", way, error) << QByteArray(way) << true << false << error;
            }
        }
    }

    /// Each removal of an action in turn is done and reports an error. The end is always that of a
    /// disk with no fault. The number of the test files depends on the clock of the disk, so the
    /// removals of the entries have a count of their own.
    void eachRemovalWithAFalseFault()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isUndo);
        QFETCH(bool, ofTestFiles);
        QFETCH(int, error);
        const bool isTree = way == "folder to another disk";
        const bool isOutside = isTree || way == "other disk";
        List normal;
        bool isEnd = false;
        int turns = 0;
        // The first turn has no fault.
        for (int number = 0; !isEnd; ++number, ++turns) {
            cleanup();
            init();
            const QByteArray entry = isOutside ? from("a") : at("a");
            QVERIFY(isTree ? putFolder(entry + "/in") && putFolder(entry + "/empty") && put(entry + "/in/x", "x")
                            && put(entry + "/y", "y")
                           : put(entry, "text"));
            if (isTree || way == "other disk") {
                FileCalls::setDisks({{from(), 77, false}});
            }
            int count = 0;
            bool isDone = false;
            const auto fault = [&](const Call& call) {
                if (call.function != "unlinkat" || isTestFile(call) != ofTestFiles || ++count != number) {
                    return 0;
                }
                isDone = removeNow(call);
                return isDone ? error : 0;
            };
            if (!isUndo) {
                FileCalls::setHook(fault);
            }
            const FileActionResult done = wait(start(way));
            FileCalls::setHook({});
            const QByteArray what = "removal " + QByteArray::number(number) + ": " + done.reason.toUtf8();
            QVERIFY2(done.error == FileActionError::NoError, what.constData());
            QCOMPARE(done.hiddenNames, List());
            if (isUndo) {
                FileCalls::setHook(fault);
                const FileActionResult undone = undo();
                FileCalls::setHook({});
                const QByteArray back = "removal " + QByteArray::number(number) + ": " + undone.reason.toUtf8();
                QVERIFY2(undone.error == FileActionError::NoError, back.constData());
                QCOMPARE(undone.hiddenNames, List());
            }
            const List now = names(desktop()) + List{"|"} + names(from()) + List{"|"} + names(trash() + "/files")
                + List{"|"} + names(trash() + "/info");
            normal = number == 0 ? now : normal;
            QCOMPARE(now, normal);
            QCOMPARE(std::ranges::count_if(now, isHidden), 0);
            // The last turn is the first one with no removal of its number.
            isEnd = number > count;
            QCOMPARE(isDone, number > 0 && !isEnd);
        }
        // One turn has no fault, and the last one has none too.
        QVERIFY(ofTestFiles ? turns > 2 : turns == 2 + (isTree ? 5 : 1));
    }

    void partThatWentIsTold_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("hasCount");
        QTest::addColumn<int>("error");
        for (const bool isFolder : {false, true}) {
            for (const bool isUndo : {false, true}) {
                for (const bool hasCount : {true, false}) {
                    for (const int error : {EIO, ENOENT, ESTALE}) {
                        QTest::addRow("%s, %s, %s, error %d", isFolder ? "folder" : "file", isUndo ? "undo" : "move",
                                      hasCount ? "links" : "no count of the links", error)
                            << isFolder << isUndo << hasCount << error;
                    }
                }
            }
        }
    }

    /// The first part of the source goes with an error, and nothing else can go. So the source is not
    /// whole any more, and the user must not take it for the complete one.
    void partThatWentIsTold()
    {
        QFETCH(bool, isFolder);
        QFETCH(bool, isUndo);
        QFETCH(bool, hasCount);
        QFETCH(int, error);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x"))
                         : putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        if (isUndo) {
            ENDS(move("top"), NoError);
        }
        if (!hasCount) {
            // The open entry does not show the deletion then.
            FileCalls::setStat([](const QByteArray&, struct statx& info) {
                info.stx_nlink = 1;
            });
        }
        const QByteArray source = isUndo ? desktop() : from();
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isPart = call.folder == source + "/top";
            if (call.function != "unlinkat" || !(isPart || call.from == "top")) {
                return 0;
            }
            if (!isPart || isGone) {
                return EIO;
            }
            isGone = removeNow(call);
            return isGone ? error : 0;
        });
        const FileActionResult result = isUndo ? undo() : move("top");
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QCOMPARE(names(source + "/top").size(), isFolder ? 0 : 1);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(result.failures[0].isNewComplete);
        QCOMPARE(result.failures[0].hiddenNames, List());
        QVERIFY2(!result.reason.contains(QLatin1String("both exist")), qPrintable(result.reason));
        QCOMPARE(names((isUndo ? from() : desktop()) + "/top").size(), isFolder ? 1 : 2);
    }

    /// Another program gives the file its old name back at the moment of its removal. So all of the
    /// source is there.
    void partThatIsMovedDidNotGo()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x"));
        bool isMoved = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "unlinkat" || !(call.folder == from("top") || call.from == "top")) {
                return 0;
            }
            if (!isMoved) {
                isMoved =
                    ::rename(QByteArray(call.folder + '/' + call.from).constData(), from("top/x").constData()) == 0;
                return 0;
            }
            return EIO;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isMoved);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("top/x")), QByteArray("x"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
    }

    void partThatAnotherProgramDeletes_data()
    {
        QTest::addColumn<QByteArray>("moment");
        for (const char* const moment : {"hidden name", "rename", "removal of the folder", "opening"}) {
            QTest::newRow(moment) << QByteArray(moment);
        }
    }

    /// Another program deletes a part of the source during the removal, and the rest stays. So the
    /// source is not whole.
    void partThatAnotherProgramDeletes()
    {
        QFETCH(QByteArray, moment);
        const bool isFolder = moment == "removal of the folder";
        const bool hasRest = moment == "opening";
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) : putFolder(from("top")) && put(from("top/x"), "x"));
        QVERIFY(!hasRest || put(from("top/y"), "y"));
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isPart = call.folder == from("top");
            const bool isRename = isPart && call.function == "renameat2" && isHidden(call.to);
            const bool isLook = isPart && call.function == "statx" && !call.from.isEmpty();
            if (hasRest && isRename) {
                // The first one stays, and the walk did not open the other one yet.
                clear(from(call.from == "x" ? "top/y" : "top/x"));
                isGone = true;
                return EIO;
            }
            if (!isGone
                && ((moment == "hidden name" && isLook && isHidden(call.from)) || (moment == "rename" && isRename)
                    || (isFolder && isLook))) {
                isGone = removeNow(call);
                return 0;
            }
            return call.function == "unlinkat" && call.from == "top" ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")).size(), hasRest ? 1 : 0);
        QCOMPARE(names(at("top")).size(), hasRest ? 2 : 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(result.failures[0].isNewComplete);
        QCOMPARE(result.failures[0].hiddenNames, List());
    }

    void partThatIsNotRemovedIsThere_data()
    {
        QTest::addColumn<QByteArray>("moment");
        for (const char* const moment :
             {"save", "save and a hidden name", "look at the folder", "opening", "another name"}) {
            QTest::newRow(moment) << QByteArray(moment);
        }
    }

    /// The library removes nothing: another program saves the file or gives it another name, or the disk
    /// refuses a look or the opening. Only a missing part makes the source incomplete.
    void partThatIsNotRemovedIsThere()
    {
        QFETCH(QByteArray, moment);
        const bool isFolder = moment == "look at the folder";
        const bool isOpening = moment == "opening";
        const bool isRenamed = moment == "another name";
        const bool staysHidden = moment == "save and a hidden name";
        const bool hasTwo = isOpening || isRenamed;
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) : putFolder(from("top")) && put(from("top/x"), "x"));
        QVERIFY(!hasTwo || put(from("top/y"), "y"));
        QByteArray hidden;
        QByteArray refused;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                return call.function == "unlinkat" && call.from == "top" ? EIO : 0;
            }
            if (call.function == "renameat2" && isHidden(call.to)) {
                // The walk did not open the other one yet.
                refused = call.from == "x" ? "y" : "x";
                if (isRenamed) {
                    ::rename(from("top/" + refused).constData(), from("top/z").constData());
                } else if (!isOpening) {
                    putAnother(from("top/x"), "new");
                }
                hidden = staysHidden ? call.to : QByteArray();
                return staysHidden ? 0 : EIO;
            }
            if (staysHidden && call.function == "renameat2") {
                return EIO;
            }
            if (isFolder && call.function == "statx" && call.from == "x") {
                refused = call.from;
                return EIO;
            }
            return isOpening && call.function == "openat" && call.from == refused ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(!refused.isEmpty());
        ENDS(result, SourceKept);
        const List now = names(from("top"));
        QCOMPARE(now.size(), hasTwo ? 2 : 1);
        QCOMPARE(now.contains("z"), isRenamed);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].hiddenNames, staysHidden ? List{"top/" + hidden} : List());
        QVERIFY(!staysHidden || content(from("top/" + hidden)) == "new");
    }

    void changeInTheOtherFolder_data()
    {
        QTest::addColumn<bool>("isNew");
        QTest::addColumn<bool>("isLinked");
        QTest::newRow("a part goes before the list of its folder") << false << false;
        QTest::newRow("one of two hard links goes") << false << true;
        QTest::newRow("a new file goes before its opening") << true << false;
    }

    /// Another program changes a folder of the source before the walk comes to it. The source misses a
    /// file only when the copy has that file.
    void changeInTheOtherFolder()
    {
        QFETCH(bool, isNew);
        QFETCH(bool, isLinked);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")) && putFolder(from("top/y")) && put(from("top/x/in"), "in")
                && (isLinked ? ::link(from("top/x/in").constData(), from("top/y/in").constData()) == 0
                             : put(from("top/y/in"), "in")));
        QByteArray other;
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && isHidden(call.to) && call.folder.startsWith(from("top/"))) {
                if (other.isEmpty()) {
                    other = call.folder == from("top/x") ? "top/y" : "top/x";
                    if (isNew) {
                        put(from(other + "/new"), "new");
                    } else {
                        clear(from(other + "/in"));
                        isGone = true;
                    }
                }
                return EIO;
            }
            if (isNew && call.function == "openat" && call.from == "new") {
                clear(from(other + "/new"));
                isGone = true;
            }
            // An empty folder stays too, so that only the missing file tells something.
            return call.function == "unlinkat" && (call.folder == from("top") || call.from == "top") ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, isNew ? FileOutcome::BothStay : FileOutcome::OriginalPartial);
        QCOMPARE(content(at(other + "/in")), QByteArray("in"));
    }

    void sourceThatIsNotSeenAsAWhole_data()
    {
        QTest::addColumn<bool>("isReplaced");
        QTest::newRow("another folder has its name") << true;
        QTest::newRow("the way up fails") << false;
    }

    /// The look at the rest does not see all of the source, and the library removed nothing. That is
    /// no sign of a missing part.
    void sourceThatIsNotSeenAsAWhole()
    {
        QFETCH(bool, isReplaced);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")) && putFolder(from("top/y")) && put(from("top/x/in"), "in")
                && put(from("top/y/in"), "in"));
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && isHidden(call.to) && call.folder.startsWith(from("top/"))) {
                isDone = isDone || !isReplaced
                    || (::rename(from("top").constData(), from("old").constData()) == 0 && putFolder(from("top")));
                return EIO;
            }
            return isDone && !isReplaced && call.function == "openat" && call.from == ".." ? ENOENT : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        const QByteArray whole = isReplaced ? "old" : "top";
        QVERIFY(exists(from(whole + "/x/in")) && exists(from(whole + "/y/in")));
    }

    /// Another program replaces a file by one with another name during the look at the rest. The copy
    /// does not have the new file, so it does not count as complete.
    void newFileDuringTheLastLook()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        QByteArray kept;
        bool isGone = false;
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                return 0;
            }
            if (isGone && call.function == "renameat2" && isHidden(call.to)) {
                kept = call.from;
                return EIO;
            }
            isGone = isGone || call.function == "unlinkat";
            if (!isDone && !kept.isEmpty() && call.function == "openat" && call.from == kept) {
                clear(from("top/" + kept));
                isDone = put(from("top/new"), "new");
            }
            return 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List{"new"});
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(!result.failures[0].isNewComplete);
    }

    void entriesThatChangeTheirPlaces_data()
    {
        QTest::addColumn<QByteArray>("moment");
        QTest::addColumn<bool>("isMissing");
        QTest::newRow("one file replaces the other") << QByteArray("replace") << true;
        QTest::newRow("each file gets the next name") << QByteArray("next") << false;
        QTest::newRow("a hard link gets a name, and the other one is saved") << QByteArray("links") << false;
        QTest::newRow("a hard link gets a name, and the other one goes") << QByteArray("link goes") << true;
        QTest::newRow("a file gets a name during the last look") << QByteArray("last look") << false;
    }

    /// Another program gives the files of the source other names, and the library removes nothing. One
    /// file does not count for two parts.
    void entriesThatChangeTheirPlaces()
    {
        QFETCH(QByteArray, moment);
        QFETCH(bool, isMissing);
        const auto in = [](const char* name) {
            return from(QByteArray("top/") + name);
        };
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(
            putFolder(from("top")) && put(in("x"), "x")
            && (moment.startsWith("link") ? ::link(in("x").constData(), in("y").constData()) == 0 : put(in("y"), "y")));
        int refused = 0;
        bool isDone = false;
        const auto change = [&] {
            if (moment == "links") {
                isDone = ::rename(in("y").constData(), in("z").constData()) == 0 && putAnother(in("x"), "new");
                return;
            }
            if (moment == "link goes") {
                isDone = ::rename(in("y").constData(), in("z").constData()) == 0 && ::unlink(in("x").constData()) == 0;
                return;
            }
            isDone = (moment == "replace" || ::rename(in("y").constData(), in("z").constData()) == 0)
                && (moment == "last look" || ::rename(in("x").constData(), in("y").constData()) == 0);
        };
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                return call.function == "unlinkat" && call.from == "top" ? EIO : 0;
            }
            const bool isRefused = call.function == "renameat2" && isHidden(call.to);
            refused += isRefused ? 1 : 0;
            const bool isLastLook = refused == 2 && call.function == "openat" && call.from == "y";
            if (!isDone && (moment == "last look" ? isLastLook : isRefused)) {
                change();
            }
            return isRefused ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")).size(), isMissing ? 1 : 2);
        QCOMPARE(result.failures[0].outcome, isMissing ? FileOutcome::OriginalPartial : FileOutcome::BothStay);
    }

    /// The library removes nothing, and another program deletes one part in each look at the rest.
    /// Then no look has seen all that is left, so the copy does not count as complete.
    void partsThatGoDuringEachLastLook()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y")
                && put(from("top/z"), "z"));
        int refused = 0;
        int gone = 0;
        bool isNewLook = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder == from() && call.from == "top") {
                isNewLook = isNewLook || (refused == 3 && call.function == "openat");
                return call.function == "unlinkat" ? EIO : 0;
            }
            if (call.folder != from("top")) {
                return 0;
            }
            if (call.function == "renameat2" && isHidden(call.to)) {
                ++refused;
                return EIO;
            }
            if (isNewLook && gone < 2 && call.function == "openat" && List{"x", "y", "z"}.contains(call.from)) {
                clear(from("top/" + call.from));
                isNewLook = false;
                ++gone;
            }
            return 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QCOMPARE(gone, 2);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")).size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(!result.failures[0].isNewComplete);
    }

    void otherNumbersAreNoLoss_data()
    {
        QTest::addColumn<bool>("isRemoval");
        QTest::newRow("before the comparison") << false;
        QTest::newRow("during the removal") << true;
    }

    /// A disk such as FAT can give each entry another number when it had to forget it. Each file is
    /// still at its place.
    void otherNumbersAreNoLoss()
    {
        QFETCH(bool, isRemoval);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")) && put(from("top/x/in"), "in") && put(from("top/y"), "y"));
        std::atomic<bool> isForgotten = false;
        FileCalls::setStat([&](const QByteArray& path, struct statx& info) {
            if (isForgotten && path.startsWith(from("top/"))) {
                info.stx_ino += 1'000'000'000;
            }
        });
        FileCalls::setHook([&](const Call& call) {
            const bool isRefused =
                call.function == "renameat2" && isHidden(call.to) && call.folder.startsWith(from("top"));
            isForgotten = isForgotten || isRefused || (!isRemoval && exists(at("top")));
            return isRefused ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QVERIFY(isForgotten);
        QCOMPARE(names(from("top")), (List{"x", "y"}));
        QCOMPARE(content(from("top/x/in")), QByteArray("in"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
    }

    /// Another program deletes a part of the source during the copy for a "Replace". Only the new entry
    /// has that part, so the undo must not put it into the trash.
    void partThatGoesDuringTheCopy()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y") && put(at("top"), "old"));
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            // The new entry has its name, and the removal did not begin.
            if (!isGone && exists(at("top/y"))) {
                clear(from("top/y"));
                isGone = call.function != "unlinkat" || call.folder != from("top");
            }
            return 0;
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"top"}));
        const FileConflict conflict = m_actions->conflict(id);
        QVERIFY(conflict.canReplace);
        (*m_actions)->answer(conflict.question, FileConflictAnswer::Replace);
        const FileActionResult result = wait(id);
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QVERIFY(isGone);
        QCOMPARE(names(from("top")), List{"x"});
        QCOMPARE(names(at("top")), (List{"x", "y"}));
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(!(*m_actions)->canUndo());
    }

    void changeDuringTheComparison_data()
    {
        QTest::addColumn<bool>("isMissing");
        QTest::newRow("a file goes") << true;
        QTest::newRow("a file gets another folder") << false;
    }

    /// Another program changes the source while the library compares it with its record. The walk does
    /// not find a file that it knows, and only a look at the rest tells if the file is there.
    void changeDuringTheComparison()
    {
        QFETCH(bool, isMissing);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")) && putFolder(from("top/y")) && put(from("top/x/in"), "in")
                && put(from("top/y/in"), "in"));
        QByteArray first;
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isFolder = call.folder == from("top") && (call.from == "x" || call.from == "y");
            const bool isPart = call.from == "in" && call.folder.startsWith(from("top/"));
            if (isDone || call.function != "openat" || !(isFolder || isPart) || !exists(at("top/y/in"))) {
                return 0;
            }
            if (isMissing && isPart) {
                isDone = ::unlink(QByteArray(call.folder + "/in").constData()) == 0;
            } else if (!isMissing && isFolder && !first.isEmpty() && call.from != first) {
                // The walk was in the first folder, and it did not list this one.
                isDone =
                    ::rename(from("top/" + call.from + "/in").constData(), from("top/" + first + "/new").constData())
                    == 0;
            }
            first = isFolder && first.isEmpty() ? call.from : first;
            return 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isDone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top/x")).size() + names(from("top/y")).size(), isMissing ? 1 : 2);
        QCOMPARE(result.failures[0].outcome, isMissing ? FileOutcome::OriginalPartial : FileOutcome::BothStay);
    }

    /// The first look at the rest finds a missing part, and the disk refuses the second one. The missing
    /// part still counts.
    void missingPartAndAFailedSecondLook()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        QByteArray kept;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder == from() && call.from == "top") {
                looks += !kept.isEmpty() && call.function == "openat" ? 1 : 0;
                return call.function == "unlinkat" ? EIO : 0;
            }
            if (call.folder != from("top")) {
                return 0;
            }
            if (call.function == "renameat2" && isHidden(call.to)) {
                kept = call.from;
                clear(from(kept == "x" ? "top/y" : "top/x"));
                return EIO;
            }
            return looks == 2 && call.function == "openat" && call.from == kept ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QCOMPARE(looks, 2);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List{kept});
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(!result.failures[0].isNewComplete);
    }

    void saveThatGetsItsNameWithAnError_data()
    {
        QTest::addColumn<int>("refused");
        for (const int refused : {0, 1, 2, 3}) {
            QTest::addRow("%d looks fail", refused) << refused;
        }
    }

    /// Another program saves the file directly before it gets its hidden name. The disk gives the name
    /// back with an error, and the first looks after it fail. The deletion of the old version is no
    /// removal of the new one.
    void saveThatGetsItsNameWithAnError()
    {
        QFETCH(int, refused);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(put(from("a"), "old"));
        QByteArray hidden;
        bool isBack = false;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from() || !exists(at("a"))) {
                return 0;
            }
            if (call.function == "renameat2" && hidden.isEmpty() && isHidden(call.to)) {
                hidden = call.to;
                putAnother(from("a"), "new");
                return 0;
            }
            if (call.function == "renameat2" && !isBack && call.from == hidden) {
                isBack = ::rename(from(hidden).constData(), from("a").constData()) == 0;
                return EIO;
            }
            return isBack && call.function == "statx" && ++looks <= refused ? EIO : 0;
        });
        const FileActionResult result = move("a");
        FileCalls::setHook({});
        QVERIFY(isBack);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    /// Another program saves the file directly before it gets its hidden name, and the disk does not
    /// give the name back. The old version is deleted, but the new one is there with the hidden name.
    void saveWithAHiddenNameIsTold()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(put(from("a"), "old"));
        QByteArray hidden;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "renameat2" || call.folder != from() || !exists(at("a"))) {
                return 0;
            }
            if (hidden.isEmpty() && isHidden(call.to)) {
                hidden = call.to;
                putAnother(from("a"), "new");
                return 0;
            }
            return EIO;
        });
        const FileActionResult result = move("a");
        FileCalls::setHook({});
        QVERIFY(!hidden.isEmpty());
        ENDS(result, SourceKept);
        QCOMPARE(content(from(hidden)), QByteArray("new"));
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(result.failures[0].hiddenNames, List{hidden});
        QVERIFY2(result.reason.contains(QLatin1String("has the name")), qPrintable(result.reason));
    }

    void partThatWentBesideAnUnreadableOne_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("hasCount");
        for (const bool isFolder : {false, true}) {
            const char* const what = isFolder ? "folder" : "file";
            QTest::addRow("%s, no error", what) << isFolder << 0 << true;
            QTest::addRow("%s, error", what) << isFolder << EIO << true;
            QTest::addRow("%s, error, no count of the links", what) << isFolder << EIO << false;
        }
    }

    /// One part went, and the disk does not open the other one after that. So no list of what is left
    /// tells what is missing, and the removal itself must tell it.
    void partThatWentBesideAnUnreadableOne()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, error);
        QFETCH(bool, hasCount);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) && putFolder(from("top/y"))
                         : putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        if (!hasCount) {
            FileCalls::setStat([](const QByteArray&, struct statx& info) {
                info.stx_nlink = 1;
            });
        }
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                return 0;
            }
            if (!isGone && call.function == "unlinkat") {
                // With no error, the call itself removes it.
                isGone = error == 0 || removeNow(call);
                return error;
            }
            return isGone && call.function == "openat" && (call.from == "x" || call.from == "y") ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")).size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
    }

    /// The disk removes two files with an error, and no look tells it. So `reason` says of none that it
    /// has a hidden name.
    void namesThatNobodyCanSee()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        FileCalls::setStat([](const QByteArray&, struct statx& info) {
            info.stx_nlink = 1;
        });
        List gone;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                // The folder stays, so that there is a result to tell.
                return call.function == "unlinkat" && call.from == "top" ? EIO : 0;
            }
            if (call.function == "unlinkat" && removeNow(call)) {
                gone.append(call.from);
                return EIO;
            }
            return call.function == "statx" && gone.contains(call.from) ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QCOMPARE(gone.size(), 2);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].hiddenNames.size(), 2);
        QVERIFY2(result.reason.contains(QLatin1String("and 1 more can have another name too")),
                 qPrintable(result.reason));
    }

    /// The disk removes an empty folder with an error, and another program makes a new one at once.
    void folderWithAnotherAtItsNameWent()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")));
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "unlinkat" || !(call.folder == from("top") || call.from == "top")) {
                return 0;
            }
            if (!isGone && call.from == "x") {
                // Before the removal, so that it has another number.
                isGone = putFolder(from("new")) && removeNow(call)
                    && ::rename(from("new").constData(), from("top/x").constData()) == 0;
            }
            return EIO;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List{"x"});
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
    }

    /// Another program put a file into the folder, so the disk does not remove it. No look works
    /// after that, but the error says that the folder is there.
    void fullFolderDidNotGo()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top/x")));
        bool isFull = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.folder == from("top")) {
                isFull = put(from("top/x/new"), "new");
                return 0;
            }
            const bool isLook = call.function == "statx" || call.function == "openat";
            return isFull && isLook && call.folder == from("top") ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isFull);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("top/x/new")), QByteArray("new"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
    }

    void partThatStaysDidNotGo_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("isUnreadable");
        for (const bool isFolder : {false, true}) {
            for (const int error : {EIO, ENOENT}) {
                const char* const what = isFolder ? "folder" : "file";
                QTest::addRow("%s, error %d", what, error) << isFolder << error << false;
                QTest::addRow("%s, error %d, no later opening", what, error) << isFolder << error << true;
            }
        }
    }

    /// The disk removes nothing. An error alone, such as "missing", is no proof. A look
    /// at the name finds the part, also when the disk does not open it any more.
    void partThatStaysDidNotGo()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, error);
        QFETCH(bool, isUnreadable);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) : putFolder(from("top")) && put(from("top/x"), "x"));
        bool isOver = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isPart = call.folder == from("top");
            if (call.function == "unlinkat" && (isPart || call.from == "top")) {
                isOver = true;
                return error;
            }
            return isUnreadable && isOver && isPart && call.function == "openat" && call.from == "x" ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List{"x"});
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
    }

    void partThatNobodyCanSee_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("refused");
        QTest::addColumn<bool>("hasCount");
        QTest::newRow("file, each look, the open entry shows it") << false << 1000 << true;
        for (const bool isFolder : {false, true}) {
            const char* const what = isFolder ? "folder" : "file";
            QTest::addRow("%s, first look", what) << isFolder << 1 << false;
            QTest::addRow("%s, three looks", what) << isFolder << 3 << false;
            QTest::addRow("%s, each look", what) << isFolder << 1000 << false;
        }
    }

    /// The part is gone, and the disk refuses the first looks at the name. In most rows, the open entry
    /// does not show it too. The source must not count as whole.
    void partThatNobodyCanSee()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, refused);
        QFETCH(bool, hasCount);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) : putFolder(from("top")) && put(from("top/x"), "x"));
        if (!hasCount) {
            FileCalls::setStat([](const QByteArray&, struct statx& info) {
                info.stx_nlink = 1;
            });
        }
        QByteArray name;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            const bool isPart = call.folder == from("top");
            if (call.function == "unlinkat" && (isPart || call.from == "top")) {
                if (!isPart || !name.isEmpty() || !removeNow(call)) {
                    return EIO;
                }
                name = call.from;
                return EIO;
            }
            return !name.isEmpty() && isPart && call.from == name && call.function == "statx" && ++looks <= refused
                ? EIO
                : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(!name.isEmpty() && looks > (isFolder ? 0 : 1));
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List());
        QCOMPARE(names(at("top")), List{"x"});
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QCOMPARE(result.failures[0].hiddenNames, isFolder || hasCount || refused < 1000 ? List() : List{"top/" + name});
        QVERIFY2(!result.reason.contains(QLatin1String("has the name")), qPrintable(result.reason));
    }

    void partThatStaysAndAFailedLook_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("refused");
        // Only one look uses the name of a folder.
        QTest::newRow("folder, 1 look") << true << 1;
        for (const int refused : {1, 2, 3, 4, 5}) {
            QTest::addRow("file, %d looks", refused) << false << refused;
        }
    }

    /// The disk removes nothing, and it refuses the first looks after the error. A later look finds the
    /// part, so nothing is missing. A file has its hidden name then.
    void partThatStaysAndAFailedLook()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, refused);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(isFolder ? putFolder(from("top/x")) : putFolder(from("top")) && put(from("top/x"), "x"));
        bool isOver = false;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.folder != from("top")) {
                return 0;
            }
            if (call.function == "unlinkat") {
                isOver = true;
                return EIO;
            }
            if (isOver && call.function == "renameat2") {
                return EIO;
            }
            return isOver && call.function == "statx" && !call.from.isEmpty() && ++looks <= refused ? EIO : 0;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(looks >= refused);
        ENDS(result, SourceKept);
        const List now = names(from("top"));
        QCOMPARE(now.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].hiddenNames, isFolder ? List() : List{"top/" + now[0]});
    }

    void partThatGoesBeforeTheNewName_data()
    {
        QTest::addColumn<bool>("isNewGone");
        QTest::newRow("the new one stays") << false;
        QTest::newRow("the new one goes during the look at the source") << true;
    }

    /// Another program deletes a part of the source, and the disk reports an error for the new name. The
    /// copy then stays with the next try, and the source is not whole.
    void partThatGoesBeforeTheNewName()
    {
        QFETCH(bool, isNewGone);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            if (isNewGone && isGone && call.function == "openat" && call.folder == from() && exists(at("top"))) {
                clear(at("top"));
            }
            if (isGone || call.function != "renameat2" || !isHidden(call.from) || call.to != "top") {
                return 0;
            }
            clear(from("top/y"));
            isGone = true;
            return EIO;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), List{"x"});
        QCOMPARE(names(at("top")), isNewGone ? List() : (List{"x", "y"}));
        QCOMPARE(result.failures[0].newName, QByteArray(isNewGone ? "" : "top"));
        QCOMPARE(result.failures[0].outcome, isNewGone ? FileOutcome::Unchanged : FileOutcome::OriginalPartial);
        QVERIFY(!result.failures[0].isNewComplete);
        QVERIFY(!(*m_actions)->canUndo());
    }

    void partThatGoesBeforeAnError_data()
    {
        QTest::addColumn<bool>("isNewGone");
        QTest::addColumn<bool>("isSourceGone");
        QTest::newRow("the new one stays") << false << false;
        QTest::newRow("the new one goes too") << true << false;
        QTest::newRow("the source goes after the look at its parts") << false << true;
    }

    /// Another program deletes a part of the source when the copy has its name, and the disk of the new
    /// entry then reports an error. So the removal never starts, and the source is not whole all the same.
    void partThatGoesBeforeAnError()
    {
        QFETCH(bool, isNewGone);
        QFETCH(bool, isSourceGone);
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y"));
        bool isGone = false;
        FileCalls::setHook([&](const Call& call) {
            // The look at the parts opens the source, and the look at the whole one uses its name.
            if (isSourceGone && isGone && call.function == "statx" && call.folder == from() && call.from == "top") {
                clear(from("top"));
            }
            if (call.function != "fsync" || call.folder != desktop() || !exists(at("top"))) {
                return 0;
            }
            clear(from("top/y"));
            if (isNewGone) {
                clear(at("top"));
            }
            isGone = true;
            return EIO;
        });
        const FileActionResult result = move("top");
        FileCalls::setHook({});
        QVERIFY(isGone);
        ENDS(result, SourceKept);
        QCOMPARE(names(from("top")), isSourceGone ? List() : List{"x"});
        QCOMPARE(names(at("top")), isNewGone ? List() : (List{"x", "y"}));
        QCOMPARE(result.failures[0].outcome,
                 isNewGone          ? FileOutcome::Unchanged
                     : isSourceGone ? FileOutcome::OriginalGone
                                    : FileOutcome::OriginalPartial);
        QVERIFY(!result.failures[0].isNewComplete);
    }

    /// After a "Replace", the new file is the only whole one when a part of the source is gone. The
    /// undo must not take it for a second copy and put it into the trash.
    void undoAfterAReplacementKeepsTheOnlyOne()
    {
        FileCalls::setDisks({{from(), 77, false}});
        QVERIFY(putFolder(from("top")) && put(from("top/x"), "x") && put(from("top/y"), "y") && put(at("top"), "old"));
        bool isGone = false;
        bool isRefused = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isPart = call.folder == from("top");
            if (call.function == "unlinkat" && (isPart || call.from == "top")) {
                isGone = isGone || removeNow(call);
                return EIO;
            }
            const bool isLook = isGone && !isRefused && isPart && call.function == "statx";
            isRefused = isRefused || isLook;
            return isLook ? EIO : 0;
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"top"}));
        const FileConflict conflict = m_actions->conflict(id);
        QVERIFY(conflict.canReplace);
        (*m_actions)->answer(conflict.question, FileConflictAnswer::Replace);
        const FileActionResult result = wait(id);
        FileCalls::setHook({});
        QVERIFY(isRefused);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QCOMPARE(names(from("top")).size(), 1);
        QVERIFY(!(*m_actions)->canUndo());
        QCOMPARE(names(at("top")), (List{"x", "y"}));
    }

    void undoThatNobodyCanSee_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("error");
        for (const bool isFolder : {true, false}) {
            for (const int error : {EIO, ENOENT, ESTALE}) {
                QTest::addRow("%s, error %d", isFolder ? "folder" : "link", error) << isFolder << error;
            }
        }
    }

    /// The new entry is gone, and no look proves it. So the undo is not done, and it blames neither
    /// another program nor the desktop folder.
    void undoThatNobodyCanSee()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, error);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait(start(isFolder ? "new folder" : "new link")), NoError);
        std::atomic<bool> isOver = false;
        FileCalls::setStatError([&](const QByteArray&, int) {
            return isOver ? EIO : 0;
        });
        FileCalls::setHook([&](const Call& call) {
            if (!isOver && call.function == "unlinkat" && removeNow(call)) {
                isOver = true;
                return error;
            }
            return isOver && call.function == "statx" ? EIO : 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        FileCalls::setStatError({});
        QVERIFY(isOver);
        ENDS(result, OtherError);
        QVERIFY2(!result.reason.contains(QLatin1String("another program")), qPrintable(result.reason));
        QVERIFY2(result.reason.contains(QLatin1String("The disk does not tell if it is deleted")),
                 qPrintable(result.reason));
    }

    void undoOnNfs_data()
    {
        undoThatNobodyCanSee_data();
    }

    /// Nothing is open on NFS. The hidden name of the entry is free, and that is enough.
    void undoOnNfs()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, error);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait(start(isFolder ? "new folder" : "new link")), NoError);
        FileCalls::setDiskKind(NFS_SUPER_MAGIC);
        bool isOpen = true;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "unlinkat") {
                return 0;
            }
            isOpen = FileCalls::isOpen(call.folder + '/' + call.from);
            return removeNow(call) ? error : 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        ENDS(result, NoError);
        QVERIFY(!isOpen);
        QCOMPARE(names(desktop()), List{"a"});
    }

    /// Another program puts a file into the new folder on NFS and moves the folder away. That is no
    /// undo, although the hidden name is free.
    void undoOfAFullFolderThatMoves()
    {
        ENDS(wait(start("new folder")), NoError);
        FileCalls::setDiskKind(NFS_SUPER_MAGIC);
        bool isMoved = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "unlinkat") {
                return 0;
            }
            const QByteArray path = call.folder + '/' + call.from;
            isMoved = put(path + "/new", "new") && ::rename(path.constData(), from("away").constData()) == 0;
            return ENOTEMPTY;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        QVERIFY(isMoved);
        ENDS(result, ChangedSince);
        QCOMPARE(content(from("away/new")), QByteArray("new"));
    }

    void undoOfAnEntryThatStays_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("error");
        QTest::addColumn<int>("refused");
        for (const bool isFolder : {true, false}) {
            for (const int error : {EIO, ENOENT, ESTALE}) {
                for (const int refused : {0, 1}) {
                    QTest::addRow("%s, error %d, %d looks fail", isFolder ? "folder" : "link", error, refused)
                        << isFolder << error << refused;
                }
            }
        }
    }

    /// The disk removes nothing, so the entry has its name again and the undo fails.
    void undoOfAnEntryThatStays()
    {
        QFETCH(bool, isFolder);
        QFETCH(int, error);
        QFETCH(int, refused);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait(start(isFolder ? "new folder" : "new link")), NoError);
        bool isOver = false;
        int looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat") {
                isOver = true;
                return error;
            }
            return isOver && call.function == "statx" && ++looks <= refused ? EIO : 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QCOMPARE(names(desktop()), (List{"a", "n"}));
        QCOMPARE(result.reason.contains(QLatin1String("the disk did not remove it")), error != EIO);
        QVERIFY(!result.reason.contains(QLatin1String("does not tell")));
    }

    /// Another program moves the new link away at the moment of its removal, and the disk reports an
    /// error. The link is not deleted, and it is not the disk that kept it.
    void undoOfAnEntryThatMoves()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait(start("new link")), NoError);
        bool isMoved = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function != "unlinkat") {
                return 0;
            }
            isMoved = ::rename(QByteArray(call.folder + '/' + call.from).constData(), at("away").constData()) == 0;
            return EIO;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        QVERIFY(isMoved);
        ENDS(result, ChangedSince);
        QCOMPARE(names(desktop()), (List{"a", "away"}));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    RemovalFaultsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_removalfaults.moc"
