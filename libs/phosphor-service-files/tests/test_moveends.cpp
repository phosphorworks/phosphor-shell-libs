// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Each end of a move and of its undo: what the result tells must be what is on the
// disk. Also the undo of many entries, which has a limit of open files.

#include "transfertest.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QMetaObject>
#include <QTimer>

#include <algorithm>
#include <utility>

#include <sys/resource.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// How many files a program can have open in these tests.
constexpr rlim_t kFewFiles = 64;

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

/// The names that the library made, in the folder and in "top".
List hiddenNames(const QByteArray& folder)
{
    List all;
    for (const QByteArray& inner : List{"", "top/", "top/in/"}) {
        for (const QByteArray& name : names(folder + '/' + inner)) {
            if (isHidden(name)) {
                all.append(inner + name);
            }
        }
    }
    return all;
}

List sorted(List list)
{
    std::ranges::sort(list);
    return list;
}

/// Lets this process open only a few files.
class FewFiles
{
public:
    FewFiles()
    {
        ::getrlimit(RLIMIT_NOFILE, &m_before);
        rlimit few = m_before;
        few.rlim_cur = kFewFiles;
        ::setrlimit(RLIMIT_NOFILE, &few);
    }
    ~FewFiles()
    {
        ::setrlimit(RLIMIT_NOFILE, &m_before);
    }
    Q_DISABLE_COPY_MOVE(FewFiles)

private:
    rlimit m_before{};
};

/// Counts how often another part of the program could open nothing.
void countRefusedOpens(int& refused)
{
    FileCalls::setHook([&refused](const Call&) {
        const int file = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        refused += file < 0 ? 1 : 0;
        if (file >= 0) {
            ::close(file);
        }
        return 0;
    });
}

} // namespace

class MoveEndsTest : public QObject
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
    /// `wait()` looks each 10 ms, which is long for hundreds of actions.
    FileActionResult waitFast(quint64 id)
    {
        QEventLoop loop;
        connect(&*m_actions->actions, &FileActions::finished, &loop, [&](const FileActionResult& result) {
            if (result.id == id) {
                loop.quit();
            }
        });
        QTimer::singleShot(kTimeoutMs, &loop, &QEventLoop::quit);
        loop.exec();
        return m_actions->actions.wait(id);
    }
    void begin(bool hasTwoDisks)
    {
        m_actions.reset();
        FileCalls::end();
        FileCalls::setSkipsSync(true);
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        if (hasTwoDisks) {
            FileCalls::setDisks({{from(), 77}});
        }
        m_actions = std::make_unique<Session>();
    }

    /// `original` and `made` are the folders that hold "top". With `isBlind`, each later call of
    /// the disk fails, so the library cannot know that the original is there. Then it must not
    /// promise the original or a complete new one.
    static QByteArray findLie(const FileActionResult& result, const QByteArray& original, const QByteArray& made,
                              bool isBlind = false)
    {
        const bool isOriginal = exists(original + "/top");
        const bool isWhole = isTop(original + "/top");
        const bool isMade = isTop(made + "/top");
        const bool isNothingMade = !exists(made + "/top");
        const List hidden = hiddenNames(original) + hiddenNames(made);
        // When the disk refuses each look, the library also tells a name that a part can have.
        const bool isEachTold = isBlind && std::ranges::all_of(hidden, [&](const QByteArray& name) {
                                    return result.hiddenNames.contains(name);
                                });
        if (!isEachTold && sorted(result.hiddenNames) != sorted(hidden)) {
            return "the hidden names are " + hidden.join(',') + ", and not " + result.hiddenNames.join(',');
        }
        if (!hidden.isEmpty() && !result.reason.contains(QLatin1String(".phosphor-"))) {
            return "no text tells the hidden name " + hidden[0];
        }
        if (result.error == FileActionError::NoError) {
            return isMade && !isOriginal ? "" : "no error";
        }
        if (result.failures.isEmpty()) {
            return isWhole && isNothingMade ? "" : "the action could not begin";
        }
        if (result.failures.size() != 1) {
            return "not one failure";
        }
        const FileActionFailure& failure = result.failures[0];
        const bool saysBoth = failure.reason.contains(QLatin1String("both exist"));
        const bool saysPart = failure.reason.contains(QLatin1String("only a part of the old one"), Qt::CaseInsensitive);
        if (saysBoth != (failure.outcome == FileOutcome::BothStay)
            || saysPart != (failure.outcome == FileOutcome::OriginalPartial)
            || failure.reason.contains(QLatin1String("The new one is complete")) != failure.isNewComplete) {
            return "the text and the value differ";
        }
        switch (failure.outcome) {
        case FileOutcome::Unchanged:
            return isWhole && isNothingMade ? "" : "unchanged";
        case FileOutcome::BothStay:
            // The reason tells the hidden name of a file that could not get its name again.
            return isOriginal && (isWhole || !hidden.isEmpty()) && isMade ? "" : "both stay";
        case FileOutcome::OriginalPartial:
            return isOriginal && !isWhole && isMade ? "" : "a part stays";
        case FileOutcome::OriginalGone:
            return isBlind ? (failure.isNewComplete ? "the new one is complete" : "")
                           : (!isOriginal && isMade ? "" : "the original is gone");
        case FileOutcome::NewPartial:
            break;
        }
        return "it is no partial entry";
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        begin(true);
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(from());
        clear(desktop());
    }

    // ── Each end ───────────────────────────────────────────────────────────

    void resultIsWhatIsOnTheDisk_data()
    {
        QTest::addColumn<bool>("hasTwoDisks");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<QByteArray>("event");
        for (const bool hasTwoDisks : {true, false}) {
            for (const bool isUndo : {false, true}) {
                for (const char* const event : {"one fault", "faults from here on", "cancel"}) {
                    QTest::addRow("%s, %s, %s", hasTwoDisks ? "two disks" : "one disk", isUndo ? "undo" : "move", event)
                        << hasTwoDisks << isUndo << QByteArray(event);
                }
            }
        }
    }

    /// The event comes at the first call of the disk, then at the second one, and so on.
    void resultIsWhatIsOnTheDisk()
    {
        QFETCH(const bool, hasTwoDisks);
        QFETCH(const bool, isUndo);
        QFETCH(const QByteArray, event);
        begin(hasTwoDisks);
        bool isReached = true;
        int moments = 0;
        for (; isReached; ++moments) {
            clear(trash());
            clear(from());
            s_guard->resetDesktop();
            QVERIFY(putTop());
            if (isUndo) {
                ENDS(waitFast((*m_actions)->moveHere(pathsOf({"top"}))), NoError);
            }
            isReached = false;
            quint64 id = 0;
            QByteArray moment;
            FileCalls::setHook([&, count = 0](const Call& call) mutable {
                const int number = count++;
                if (number < moments || (isReached && event != "faults from here on")) {
                    return 0;
                }
                if (!isReached) {
                    moment = call.function + ' ' + call.from + "->" + call.to + " in " + call.folder;
                }
                isReached = true;
                if (event == "cancel") {
                    QMetaObject::invokeMethod(
                        &*m_actions->actions,
                        [&] {
                            (*m_actions)->cancel(id);
                        },
                        Qt::BlockingQueuedConnection);
                    return 0;
                }
                if (call.function == "close") {
                    return 0;
                }
                return EIO;
            });
            id = isUndo ? (*m_actions)->undo() : (*m_actions)->moveHere(pathsOf({"top"}));
            const FileActionResult result = waitFast(id);
            FileCalls::setHook({});
            const bool isBlind = event == "faults from here on";
            const QByteArray lie =
                isUndo ? findLie(result, desktop(), from(), isBlind) : findLie(result, from(), desktop(), isBlind);
            QVERIFY2(lie.isEmpty(),
                     qPrintable(QString::fromUtf8(lie) + QLatin1String(" | ") + result.reason
                                + QLatin1String(" | call ") + QString::number(moments) + QLatin1String(": ")
                                + QString::fromUtf8(moment)));
        }
        QVERIFY2(moments > 5, qPrintable(QString::number(moments)));
    }

    // ── The removal of the source ──────────────────────────────────────────

    void removalThatStopsInTheMiddle_data()
    {
        QTest::addColumn<bool>("isUndo");
        QTest::newRow("move") << false;
        QTest::newRow("undo") << true;
    }

    void removalThatStopsInTheMiddle()
    {
        QFETCH(const bool, isUndo);
        QVERIFY(putTop());
        if (isUndo) {
            ENDS(move({"top"}), NoError);
        }
        const QByteArray original = isUndo ? desktop() : from();
        FileCalls::setHook([=](const Call& call) {
            return call.function == "unlinkat" && call.folder == original + "/top/in" ? EIO : 0;
        });
        const FileActionResult result = isUndo ? undo() : move({"top"});
        ENDS(result, SourceKept);
        QCOMPARE(names(original + "/top"), List{"in"});
        QCOMPARE(names(original + "/top/in"), List{"x"});
        QCOMPARE(findLie(result, original, isUndo ? from() : desktop()), QByteArray());
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QVERIFY(result.failures[0].isNewComplete);
        QVERIFY(!(*m_actions)->canUndo());
    }

    void newOneIsCompleteOnlyWithAllThatIsLeft_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::addColumn<bool>("isComplete");
        QTest::newRow("no change") << QByteArray() << true;
        QTest::newRow("new file") << QByteArray("new") << false;
        QTest::newRow("written") << QByteArray("write") << false;
        QTest::newRow("written, with the old size and time") << QByteArray("same") << false;
        QTest::newRow("replaced") << QByteArray("replace") << false;
        QTest::newRow("cannot be read") << QByteArray("fault") << false;
        QTest::newRow("the new one is taken away") << QByteArray("taken") << false;
    }

    /// The removal of "top/in/x" fails. Then another program works in the original,
    /// before the last call of the removal.
    void newOneIsCompleteOnlyWithAllThatIsLeft()
    {
        QFETCH(const QByteArray, change);
        QFETCH(const bool, isComplete);
        QVERIFY(putTop() && setTime(from("top/in/x"), 1000));
        bool isLast = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && call.folder == from("top/in")) {
                return EIO;
            }
            if (call.function == "unlinkat" && call.folder == from() && call.from == "top") {
                isLast = true;
                if (change == "new") {
                    put(from("top/in/new"), "precious");
                } else if (change == "write") {
                    put(from("top/in/x"), "precious");
                } else if (change == "same") {
                    put(from("top/in/x"), "z");
                    setTime(from("top/in/x"), 1000);
                } else if (change == "replace") {
                    putAnother(from("top/in/x"), "z");
                } else if (change == "taken") {
                    clear(at("top"));
                }
            }
            return isLast && change == "fault" && call.function == "openat" && call.from == "top" ? EIO : 0;
        });
        const FileActionResult result = move({"top"});
        QVERIFY(isLast);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QCOMPARE(result.failures[0].isNewComplete, isComplete);
        QCOMPARE(result.reason.contains(QLatin1String("The new one is complete")), isComplete);
        QVERIFY(names(from("top/in")).contains("x"));
    }

    /// A stop hides no earlier failure and no hidden name.
    void stopKeepsTheEarlierFacts()
    {
        QVERIFY(putTop() && put(from("a"), "text") && put(from("z"), "text"));
        Gate gate;
        QByteArray hidden;
        FileCalls::setHook([&, isHeld = false](const Call& call) mutable {
            if (call.function == "renameat2" && call.from == "a" && isHidden(call.to)) {
                hidden = call.to;
            } else if (!hidden.isEmpty() && call.from == hidden && call.folder == from()
                       && (call.function == "unlinkat" || call.function == "renameat2")) {
                return EIO;
            } else if (call.function == "ioctl" && !hidden.isEmpty() && !isHeld) {
                isHeld = true;
                gate.reached.release();
                gate.goOn.acquire();
            }
            return 0;
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"a", "top", "z"}));
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(result, Canceled);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.failures[0].error, FileActionError::SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].hiddenNames, List{hidden});
        QCOMPARE(result.failures[1].error, FileActionError::Canceled);
        QCOMPARE(result.failures[1].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.hiddenNames, List{hidden});
        QVERIFY(exists(from(hidden)));
        QCOMPARE(names(desktop()), List{"a"});
    }

    void sourceIsGoneAndTheLastLookFails()
    {
        QVERIFY(putTop());
        bool isRemoved = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isLook = isRemoved && call.function == "statx" && call.from == "top" && call.folder == from();
            isRemoved = isRemoved || (call.function == "unlinkat" && call.from == "top");
            return isLook ? EIO : 0;
        });
        const FileActionResult result = move({"top"});
        FileCalls::setHook({});
        QVERIFY(!exists(from("top")));
        ENDS(result, NoError);
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
    }

    void sourceThatIsTakenAwayIsNotThere_data()
    {
        QTest::addColumn<bool>("isDeleted");
        QTest::newRow("moved") << false;
        QTest::newRow("deleted") << true;
    }

    /// Another program takes the source away after the copy, or deletes it.
    void sourceThatIsTakenAwayIsNotThere()
    {
        QFETCH(bool, isDeleted);
        QVERIFY(putTop() && putFolder(from("taken")));
        FileCalls::setHook([=](const Call& call) {
            if (call.function == "fsync" && call.folder == desktop()) {
                ::rename(from("top").constData(), from("taken/top").constData());
                if (isDeleted) {
                    clear(from("taken/top"));
                }
            }
            return 0;
        });
        const FileActionResult result = move({"top"});
        const QByteArray lie = findLie(result, isDeleted ? from() : from("taken"), desktop());
        clear(from("taken"));
        ENDS(result, SourceKept);
        QCOMPARE(lie, QByteArray());
        QCOMPARE(result.failures[0].outcome, isDeleted ? FileOutcome::OriginalGone : FileOutcome::BothStay);
    }

    void copyThatIsTakenAwayIsNotThere()
    {
        QVERIFY(putTop());
        FileCalls::setHook([](const Call& call) {
            if (call.function == "fsync" && call.folder == desktop()) {
                clear(at("top"));
            }
            return 0;
        });
        const FileActionResult result = move({"top"});
        ENDS(result, SourceKept);
        QCOMPARE(findLie(result, from(), desktop()), QByteArray());
    }

    // ── Disks that change the numbers of files ─────────────────────────────

    /// The kernel can give a file of FAT another number, when it had to forget it.
    void sourceThatGetsAnotherNumberStays()
    {
        QVERIFY(putTop());
        FileCalls::setStat([looks = 0](const QByteArray& path, struct statx& info) mutable {
            if (path == from("top/in/x")) {
                info.stx_ino += quint64(++looks);
            }
        });
        const FileActionResult result = move({"top"});
        ENDS(result, SourceKept);
        QCOMPARE(findLie(result, from(), desktop()), QByteArray());
        QVERIFY2(result.reason.contains(QLatin1String("or its disk")), qPrintable(result.reason));
    }

    /// The disk numbers each name, and only an open file keeps its number.
    void copyThatGetsAnotherNumberIsNotTakenAway()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && call.folder == desktop() ? EINVAL : 0;
        });
        FileCalls::setStat([looks = 0](const QByteArray& path, struct statx& info) mutable {
            if (!path.startsWith(QByteArray(desktop() + '/'))) {
                return;
            }
            const List open = descriptors();
            const bool isOpen = std::ranges::any_of(open, [&path](const QByteArray& file) {
                return linkText("/proc/self/fd/" + file) == path;
            });
            info.stx_ino = qHashMulti(1, path, info.stx_ino, isOpen ? 0 : ++looks);
        });
        const FileActionResult result = move({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QVERIFY2(!result.reason.contains(QLatin1String("another program")), qPrintable(result.reason));
        QCOMPARE(content(from("a")), QByteArray("text"));
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    // ── Hidden names ───────────────────────────────────────────────────────

    /// The new one got its name with a second hard link, and its hidden name could not go. Then
    /// another program takes the new one away. Only the result tells the hidden name.
    void hiddenNameOfANewOneThatIsGoneIsTold()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.folder != desktop()) {
                if (call.folder == from() && content(at("a")) == "text") {
                    clear(at("a"));
                }
                return 0;
            }
            const bool isStuck = call.function == "unlinkat" && isHidden(call.from) && exists(at("a"));
            return call.function == "renameat2" ? EINVAL : isStuck ? EIO : 0;
        });
        const FileActionResult result = move({"a"});
        FileCalls::setHook({});
        const List hidden = hiddenNames(desktop());
        ENDS(result, SourceKept);
        QCOMPARE(result.fileNames, List());
        QCOMPARE(names(desktop()), hidden);
        QCOMPARE(hidden.size(), 1);
        QCOMPARE(result.hiddenNames, hidden);
        QVERIFY2(result.reason.contains(QLatin1String("An entry with the hidden name \"")
                                        + QString::fromLatin1(hidden[0]) + QLatin1String("\" stays")),
                 qPrintable(result.reason));
        QCOMPARE(content(from("a")), QByteArray("text"));
    }

    void fileThatKeepsItsHiddenNameIsTold_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("file in a folder") << QByteArray("top");
        QTest::newRow("the file itself") << QByteArray("a");
    }

    /// The file has its hidden name, and then no call works any more.
    void fileThatKeepsItsHiddenNameIsTold()
    {
        QFETCH(const QByteArray, name);
        QVERIFY(putTop() && put(from("a"), "text"));
        QByteArray hidden;
        QByteArray path;
        FileCalls::setHook([&](const Call& call) {
            if (!call.folder.startsWith(from())) {
                return 0;
            }
            if (hidden.isEmpty() && call.function == "renameat2" && !isHidden(call.from) && isHidden(call.to)) {
                hidden = call.to;
                path = QByteArray(call.folder + '/' + hidden).sliced(from().size() + 1);
                return 0;
            }
            const bool isLate = !hidden.isEmpty() && (call.from == hidden || !isHidden(call.from));
            return isLate && (call.function == "unlinkat" || call.function == "renameat2") ? EIO : 0;
        });
        const FileActionResult result = move({name});
        ENDS(result, SourceKept);
        QVERIFY(!hidden.isEmpty());
        QVERIFY2(result.failures[0].reason.contains(QString::fromLatin1(hidden)), qPrintable(result.reason));
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].hiddenNames, List{path});
        QCOMPARE(result.hiddenNames, List{path});
    }

    /// The same, and nobody can look at the new one any more. The old one is there.
    void hiddenFileIsNotGoneWhenTheNewOneCannotBeChecked()
    {
        QVERIFY(put(from("a"), "text"));
        QByteArray hidden;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.folder == from() && call.from == "a" && isHidden(call.to)
                && hidden.isEmpty()) {
                hidden = call.to;
                return 0;
            }
            if (hidden.isEmpty()) {
                return 0;
            }
            const bool isLook = call.function == "statx" && call.folder == desktop() && call.from == "a";
            const bool isChange = call.function == "unlinkat" || call.function == "renameat2";
            return isLook || (isChange && call.folder == from()) ? EIO : 0;
        });
        const FileActionResult result = move({"a"});
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QVERIFY(!hidden.isEmpty() && exists(from(hidden)));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].hiddenNames, List{hidden});
    }

    void testFileThatStaysIsTold_data()
    {
        QTest::addColumn<bool>("hasTwoDisks");
        QTest::newRow("before a copy") << true;
        QTest::newRow("before a replacement") << false;
    }

    void testFileThatStaysIsTold()
    {
        QFETCH(const bool, hasTwoDisks);
        begin(hasTwoDisks);
        QVERIFY(putTop() && (hasTwoDisks || put(at("top"), "old")));
        ReplacedTestFile other;
        other.watch(hasTwoDisks ? 0 : 1, 0);
        const quint64 id = (*m_actions)->moveHere(pathsOf({"top"}));
        if (!hasTwoDisks) {
            (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::Replace);
        }
        const FileActionResult result = m_actions->actions.wait(id);
        QVERIFY(other.isThere());
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.failures[0].reason.contains(QString::fromLatin1(other.name)), qPrintable(result.reason));
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].hiddenNames, List{other.name});
        QCOMPARE(result.hiddenNames, List{other.name});
        QVERIFY(isTop(from("top")));
    }

    /// The disk has no safe rename, so the file gets its name with a second one. The
    /// first one stays.
    void undoTellsTheHiddenNameOfTheNewFile()
    {
        QVERIFY(put(from("a"), "text"));
        ENDS(move({"a"}), NoError);
        QByteArray hidden;
        FileCalls::setHook([&hidden](const Call& call) {
            if (call.folder != from()) {
                return 0;
            }
            if (call.function == "linkat" && call.to == "a") {
                hidden = call.from;
            }
            if (call.function == "renameat2") {
                return EINVAL;
            }
            return call.function == "unlinkat" && call.from == hidden ? EIO : 0;
        });
        const FileActionResult result = undo();
        QCOMPARE(content(from("a")), QByteArray("text"));
        QCOMPARE(names(desktop()), List());
        ENDS(result, NoError);
        QVERIFY(exists(from(hidden)));
        QCOMPARE(result.hiddenNames, List{hidden});
        QVERIFY2(result.reason.contains(QString::fromLatin1(hidden)), qPrintable(result.reason));
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    /// Each old folder is open only for its own entry.
    void undoOfManyEntriesLeavesFilesToThePrograms()
    {
        begin(false);
        constexpr int kEntries = 200;
        List many;
        for (int i = 0; i < kEntries; ++i) {
            many.append(QByteArray::number(i).rightJustified(3, '0'));
            QVERIFY(put(from(many.constLast()), "text"));
        }
        const FewFiles few;
        int refused = 0;
        countRefusedOpens(refused);
        ENDS(move(many), NoError);
        const FileActionResult undone = undo();
        ENDS(undone, NoError);
        QCOMPARE(undone.fileNames, many);
        QCOMPARE(names(from()), many);
        QCOMPARE(refused, 0);
    }

    void deepFolderLeavesFilesToTheProgram_data()
    {
        QTest::addColumn<bool>("hasTwoDisks");
        QTest::newRow("one disk") << false;
        QTest::newRow("two disks") << true;
    }

    /// Copy, move and undo need the same few descriptors for each depth.
    void deepFolderLeavesFilesToTheProgram()
    {
        QFETCH(const bool, hasTwoDisks);
        begin(hasTwoDisks);
        constexpr int kLevels = 150;
        const QByteArray inner = "deep" + QByteArray("/d").repeated(kLevels);
        QVERIFY(putFolder(from(inner)) && put(from(inner + "/x"), "text"));
        const FewFiles few;
        int refused = 0;
        countRefusedOpens(refused);
        ENDS(m_actions->actions.wait((*m_actions)->copyHere(pathsOf({"deep"}))), NoError);
        QCOMPARE(content(at(inner + "/x")), QByteArray("text"));
        ENDS(undo(), NoError);
        ENDS(move({"deep"}), NoError);
        QCOMPARE(content(at(inner + "/x")), QByteArray("text"));
        QCOMPARE(names(from()), List());
        ENDS(undo(), NoError);
        QCOMPARE(content(from(inner + "/x")), QByteArray("text"));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(refused, 0);
    }

    void fileComesBackIntoItsFolder_data()
    {
        deepFolderLeavesFilesToTheProgram_data();
    }

    /// The folder of the file is one of the entries, so it comes back first.
    void fileComesBackIntoItsFolder()
    {
        QFETCH(const bool, hasTwoDisks);
        begin(hasTwoDisks);
        QVERIFY(putTop());
        ENDS(move({"top/y", "top"}), NoError);
        QCOMPARE(names(desktop()), (List{"top", "y"}));
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
        const auto last = progress.last().at(0).value<FileTransferProgress>();
        QCOMPARE(last.entriesDone, last.entriesTotal);
        QCOMPARE(last.bytesDone, last.bytesTotal);
    }

    void restOfACanceledUndoCanBeUndone_data()
    {
        QTest::addColumn<bool>("isCopy");
        QTest::newRow("move") << false;
        QTest::newRow("copy") << true;
    }

    void restOfACanceledUndoCanBeUndone()
    {
        QFETCH(const bool, isCopy);
        begin(false);
        const List all{"a", "b", "c", "d", "e"};
        for (const QByteArray& name : all) {
            QVERIFY(put(from(name), name));
        }
        QVERIFY(put(at("a"), "old"));
        quint64 id = isCopy ? (*m_actions)->copyHere(pathsOf(all)) : (*m_actions)->moveHere(pathsOf(all));
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::Replace);
        ENDS(m_actions->actions.wait(id), NoError);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "renameat2" && call.from == "d"; // the second one, from the end
        });
        id = (*m_actions)->undo();
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult canceled = m_actions->actions.wait(id);
        ENDS(canceled, Canceled);
        QCOMPARE(canceled.undoNames, all);
        QCOMPARE(names(desktop()), (List{"a", "b", "c"}));
        QVERIFY((*m_actions)->canUndo());
        QCOMPARE((*m_actions)->undoAction(), isCopy ? FileAction::Copy : FileAction::Move);
        const FileActionResult undone = undo();
        ENDS(undone, NoError);
        QCOMPARE(undone.fileNames, (List{"a", "b", "c"}));
        QCOMPARE(undone.undoNames, (List{"a", "b", "c"}));
        QCOMPARE(names(from()), all);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("old"));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The cancel comes in the middle of a copy to the old disk. This entry is as it
    /// was, so it belongs to the rest.
    void entryOfTheCancelBelongsToTheRest()
    {
        QVERIFY(putTop());
        ENDS(move({"top"}), NoError);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "ioctl";
        });
        const quint64 id = (*m_actions)->undo();
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        ENDS(m_actions->actions.wait(id), Canceled);
        QVERIFY(isTop(at("top")));
        ENDS(undo(), NoError);
        QVERIFY(isTop(from("top")));
        QCOMPARE(names(desktop()), List());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveEndsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_moveends.moc"
