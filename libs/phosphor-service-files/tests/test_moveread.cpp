// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Another program exchanges, changes or deletes the source during a move to another disk.

#include "filecalls.h"
#include "transfertest.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QTest>

#include <algorithm>
#include <climits>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// The disk has only one time for the content and for each change. So a rename and a
/// change of the rights show nothing.
void oneTime(const QByteArray&, struct statx& info)
{
    info.stx_ctime = info.stx_mtime;
}

/// Gives an entry another name. `keepsTimes`: the two folders have their old times after it,
/// because the program sets them again, or because the disk does not change them.
void shift(const QByteArray& path, const QByteArray& to, bool keepsTimes)
{
    const List folders{path.first(path.lastIndexOf('/')), to.first(to.lastIndexOf('/'))};
    const struct stat before[] = {statOf(folders[0]), statOf(folders[1])};
    ::rename(path.constData(), to.constData());
    for (int i = 0; keepsTimes && i < 2; ++i) {
        const timespec times[2] = {{0, UTIME_OMIT}, before[i].st_mtim};
        ::utimensat(AT_FDCWD, folders[i].constData(), times, 0);
    }
}

/// An entry with a text: the content of a file, the text of a link, or the content of the
/// file "x" in a folder.
bool make(const QByteArray& kind, const QByteArray& path, const QByteArray& text)
{
    if (kind == "link") {
        return ::symlink(text.constData(), path.constData()) == 0;
    }
    return kind == "folder" ? putFolder(path) && put(path + "/x", text) : put(path, text);
}

/// The times of the source are from before the step of its disk. So the move needs no wait,
/// and it makes the same calls each time.
constexpr time_t kOldTime = 1'000'000'000;

bool makeOld(const List& paths)
{
    return std::ranges::all_of(paths, [](const QByteArray& path) {
        struct stat info{};
        return ::lstat(path.constData(), &info) != 0 || setTime(path, kOldTime);
    });
}

QByteArray textOf(const QByteArray& kind, const QByteArray& path)
{
    if (kind == "link") {
        QByteArray text(PATH_MAX, Qt::Uninitialized);
        text.truncate(std::max<ssize_t>(::readlink(path.constData(), text.data(), size_t(text.size())), 0));
        return text;
    }
    return content(kind == "folder" ? path + "/x" : path);
}

} // namespace

class MoveReadTest : public QObject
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
        FileCalls::setStat(oneTime);
        m_actions = std::make_unique<Session>();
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
        clear(from());
        clear(desktop());
    }

    void otherEntryIsRead_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<bool>("isInside");
        QTest::addColumn<bool>("isUndo");
        for (const char* const way : {"back", "back, new times", "stays", "saved"}) {
            for (const char* const kind : {"file", "link", "folder"}) {
                if (qstrcmp(way, "saved") == 0 && qstrcmp(kind, "file") != 0) {
                    continue;
                }
                for (const bool isInside : {false, true}) {
                    if (qstrcmp(way, "back, new times") == 0 && !isInside) {
                        continue; // only a folder that is recorded shows them
                    }
                    for (const bool isUndo : {false, true}) {
                        QTest::addRow("%s, %s%s, %s", way, kind, isInside ? " in a folder" : "",
                                      isUndo ? "undo" : "move")
                            << QByteArray(way) << QByteArray(kind) << isInside << isUndo;
                    }
                }
            }
        }
    }

    /// Before each call in turn, another program gives the name to its own entry, or saves
    /// into the file. With "back", the first entry gets its name again after the copy.
    /// Then the source looks as it did before the copy, but only the other one is copied.
    /// With "new times", the folder that holds the entry shows the exchange.
    void otherEntryIsRead()
    {
        QFETCH(QByteArray, way);
        QFETCH(QByteArray, kind);
        QFETCH(bool, isInside);
        QFETCH(bool, isUndo);
        const QByteArray path = isInside ? "a/b" : "a";
        const bool isBack = way.startsWith("back");
        const bool keepsTimes = way != "back, new times";
        const QByteArray source = isUndo ? desktop() : from();
        const QByteArray target = isUndo ? from() : desktop();
        const QByteArray here = source + '/' + path;
        const QByteArray there = target + '/' + path;
        const QByteArray away = source + "/away";
        const QByteArray other = source + "/other";
        // The calls with the switch that let the copy read the other entry.
        List points;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(!isInside || (putFolder(from("a")) && put(from("a/y"), "text y")));
            QVERIFY(make(kind, from(path), "text 1"));
            QVERIFY(makeOld({from("a/b/x"), from("a/b"), from("a/x"), from("a/y"), from("a")}));
            if (isUndo) {
                ENDS(wait((*m_actions)->moveHere(pathsOf({"a"}))), NoError);
            }
            QVERIFY(make(kind, other, "text 2"));
            int count = 0;
            bool isAway = false;
            bool isDone = false;
            QByteArray point;
            FileCalls::setHook([&](const Call& call) {
                if (++count == number) {
                    point = call.function + ' ' + call.from;
                    if (way == "saved") {
                        isDone = put(here, "text 2");
                    } else if (struct stat info{}; ::lstat(here.constData(), &info) == 0) {
                        shift(here, away, keepsTimes);
                        shift(other, here, keepsTimes);
                        isAway = true;
                        isDone = true;
                    }
                } else if (isAway && isBack && call.function == "fsync" && call.folder == target) {
                    shift(here, other, keepsTimes);
                    shift(away, here, keepsTimes);
                    isAway = false;
                }
                return 0;
            });
            const FileActionResult result =
                wait(isUndo ? (*m_actions)->undo() : (*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ", " + point + ": " + result.reason.toUtf8();
            const List texts{textOf(kind, here), textOf(kind, there), textOf(kind, away)};
            QVERIFY2(way == "saved" || texts.contains("text 1"), what.constData());
            QVERIFY2(!isDone || isBack || texts.contains("text 2"), what.constData());
            if (texts[0] == "text 1" && texts[1] == "text 2") {
                points.append(point);
                QVERIFY2(result.error == FileActionError::SourceKept, what.constData());
                QCOMPARE(result.failures.size(), 1);
                QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
                QCOMPARE(result.failures[0].newName, QByteArray("a"));
                QVERIFY(!isInside || (content(from("a/y")) == "text y" && content(at("a/y")) == "text y"));
            }
        }
        // The last such call is the one that opens the entry for the copy.
        QVERIFY(!isBack || (!points.isEmpty() && points.last() == "openat " + path.last(1)));
    }

    void namesThatAreExchanged_data()
    {
        QTest::addColumn<QByteArray>("other");
        QTest::addColumn<bool>("isUndo");
        for (const char* const other : {"y", "in/x"}) {
            QTest::addRow("%s, move", other) << QByteArray(other) << false;
            QTest::addRow("%s, undo", other) << QByteArray(other) << true;
        }
    }

    /// Before each call in turn, another program exchanges two files in the folder, and it
    /// exchanges them again after the copy. The times do not show it. Each text is copied, but
    /// both can be at the wrong place.
    void namesThatAreExchanged()
    {
        QFETCH(QByteArray, other);
        QFETCH(bool, isUndo);
        const QByteArray source = isUndo ? desktop() : from();
        const QByteArray target = isUndo ? from() : desktop();
        const QByteArray one = source + "/a/x";
        const QByteArray two = source + "/a/" + other;
        const auto exchange = [&] {
            shift(one, source + "/aside", true);
            shift(two, one, true);
            shift(source + "/aside", two, true);
        };
        int countWrong = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(putFolder(from("a/in")) && put(from("a/x"), "text 1") && put(from("a/" + other), "text 2"));
            QVERIFY(makeOld({from("a/x"), from("a/y"), from("a/in/x"), from("a/in"), from("a")}));
            if (isUndo) {
                ENDS(wait((*m_actions)->moveHere(pathsOf({"a"}))), NoError);
            }
            int count = 0;
            bool isExchanged = false;
            FileCalls::setHook([&](const Call& call) {
                if (++count == number && exists(one) && exists(two)) {
                    exchange();
                    isExchanged = true;
                } else if (isExchanged && call.function == "fsync" && call.folder == target) {
                    exchange();
                    isExchanged = false;
                }
                return 0;
            });
            const FileActionResult result =
                wait(isUndo ? (*m_actions)->undo() : (*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ": " + result.reason.toUtf8();
            const bool isWrong = content(target + "/a/x") == "text 2" || content(target + "/a/" + other) == "text 1";
            if (isWrong && !isExchanged) {
                ++countWrong;
                QVERIFY2(result.error == FileActionError::SourceKept, what.constData());
                QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
                QCOMPARE(content(one), QByteArray("text 1"));
                QCOMPARE(content(two), QByteArray("text 2"));
            }
        }
        QVERIFY(countWrong > 0);
    }

    void sourceThatIsDeleted_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<bool>("isUndo");
        for (const char* const kind : {"file", "link", "folder"}) {
            QTest::addRow("%s, move", kind) << QByteArray(kind) << false;
            QTest::addRow("%s, undo", kind) << QByteArray(kind) << true;
        }
    }

    /// Another program deletes the source before each call in turn. After the last
    /// comparison, that is what the move wants, and it is a success.
    void sourceThatIsDeleted()
    {
        QFETCH(QByteArray, kind);
        QFETCH(bool, isUndo);
        const QByteArray here = isUndo ? at("a") : from("a");
        const QByteArray there = isUndo ? from("a") : at("a");
        bool isEnd = false;
        // The calls of the removal look at the source again.
        List successes;
        for (int number = 1; !isEnd; ++number) {
            begin();
            QVERIFY(make(kind, from("a"), "text 1") && makeOld({from("a/x"), from("a")}));
            if (isUndo) {
                ENDS(wait((*m_actions)->moveHere(pathsOf({"a"}))), NoError);
                // Else the number of the test files, and so that of the calls, is not the same in each
                // turn. A link cannot tell the time, so another file does it.
                QVERIFY(put(from("now")) && FileCalls::waitForALaterTime(from(), from("now")));
            }
            int count = 0;
            bool isDeleted = false;
            QByteArray point;
            FileCalls::setHook([&](const Call& call) {
                if (struct stat info{}; ++count == number && ::lstat(here.constData(), &info) == 0) {
                    point = call.function + ' ' + call.from;
                    isDeleted = true;
                    clear(here);
                }
                return 0;
            });
            const FileActionResult result =
                wait(isUndo ? (*m_actions)->undo() : (*m_actions)->moveHere(pathsOf({"a"})));
            FileCalls::setHook({});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ", " + point + ": " + result.reason.toUtf8();
            QVERIFY2(!isEnd || result.error == FileActionError::NoError, what.constData());
            for (const FileActionFailure& failure : result.failures) {
                QVERIFY2(!isDeleted || failure.outcome != FileOutcome::BothStay, what.constData());
            }
            if (result.error == FileActionError::NoError) {
                QCOMPARE(textOf(kind, there), QByteArray("text 1"));
                successes.append(point);
            } else {
                QVERIFY2(successes.isEmpty(), what.constData());
            }
        }
        QVERIFY(successes.contains("openat a"));
    }

    void stateDuringTheRead_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<bool>("isChange");
        for (const char* const kind : {"file", "link", "folder"}) {
            QTest::addRow("%s, no change", kind) << QByteArray(kind) << false;
            QTest::addRow("%s, change", kind) << QByteArray(kind) << true;
        }
    }

    /// The entry has other rights, or a link another time, while the copy reads it, and the
    /// old ones before the last look. So only the look after the last byte shows that it changed.
    void stateDuringTheRead()
    {
        QFETCH(QByteArray, kind);
        QFETCH(bool, isChange);
        QVERIFY(make(kind, from("a"), "text 1") && makeOld({from("a/x"), from("a")}));
        const mode_t rights = statOf(from("a")).st_mode & 0777;
        const auto change = [&](bool isOther) {
            if (kind == "link") {
                setTime(from("a"), isOther ? kOldTime + 1 : kOldTime);
            } else {
                ::chmod(from("a").constData(), isOther ? rights ^ S_IXOTH : rights);
            }
        };
        bool isRead = false;
        bool isBack = false;
        FileCalls::setHook([&](const Call& call) {
            if (!isRead && call.function == (kind == "link" ? "readlinkat" : "ioctl")) {
                isRead = true;
                change(isChange);
            } else if (isRead && !isBack && call.function == "fsync" && call.folder == desktop()) {
                isBack = true;
                change(false);
            }
            return 0;
        });
        const FileActionResult result = wait((*m_actions)->moveHere(pathsOf({"a"})));
        QVERIFY(isRead && isBack);
        QCOMPARE(textOf(kind, at("a")), QByteArray("text 1"));
        if (!isChange) {
            ENDS(result, NoError);
            QCOMPARE(names(from()), List());
            return;
        }
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(textOf(kind, from("a")), QByteArray("text 1"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveReadTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_moveread.moc"
