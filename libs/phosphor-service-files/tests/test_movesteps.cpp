// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A move to another disk, whose source is on a disk with times in steps. A change in
// the step of an earlier one shows no new time, and its text must not be lost.

#include "stepclock.h"
#include "transfertest.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>

#include <atomic>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// A file of the source gets its hidden name, just before it goes.
bool isRemovalOf(const Call& call, const QByteArray& name)
{
    return call.function == "renameat2" && call.from == name && isHidden(call.to) && call.folder.startsWith(from());
}

/// A file with this text is anywhere in the folder of the test.
bool hasText(const std::string& text)
{
    namespace fs = std::filesystem;
    std::error_code error;
    for (fs::recursive_directory_iterator item(root().toStdString(), error), end; !error && item != end;
         item.increment(error)) {
        std::error_code ignored;
        if (item->symlink_status(ignored).type() == fs::file_type::regular) {
            std::ifstream file(item->path());
            if (std::string(std::istreambuf_iterator<char>(file), {}) == text) {
                return true;
            }
        }
    }
    return false;
}

qsizetype countFiles(const QByteArray& folder)
{
    namespace fs = std::filesystem;
    std::error_code error;
    qsizetype count = 0;
    for (fs::recursive_directory_iterator item(folder.toStdString(), error), end; !error && item != end;
         item.increment(error)) {
        std::error_code ignored;
        count += item->symlink_status(ignored).type() == fs::file_type::regular ? 1 : 0;
    }
    return count;
}

/// Another program, or the library, gives an entry another place on the same disk.
void shift(const QByteArray& path, const QByteArray& to)
{
    ::rename(path.constData(), to.constData());
}

} // namespace

class MoveStepsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;
    StepClock m_clock;
    /// The folder that holds the source.
    QByteArray m_source;
    /// How often the library looked at the clock.
    std::atomic<int> m_looks = 0;
    /// A time in the future, at the start of a step.
    const time_t m_later = (::time(nullptr) + 7200) / 2 * 2;

    /// The library makes a hidden file next to the source, and looks at its time.
    [[nodiscard]] bool isLookAtTheClock(const Call& call) const
    {
        return call.function == "openat" && isHidden(call.to) && call.folder == m_source;
    }

    /// `Actions::wait()` looks each 10 ms, which is long for hundreds of actions.
    FileActionResult waitFast(quint64 id)
    {
        const QDeadlineTimer end(kTimeoutMs);
        while (!m_actions->actions.hasEnded(id) && !end.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 1000);
        }
        return m_actions->actions.wait(id);
    }
    FileActionResult move(const List& names)
    {
        return waitFast((*m_actions)->moveHere(pathsOf(names)));
    }

    /// The next step begins just before the look at the clock with the number `look`.
    /// `act` runs at each call.
    void tickAt(int look, const std::function<void(const Call&)>& act = {})
    {
        m_looks = 0;
        FileCalls::setHook([=, this](const Call& call) {
            if (isLookAtTheClock(call) && ++m_looks == look) {
                m_clock.tick();
            }
            if (act) {
                act(call);
            }
            return 0;
        });
    }

    /// As `tickAt()`, but a step begins before each later look too, because a change during
    /// the wait gives one more wait.
    void tickFrom(int look, const std::function<void(const Call&)>& act)
    {
        m_looks = 0;
        FileCalls::setHook([=, this](const Call& call) {
            if (isLookAtTheClock(call) && ++m_looks >= look) {
                m_clock.tick();
            }
            act(call);
            return 0;
        });
    }

    void begin()
    {
        m_actions.reset();
        FileCalls::end();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        FileCalls::setDisks({{from(), 77}});
        FileCalls::setSkipsSync(true);
        m_actions = std::make_unique<Session>();
    }

    static void addDisks()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isOneTime");
        QTest::newRow("1 s") << 1 << false;
        QTest::newRow("2 s, one time") << 2 << true;
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        begin();
        m_source = from();
        m_clock = {};
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(from());
        clear(desktop());
    }

    /// Another program saves a text with the same length in the step of the record.
    void saveInTheStepOfTheRecord_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("moment");
        for (const char* const moment :
             {"before the read", "after the read", "before the comparison", "at the removal"}) {
            for (const int seconds : {1, 2}) {
                for (const bool isFolder : {false, true}) {
                    QTest::addRow("%s, %d s, %s", moment, seconds, isFolder ? "folder" : "file")
                        << seconds << isFolder << QByteArray(moment);
                }
            }
        }
    }

    void saveInTheStepOfTheRecord()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, moment);
        const QByteArray path = isFolder ? "a/in/x" : "a";
        m_clock.start(seconds, seconds == 2);
        QVERIFY((!isFolder || putFolder(from("a/in"))) && put(from(path), "draft 1"));
        bool isSaved = false;
        tickAt(3, [&](const Call& call) {
            bool isNow = false;
            if (moment == "before the read") {
                isNow = call.function == "renameat2" && isHidden(call.from) && call.folder == from();
            } else if (moment == "after the read") {
                isNow = call.function == "fsync" && call.folder != desktop();
            } else if (moment == "before the comparison") {
                isNow = call.function == "fsync" && call.folder == desktop();
            } else {
                isNow = isRemovalOf(call, isFolder ? "x" : "a");
            }
            if (isNow && !isSaved) {
                isSaved = put(from(path), "draft 2");
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        QVERIFY(hasText("draft 2"));
        if (moment == "before the read") {
            ENDS(result, NoError);
            QCOMPARE(content(at(path)), QByteArray("draft 2"));
            return;
        }
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from(path)), QByteArray("draft 2"));
        QCOMPARE(content(at(path)), QByteArray("draft 1"));
        QCOMPARE(names(from()), List{"a"});
    }

    /// The source keeps the old time of its content. Only the time of the change shows a
    /// new text, and that time is as young as the record.
    void saveThatSetsTheOldTime()
    {
        m_clock.start(1, false);
        QVERIFY(put(from("a"), "draft 1") && setTime(from("a"), 1000));
        bool isSaved = false;
        tickAt(3, [&](const Call& call) {
            if (!isSaved && call.function == "fsync" && call.folder == desktop()) {
                isSaved = put(from("a"), "draft 2") && setTime(from("a"), 1000);
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        QVERIFY(hasText("draft 2"));
        ENDS(result, SourceKept);
    }

    void timeOfTheNextStep_data()
    {
        QTest::addColumn<int>("ahead");
        QTest::newRow("one step ahead") << 1;
        QTest::newRow("two steps ahead") << 2;
    }

    /// A program gave the content a time that the clock comes to during the move. A save of
    /// that moment has the same time. It comes just before the file gets its hidden name,
    /// so the time of the change does not show it.
    void timeOfTheNextStep()
    {
        QFETCH(int, ahead);
        m_clock.start(1, false);
        QVERIFY(put(from("a"), "draft 1"));
        m_clock.tick();
        const qint64 time = m_clock.present() + ahead;
        QVERIFY(setTime(from("a"), time));
        m_clock.tick(); // setTime() is a change too
        QVERIFY(setTime(from("a"), time + 1));
        m_clock.tick();
        bool isSaved = false;
        m_looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isLookAtTheClock(call) && ++m_looks > 1) {
                m_clock.tick();
            }
            if (!isSaved && isRemovalOf(call, "a")) {
                while (m_clock.present() < time + 1) {
                    m_clock.tick();
                }
                isSaved = put(from("a"), "draft 2");
            }
            return 0;
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("draft 2"));
    }

    /// The same at each call of the library, one after the other, also in the undo. There
    /// the user can work with the file just now.
    void saveAtEachCall_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("isNewFile");
        for (const int seconds : {1, 2}) {
            for (const bool isUndo : {false, true}) {
                for (const bool isNewFile : {false, true}) {
                    QTest::addRow("%d s, %s, %s", seconds, isUndo ? "undo" : "move",
                                  isNewFile ? "new file with the old number" : "in place")
                        << seconds << isUndo << isNewFile;
                }
            }
        }
    }

    void saveAtEachCall()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isUndo);
        QFETCH(bool, isNewFile);
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            m_clock = {};
            if (isNewFile) {
                m_clock.setSameNumber();
            }
            m_clock.start(seconds, seconds == 2);
            QVERIFY(putFolder(from("a/in")) && put(from("a/in/x"), "earlier") && put(from("a/y"), "text y"));
            m_source = from();
            if (isUndo) {
                tickAt(2);
                ENDS(move({"a"}), NoError);
                m_clock.start(seconds, seconds == 2);
                m_source = desktop();
            }
            const QByteArray path = m_source + "/a/in/x";
            QVERIFY(put(path, "draft 1"));
            int count = 0;
            QByteArray function;
            bool isSaved = false;
            tickFrom(2, [&](const Call& call) {
                if (++count != number) {
                    return;
                }
                function = call.function;
                if (isNewFile) {
                    isSaved = exists(path) && putAnother(path, "draft 2");
                } else {
                    const int file = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
                    isSaved = file >= 0 && ::write(file, "draft 2", 7) == 7;
                    ::close(file);
                }
            });
            const FileActionResult result = isUndo ? waitFast((*m_actions)->undo()) : move({"a"});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ", " + function;
            QVERIFY2(!isSaved || hasText("draft 2"), what.constData());
            QVERIFY2(hasText("text y"), what.constData());
            // The last run has no save, and it shows that the rest can work.
            QVERIFY2(!isEnd || result.error == FileActionError::NoError, qPrintable(result.reason));
        }
    }

    /// The copy does not see the folder, and the comparison sees it again.
    void folderThatIsAwayDuringTheRead_data()
    {
        addDisks();
    }

    void folderThatIsAwayDuringTheRead()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isOneTime);
        m_clock.start(seconds, isOneTime);
        QVERIFY(putFolder(from("a/in")) && put(from("a/in/x"), "text x") && put(from("a/y"), "text y"));
        bool isAway = false;
        bool isBack = false;
        tickAt(2, [&](const Call& call) {
            if (!isAway && call.function == "renameat2" && isHidden(call.from) && call.folder == from()) {
                shift(from("a/in"), from("away"));
                isAway = true;
            } else if (isAway && !isBack && call.function == "fsync" && call.folder == desktop()) {
                shift(from("away"), from("a/in"));
                isBack = true;
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isBack);
        QVERIFY(hasText("text x"));
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a/in/x")), QByteArray("text x"));
    }

    /// A rename is what each action of the library and its undo do in a folder. It comes
    /// at each call, and in two cases the way back comes some calls later.
    void folderThatMovesAtEachCall_data()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way :
             {"out", "all out", "all out, and another one comes", "in", "out and in", "in and out"}) {
            QTest::newRow(way) << QByteArray(way);
        }
    }

    void folderThatMovesAtEachCall()
    {
        QFETCH(QByteArray, way);
        for (const int later : way.contains(" and ") && !way.startsWith("all") ? QList<int>{1, 20} : QList<int>{0}) {
            bool isEnd = false;
            for (int number = 1; !isEnd; ++number) {
                begin();
                m_clock.start(1, false);
                QVERIFY(putFolder(from("a/f")) && put(from("a/f/1"), "text 1") && put(from("a/f/2"), "text 2")
                        && put(from("a/y"), "text y"));
                QByteArray here = from("a/f");
                QByteArray there = from("f");
                const bool isAll = way.startsWith("all out");
                if (isAll) {
                    here = from("a");
                    there = from("b");
                } else if (way.startsWith("in")) {
                    shift(here, there);
                    std::swap(here, there);
                }
                int count = 0;
                qsizetype files = 0;
                tickFrom(2, [&](const Call&) {
                    ++count;
                    if (count == number) {
                        shift(here, there);
                        files = countFiles(there);
                        if (way.contains("another")) {
                            putFolder(here);
                        }
                    } else if (later > 0 && count == number + later) {
                        shift(there, here);
                    }
                });
                const FileActionResult result = move({"a"});
                isEnd = count < number;
                const QByteArray what = "call " + QByteArray::number(number) + " + " + QByteArray::number(later) + ": "
                    + result.reason.toUtf8();
                // An empty folder that takes the name can be a source of its own. It can also go
                // at the last step, and then no file of the first one was left.
                const bool isOther = way.contains("another") && (countFiles(there) == 3 || countFiles(there) == 0);
                if (isAll && !isEnd && !isOther && exists(there)) {
                    // A part of it can be missing, so this is no success.
                    QVERIFY2(result.error != FileActionError::NoError, what.constData());
                    const bool isWhole = countFiles(there) == 3;
                    if (result.error == FileActionError::SourceKept) {
                        const FileOutcome outcome = result.failures[0].outcome;
                        QVERIFY2(isWhole ? outcome != FileOutcome::OriginalPartial || !exists(there + "/f")
                                         : outcome == FileOutcome::OriginalPartial,
                                 what.constData());
                    }
                }
                if ((way == "out" || isAll) && !isEnd) {
                    // The user has it at another place now. The file of this very moment can go.
                    const qsizetype gone = files - countFiles(there);
                    QVERIFY2(gone <= 1, qPrintable(QStringLiteral("call %1: %2 files").arg(number).arg(gone)));
                    QVERIFY2(gone == 0 || result.error == FileActionError::SourceKept, what.constData());
                }
                for (const char* const text : {"text 1", "text 2", "text y"}) {
                    QVERIFY2(
                        hasText(text),
                        qPrintable(QStringLiteral("call %1 + %2, %3").arg(number).arg(later).arg(QLatin1String(text))));
                }
            }
        }
    }

    /// The undo of an earlier move takes a folder out, or puts one in, while the removal
    /// is in the source.
    void ownUndoDuringTheRemoval_data()
    {
        QTest::addColumn<bool>("isOut");
        QTest::newRow("out") << true;
        QTest::newRow("in") << false;
    }

    void ownUndoDuringTheRemoval()
    {
        QFETCH(bool, isOut);
        // The source is on the desktop now, and the undo works there too.
        const QByteArray f = isOut ? at("f") : at("a/f");
        QVERIFY(putFolder(at("a")) && put(at("a/y"), "text y") && putFolder(from("t")) && putFolder(f)
                && put(f + "/1", "text 1") && put(f + "/2", "text 2") && put(f + "/3", "text 3"));
        ENDS(m_actions->actions.wait(isOut ? (*m_actions)->moveTo({"f"}, idsOf({"f"}), at("a"))
                                           : (*m_actions)->moveHere({f})),
             NoError);
        const QByteArray last = isOut ? "/a/f" : "/a";
        Gate gate;
        gate.hold([&](const Call& call) {
            return call.function == "renameat2" && isHidden(call.to) && call.folder.endsWith(last);
        });
        const quint64 id = (*m_actions)->moveTo({"a"}, idsOf({"a"}), from("t"));
        const bool isReached = waitFor(gate.reached);
        const FileActionResult undone = m_actions->actions.wait((*m_actions)->undo());
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(undone, NoError);
        for (const char* const text : {"text 1", "text 2", "text 3", "text y"}) {
            QVERIFY2(hasText(text), text);
        }
        QCOMPARE(content(from("t/a/y")), QByteArray("text y"));
        if (isOut) {
            QCOMPARE(names(from("t/a/f")), (List{"1", "2", "3"}));
            // The undo says that the folder is back, so it keeps its files.
            QCOMPARE(names(at("f")), (List{"1", "2", "3"}));
            ENDS(result, SourceKept);
        } else {
            QCOMPARE(names(at("a/f")), (List{"1", "2", "3"}));
            ENDS(result, SourceKept);
        }
    }

    /// The source came from another folder of its disk, and an undo brings it back there
    /// while the removal is in it.
    void ownUndoOfTheSource_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("folder") << true;
        QTest::newRow("file") << false;
    }

    void ownUndoOfTheSource()
    {
        QFETCH(bool, isFolder);
        QVERIFY(putFolder(at("k")) && putFolder(from("t")));
        if (isFolder) {
            QVERIFY(putFolder(at("k/a")) && put(at("k/a/1"), "text 1") && put(at("k/a/2"), "text 2")
                    && put(at("k/a/3"), "text 3"));
        } else {
            QVERIFY(put(at("k/a"), "text"));
        }
        ENDS(m_actions->actions.wait((*m_actions)->moveHere({at("k/a")})), NoError);
        Gate gate;
        gate.hold([=, isFirst = true](const Call& call) mutable {
            if (!isFolder) {
                return call.function == "renameat2" && call.from == "a" && isHidden(call.to);
            }
            // The second file, so that one is gone.
            const bool isFile = call.function == "renameat2" && isHidden(call.to) && call.folder == at("a");
            return isFile && !std::exchange(isFirst, false);
        });
        const quint64 id = (*m_actions)->moveTo({"a"}, idsOf({"a"}), from("t"));
        const bool isReached = waitFor(gate.reached);
        const FileActionResult undone = m_actions->actions.wait((*m_actions)->undo());
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(undone, NoError);
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, isFolder ? FileOutcome::OriginalPartial : FileOutcome::BothStay);
        QVERIFY(!result.failures[0].isNewComplete);
        QVERIFY2(result.reason.contains(QLatin1String("another place")), qPrintable(result.reason));
        QCOMPARE(countFiles(from("t/a")), isFolder ? 3 : 0);
        QVERIFY(isFolder || content(from("t/a")) == "text");
        QCOMPARE(countFiles(at("k")), isFolder ? 2 : 1);
    }

    void deletionOfTheRest_data()
    {
        QTest::addColumn<QByteArray>("what");
        for (const char* const what : {"folder", "file", "file with two names"}) {
            QTest::newRow(what) << QByteArray(what);
        }
    }

    /// Another program deletes the source during the removal. All of it is gone then, as
    /// the user wanted it.
    void deletionOfTheRest()
    {
        QFETCH(QByteArray, what);
        const bool isFolder = what == "folder";
        QVERIFY(isFolder ? putFolder(from("a")) && put(from("a/1"), "text 1") && put(from("a/2"), "text 2")
                         : put(from("a"), "text"));
        QVERIFY(what != "file with two names" || ::link(from("a").constData(), from("b").constData()) == 0);
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "renameat2" && isHidden(call.to) && call.folder.startsWith(from())
                && !isHidden(call.from)) {
                isDone = true;
                clear(from("a"));
            }
            return 0;
        });
        ENDS(move({"a"}), NoError);
        QVERIFY(!exists(from("a")));
        QCOMPARE(content(isFolder ? at("a/2") : at("a")), QByteArray(isFolder ? "text 2" : "text"));
    }

    /// The last file of a folder is gone, and then the folder above it moves out. The empty
    /// folder belongs to the other place then.
    void emptyFolderThatMovedOutStays()
    {
        QVERIFY(putFolder(from("a/p/in")) && put(from("a/p/in/x"), "text x"));
        FileCalls::setHook([isDone = false](const Call&) mutable {
            if (!isDone && !exists(from("a/p/in/x")) && names(from("a/p/in")).isEmpty()) {
                isDone = true;
                shift(from("a/p"), from("p"));
            }
            return 0;
        });
        ENDS(move({"a"}), SourceKept);
        QVERIFY(exists(from("p/in")));
        QCOMPARE(content(at("a/p/in/x")), QByteArray("text x"));
    }

    // ── The wait ───────────────────────────────────────────────────────────

    void newFileDuringTheWait_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isOneTime");
        QTest::addColumn<bool>("isFolder");
        for (const bool isFolder : {false, true}) {
            QTest::addRow("1 s, %s", isFolder ? "folder" : "file") << 1 << false << isFolder;
            QTest::addRow("2 s, one time, %s", isFolder ? "folder" : "file") << 2 << true << isFolder;
        }
    }

    /// Most programs save a file as a new one. The move then takes the new file.
    void newFileDuringTheWait()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isOneTime);
        QFETCH(bool, isFolder);
        const QByteArray path = isFolder ? "a/x" : "a";
        m_clock.start(seconds, isOneTime);
        QVERIFY((!isFolder || putFolder(from("a"))) && put(from(path), "draft 1"));
        m_looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isLookAtTheClock(call)) {
                ++m_looks;
                if (m_looks == 2) {
                    putAnother(from(path), "draft 2");
                } else if (m_looks == 3 || m_looks == 5) {
                    m_clock.tick();
                }
            }
            return 0;
        });
        ENDS(move({"a"}), NoError);
        QCOMPARE(content(at(path)), QByteArray("draft 2"));
        QCOMPARE(names(from()), List());
    }

    void newFileDuringTheWaitWithAnId_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("file in a folder") << true;
    }

    /// `moveTo()` has the id of the file that the user saw, so it does not take a new one. The
    /// id is only that of the entry itself, and not of what is in a folder.
    void newFileDuringTheWaitWithAnId()
    {
        QFETCH(bool, isFolder);
        const QByteArray path = isFolder ? "a/x" : "a";
        m_source = desktop();
        m_clock.start(1, false);
        QVERIFY((!isFolder || putFolder(at("a"))) && put(at(path), "draft 1"));
        m_looks = 0;
        FileCalls::setHook([&](const Call& call) {
            if (isLookAtTheClock(call)) {
                if (++m_looks == 2) {
                    putAnother(at(path), "draft 2");
                } else if (m_looks > 2) {
                    m_clock.tick();
                }
            }
            return 0;
        });
        const FileActionResult result = waitFast((*m_actions)->moveTo({"a"}, idsOf({"a"}), from()));
        if (!isFolder) {
            ENDS(result, ChangedSince);
            QCOMPARE(names(desktop()), List{"a"});
            QCOMPARE(content(at("a")), QByteArray("draft 2"));
            QCOMPARE(names(from()), List());
            QVERIFY(!(*m_actions)->canUndo());
            ENDS(waitFast((*m_actions)->moveTo({"a"}, idsOf({"a"}), from())), NoError);
        } else {
            ENDS(result, NoError);
        }
        QCOMPARE(content(from(path)), QByteArray("draft 2"));
        QCOMPARE(names(desktop()), List());
    }

    /// The wait has an end nevertheless, and the last text stays.
    void savesWithNoEndKeepTheSource()
    {
        m_clock.start(1, false);
        QVERIFY(put(from("a"), "draft"));
        FileCalls::setHook([&, number = 0](const Call& call) mutable {
            // Each second look ends a wait, and the new text needs one more wait.
            if (isLookAtTheClock(call) && ++number % 2 == 0) {
                m_clock.tick();
                putAnother(from("a"), "draft " + QByteArray::number(number));
            }
            return 0;
        });
        QElapsedTimer timer;
        timer.start();
        const FileActionResult result = move({"a"});
        ENDS(result, SourceKept);
        QVERIFY(timer.elapsed() < 20000);
        QVERIFY(content(from("a")).startsWith("draft "));
        QCOMPARE(names(from()), List{"a"});
    }

    /// The wait is longer than the time in which a clock counts as standing still.
    void longWaitForAClockThatGoesOn()
    {
        m_clock.start(1, false);
        QVERIFY(put(from("a"), "text") && setTime(from("a"), m_clock.present() + 2));
        QElapsedTimer timer;
        timer.start();
        FileCalls::setHook([&](const Call& call) {
            if (isLookAtTheClock(call) && timer.hasExpired(1200)) {
                timer.start();
                m_clock.tick();
            }
            return 0;
        });
        ENDS(move({"a"}), NoError);
        QCOMPARE(names(from()), List());
    }

    /// Only the first entry waits.
    void clockThatStandsStillGivesOneWait()
    {
        m_clock.start(2, true);
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && put(from("c"), "c"));
        int looksAfterTheFirst = 0;
        FileCalls::setHook([&](const Call& call) {
            looksAfterTheFirst += isLookAtTheClock(call) && exists(at("a")) ? 1 : 0;
            return 0;
        });
        const FileActionResult result = move({"a", "b", "c"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 3);
        QCOMPARE(names(from()), (List{"a", "b", "c"}));
        QCOMPARE(names(desktop()), (List{"a", "b", "c"}));
        QCOMPARE(looksAfterTheFirst, 2);
    }

    /// The clock stands still for the first entry. It goes on before the record of the second
    /// one, or that one is on another disk. So the second one gets a wait of its own.
    void clockThatStoodStillIsAskedAgain_data()
    {
        QTest::addColumn<bool>("isOtherDisk");
        QTest::newRow("it goes on") << false;
        QTest::newRow("another disk") << true;
    }
    void clockThatStoodStillIsAskedAgain()
    {
        QFETCH(bool, isOtherDisk);
        QVERIFY(putFolder(from("1")) && putFolder(from("2")));
        FileCalls::setDisks({{from("1"), 77}, {from("2"), isOtherDisk ? 78U : 77U}});
        m_clock.start(1, false);
        QVERIFY(put(from("1/a"), "a") && put(from("2/b"), "b"));
        int looks = 0;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == desktop()) {
                isDone = true;
                if (!isOtherDisk) {
                    m_clock.tick();
                    put(from("2/b"), "b");
                }
            }
            if (call.function == "openat" && isHidden(call.to) && call.folder == from("2") && ++looks == 2) {
                m_clock.tick();
            }
            return 0;
        });
        const FileActionResult result = move({"1/a", "2/b"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(names(from("1")), List{"a"});
        QCOMPARE(names(from("2")), List());
    }

    /// The clock goes on with each look, but it never comes to the time of the source.
    void slowClockKeepsTheSource()
    {
        QVERIFY(put(from("a"), "text"));
        const qint64 start = ::time(nullptr);
        FileCalls::setStat([=, looks = 0U](const QByteArray& path, struct statx& info) mutable {
            if (path == from("a")) {
                info.stx_mtime = info.stx_ctime = {start + 1, 0, 0};
            } else if (isHidden(path.sliced(path.lastIndexOf('/') + 1)) && path.startsWith(from())) {
                info.stx_mtime = info.stx_ctime = {start, ++looks, 0};
            }
        });
        QElapsedTimer timer;
        timer.start();
        ENDS(move({"a"}), SourceKept);
        QVERIFY(timer.elapsed() < 20000);
        QCOMPARE(names(from()), List{"a"});
    }

    /// The time of its content is far in the future, and the folder has more hard links
    /// than one. That does not count for a folder.
    void folderWithATimeInTheFuture()
    {
        m_clock.start(1, false);
        QVERIFY(putFolder(from("a/in")) && put(from("a/in/x"), "text") && setTime(from("a"), ::time(nullptr) + 7200));
        tickAt(2);
        ENDS(move({"a"}), NoError);
        QCOMPARE(names(from()), List());
    }

    void oneWaitIsEnoughForSeveralEntries()
    {
        m_clock.start(1, false);
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && put(from("c"), "c"));
        tickAt(3);
        ENDS(move({"a", "b", "c"}), NoError);
        QCOMPARE(names(from()), List());
        // Three for the first one, and one for each other one.
        QCOMPARE(m_looks.load(), 5);
    }

    void exactTimesNeedNoLongWait()
    {
        QVERIFY(put(from("a"), "a"));
        tickAt(0);
        ENDS(move({"a"}), NoError);
        QVERIFY2(m_looks <= 10, qPrintable(QString::number(m_looks.load())));
    }

    // ── A time in the future ───────────────────────────────────────────────

    /// The photo of a camera in another time zone. It goes to the desktop, and back.
    void photoOfAnotherTimeZone_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isOneTime");
        QTest::addColumn<bool>("isFolder");
        for (const bool isFolder : {false, true}) {
            const char* const what = isFolder ? "folder" : "file";
            QTest::addRow("2 s, one time, %s", what) << 2 << true << isFolder;
            QTest::addRow("1 s, two times, %s", what) << 1 << false << isFolder;
        }
    }

    void photoOfAnotherTimeZone()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isOneTime);
        QFETCH(bool, isFolder);
        const QByteArray path = isFolder ? "a/x" : "a";
        QVERIFY((!isFolder || (putFolder(from("a")) && put(from("a/y"), "text y"))) && put(from(path), "photo")
                && setTime(from(path), m_later));
        m_clock.start(seconds, isOneTime);
        tickAt(2);
        ENDS(move({"a"}), NoError);
        QCOMPARE(names(from()), List());
        QCOMPARE(content(at(path)), QByteArray("photo"));
        QCOMPARE(statOf(at(path)).st_mtime, m_later);

        m_source = desktop();
        m_clock.start(seconds, isOneTime);
        tickAt(2);
        ENDS(waitFast((*m_actions)->undo()), NoError);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(from(path)), QByteArray("photo"));
        QCOMPARE(names(from()), List{"a"}); // no test file stays
    }

    /// The disk has only one time, and a save of a text with the same length gets just
    /// the time that the photo has.
    void clockComesToTheTimeOfThePhoto_data()
    {
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("isInTheRemoval");
        for (const bool isUndo : {false, true}) {
            const char* const what = isUndo ? "undo" : "move";
            QTest::addRow("%s, file, during the read", what) << isUndo << false << false;
            QTest::addRow("%s, folder, during the read", what) << isUndo << true << false;
            QTest::addRow("%s, folder, during the removal", what) << isUndo << true << true;
        }
    }

    void clockComesToTheTimeOfThePhoto()
    {
        QFETCH(bool, isUndo);
        QFETCH(bool, isFolder);
        QFETCH(bool, isInTheRemoval);
        const List files = isFolder ? List{"a/1", "a/2", "a/3"} : List{"a"};
        QVERIFY(!isFolder || putFolder(from("a")));
        for (const QByteArray& name : files) {
            // The clock comes to the first one of the times.
            const time_t time = name.endsWith('2') ? m_later + 7200 : m_later;
            QVERIFY(put(from(name), "draft 1") && setTime(from(name), time));
        }
        if (isUndo) {
            ENDS(move({"a"}), NoError);
            m_source = desktop();
        }
        const QByteArray target = isUndo ? from() : desktop();
        m_clock.start(2, true);
        int removals = 0;
        QByteArray saved;
        tickAt(2, [&](const Call& call) {
            const bool isRemoval = call.function == "renameat2" && isHidden(call.to) && !isHidden(call.from)
                && call.folder.startsWith(m_source);
            removals += isRemoval ? 1 : 0;
            const bool isNow =
                isInTheRemoval ? isRemoval && removals == 2 : call.function == "fsync" && call.folder == target;
            if (isNow && saved.isEmpty()) {
                saved = m_source + (isInTheRemoval ? QByteArray("/a/" + call.from) : QByteArray('/' + files[0]));
                m_clock.set(statOf(saved).st_mtime);
                put(saved, "draft 2");
            }
        });
        const FileActionResult result = isUndo ? waitFast((*m_actions)->undo()) : move({"a"});
        QVERIFY(!saved.isEmpty());
        QVERIFY(hasText("draft 2"));
        QCOMPARE(content(saved), QByteArray("draft 2"));
        ENDS(result, SourceKept);
        QCOMPARE(countFiles(m_source), isInTheRemoval ? 2 : files.size());
        QCOMPARE(countFiles(target), files.size());
        // Before the removal, the look comes before a file gets its hidden name. During it,
        // nothing more goes.
        QCOMPARE(removals, isInTheRemoval ? 2 : 0);
        QCOMPARE(result.failures[0].outcome, isInTheRemoval ? FileOutcome::OriginalPartial : FileOutcome::BothStay);
        QVERIFY(result.hiddenNames.isEmpty());
    }

    /// The files were made while the clock of the computer was wrong. So the time of their
    /// change is in the future too, and no program can set that one.
    void clockThatWasWrong_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<bool>("isOneTime");
        QTest::addColumn<bool>("isFolder");
        for (const bool isFolder : {false, true}) {
            const char* const what = isFolder ? "folder" : "file";
            QTest::addRow("1 s, two times, %s", what) << 1 << false << isFolder;
            QTest::addRow("2 s, one time, %s", what) << 2 << true << isFolder;
        }
    }

    void clockThatWasWrong()
    {
        QFETCH(int, seconds);
        QFETCH(bool, isOneTime);
        QFETCH(bool, isFolder);
        const QByteArray path = isFolder ? "a/in/x" : "a";
        m_clock.start(seconds, isOneTime);
        const qint64 present = m_clock.present();
        m_clock.set(present + 7200);
        QVERIFY((!isFolder || putFolder(from("a/in"))) && put(from(path), "text"));
        m_clock.set(present);
        tickAt(0);
        ENDS(move({"a"}), NoError);
        QCOMPARE(names(from()), List());
        QCOMPARE(content(at(path)), QByteArray("text"));
        QVERIFY2(m_looks <= 4, qPrintable(QString::number(m_looks.load()))); // no wait
    }

    /// The same files, and a program saves one of them. Each save shows.
    void saveAfterAWrongClock()
    {
        m_clock.start(1, false);
        const qint64 present = m_clock.present();
        m_clock.set(present + 7200);
        QVERIFY(put(from("a"), "draft 1"));
        m_clock.set(present);
        bool isSaved = false;
        tickAt(0, [&](const Call& call) {
            if (!isSaved && isRemovalOf(call, "a")) {
                isSaved = put(from("a"), "draft 2");
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("draft 2"));
    }

    /// The clock becomes wrong again during the move, and comes to the time of the change.
    /// The program that saves then sets the old time of the content, so all times are the same.
    void clockComesToTheTimeOfTheChange()
    {
        m_clock.start(1, false);
        const qint64 present = m_clock.present();
        m_clock.set(present + 7200);
        QVERIFY(put(from("a"), "draft 1") && setTime(from("a"), 1000));
        m_clock.set(present);
        bool isSaved = false;
        tickAt(0, [&](const Call& call) {
            if (!isSaved && call.function == "fsync" && call.folder == desktop()) {
                m_clock.set(present + 7200);
                isSaved = put(from("a"), "draft 2") && setTime(from("a"), 1000);
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        QVERIFY(hasText("draft 2"));
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("draft 2"));
    }

    /// A disk with two times, and the clock comes to the time of the photo just before the
    /// file gets its hidden name. The time of the change does not show a save then.
    void clockComesToThePhotoAtTheRemoval()
    {
        QVERIFY(put(from("a"), "draft 1"));
        m_clock.start(1, false);
        m_clock.tick();
        QVERIFY(setTime(from("a"), m_later));
        bool isSaved = false;
        tickAt(2, [&](const Call& call) {
            if (!isSaved && isRemovalOf(call, "a")) {
                m_clock.set(m_later);
                isSaved = put(from("a"), "draft 2");
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("draft 2"));
        QCOMPARE(names(from()), List{"a"});
    }

    void clockIsJustBeforeThePhoto_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::newRow("1 s") << 1;
        QTest::newRow("2 s") << 2;
    }

    /// The disk has one time, and its clock is one step before the time of the photo at each
    /// look before the removal. The next step begins directly after the last look, when a
    /// program that has the file open writes into it. So its text gets the time of the photo.
    void clockIsJustBeforeThePhoto()
    {
        QFETCH(int, seconds);
        QVERIFY(put(from("a"), "draft 1") && setTime(from("a"), m_later));
        m_clock.start(seconds, true);
        bool isNear = false;
        bool isSaved = false;
        QByteArray aside;
        tickAt(0, [&](const Call& call) {
            if (!isNear && call.function == "fsync" && call.folder == desktop()) {
                isNear = true;
                m_clock.set(m_later - seconds);
            } else if (isRemovalOf(call, "a")) {
                aside = call.to;
            } else if (!isSaved && !aside.isEmpty() && call.function == "statx" && call.from == aside) {
                m_clock.set(m_later);
                isSaved = put(from(aside), "draft 2");
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isNear);
        QVERIFY(!isSaved || hasText("draft 2"));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from("a")), QByteArray("draft 1"));
        QCOMPARE(content(at("a")), QByteArray("draft 1"));
        QCOMPARE(names(from()), List{"a"});
    }

    /// The clock is far from the time of the photo, so each save shows.
    void saveOfAPhotoOfAnotherTimeZone_data()
    {
        QTest::addColumn<bool>("isInTheRemoval");
        QTest::newRow("after the read") << false;
        QTest::newRow("in the removal") << true;
    }

    void saveOfAPhotoOfAnotherTimeZone()
    {
        QFETCH(bool, isInTheRemoval);
        QVERIFY(put(from("a"), "draft 1") && setTime(from("a"), m_later));
        m_clock.start(2, true);
        bool isSaved = false;
        tickAt(2, [&](const Call& call) {
            if (!isSaved
                && (isInTheRemoval ? isRemovalOf(call, "a") : call.function == "fsync" && call.folder == desktop())) {
                isSaved = put(from("a"), "draft 2");
            }
        });
        const FileActionResult result = move({"a"});
        QVERIFY(isSaved);
        ENDS(result, SourceKept);
        QCOMPARE(content(from("a")), QByteArray("draft 2"));
    }

    /// Another program replaces the test file of the look before the removal.
    void faultOfTheLastLookKeepsThePhoto_data()
    {
        QTest::addColumn<int>("look");
        QTest::newRow("before the removal") << 2;
        QTest::newRow("before the file") << 3;
    }

    void faultOfTheLastLookKeepsThePhoto()
    {
        QFETCH(int, look);
        QVERIFY(put(from("a"), "photo") && setTime(from("a"), m_later));
        m_clock.start(2, true);
        QByteArray other;
        tickAt(0, [&](const Call& call) {
            if (other.isEmpty() && m_looks == look && call.function == "renameat2" && isHidden(call.from)
                && call.folder == from()) {
                other = call.from;
                putAnother(from(other), "precious");
            }
        });
        const FileActionResult result = move({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from("a")), QByteArray("photo"));
        QCOMPARE(content(from(other)), QByteArray("precious"));
        QCOMPARE(result.hiddenNames, List{other});
        QCOMPARE(result.failures[0].hiddenNames, List{other});
    }

    /// The removal of one name changes the time of the change of the other ones, so that
    /// time does not count.
    void timeInTheFutureWithTwoNames_data()
    {
        QTest::addColumn<bool>("isClockWrong");
        QTest::newRow("a program set the time") << false;
        QTest::newRow("the clock went back") << true;
    }

    void timeInTheFutureWithTwoNames()
    {
        QFETCH(bool, isClockWrong);
        m_clock.start(2, false);
        QVERIFY(put(from("a"), "text") && (isClockWrong || setTime(from("a"), m_later))
                && ::link(from("a").constData(), from("b").constData()) == 0);
        if (isClockWrong) {
            m_clock.set(m_later - 14400);
        }
        tickAt(2);
        const FileActionResult result = move({"a"});
        QCOMPARE(content(at("a")), QByteArray("text"));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(content(from("a")), QByteArray("text"));
        QCOMPARE(m_looks.load(), 1); // a wait does not help
    }

    // ── The end of the wait ────────────────────────────────────────────────

    void clockThatStandsStillKeepsTheSource()
    {
        m_clock.start(2, true);
        QVERIFY(put(from("a"), "text"));
        QElapsedTimer timer;
        timer.start();
        const FileActionResult result = move({"a"});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QVERIFY(timer.hasExpired(2000)); // the longest step
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(names(desktop()), List{"a"});
    }

    void waitStops_data()
    {
        QTest::addColumn<bool>("isCancel");
        QTest::newRow("cancel") << true;
        QTest::newRow("end of the object") << false;
    }

    /// The clock stands still, so the wait would come to its longest time.
    void waitStops()
    {
        QFETCH(bool, isCancel);
        m_clock.start(2, true);
        QVERIFY(put(from("a"), "text"));
        QSemaphore waits;
        tickAt(0, [&](const Call& call) {
            if (isLookAtTheClock(call) && m_looks == 2) {
                waits.release();
            }
        });
        const quint64 id = (*m_actions)->moveHere(pathsOf({"a"}));
        QVERIFY(waitFor(waits));
        if (isCancel) {
            // Another action does not wait for it.
            QVERIFY(put(at("b"), "b"));
            ENDS(m_actions->actions.wait((*m_actions)->rename("b", idOf("b"), QStringLiteral("c"))), NoError);
            QVERIFY(!m_actions->actions.hasEnded(id));
            (*m_actions)->cancel(id);
            const int looks = m_looks;
            ENDS(m_actions->actions.wait(id), Canceled);
            QVERIFY(m_looks <= looks + 1);
        } else {
            m_actions->actions.end();
            QVERIFY(FileCalls::waitForThreads());
        }
        QCOMPARE(names(desktop()), isCancel ? List{"c"} : List());
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray("text"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveStepsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_movesteps.moc"
