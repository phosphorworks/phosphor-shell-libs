// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "Replace" and its undo with an event before each call of the system, one after the
// other: a fault, a disk that fails from then on, a file of another program, a cancel, the
// end of the program, and each other action of the user. No text is ever lost.
// PHOSPHOR_SERVICE_FILES_FULL_SWEEP adds the rows that take long.

#include "replacetest.h"

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace ReplaceTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

const List kEvents{"look", "fault", "dead", "other", "cancel", "end"};
/// What the user does during the call. Each one works with the entry that has the name.
const List kOwnActions{"undo", "rename", "trash", "move out", "second", "empty"};

/// Each file in the folder of the test that has this text.
List where(const std::string& text)
{
    namespace fs = std::filesystem;
    List paths;
    std::error_code error;
    for (fs::recursive_directory_iterator it(root().toStdString(), error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        if (it->symlink_status(ignored).type() != fs::file_type::regular) {
            continue;
        }
        std::ifstream file(it->path());
        if (std::string(std::istreambuf_iterator<char>(file), {}) == text) {
            paths.append(QByteArray::fromStdString(it->path().string()));
        }
    }
    return paths;
}

/// The hidden name in a path, or nothing.
QByteArray hiddenIn(const QByteArray& path)
{
    for (const QByteArray& name : path.split('/')) {
        if (isHidden(name)) {
            return name;
        }
    }
    return {};
}

/// As `QTest::qWaitFor()`, but it wakes at each event and does not sleep between two
/// looks. The test waits some thousand times.
template<typename Condition>
bool waitUntil(Condition isMet)
{
    bool isLate = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &timer, [&isLate] {
        isLate = true;
    });
    timer.start(kTimeoutMs);
    while (!isMet() && !isLate) {
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents);
    }
    return isMet();
}

/// One run of the call, with one event.
struct Run
{
    QByteArray event;
    /// Where in the entry "a" the text is.
    QByteArray in;
    /// The event comes before the call with this number.
    int number = 0;

    std::atomic_bool isOn = false;
    std::atomic_bool isHit = false;
    std::atomic_bool isEnding = false;
    /// The text that the other program itself wrote over.
    QByteArray writtenOver = {};
    std::atomic<quint64> id = 0;
    QSemaphore reached{0};
    QSemaphore goOn{0};
    /// The calls at which a text was nowhere.
    QByteArray lost = {};
};

} // namespace

class ReplaceSweepTest : public QObject
{
    Q_OBJECT

    Desk m_desk;

    FileActionResult ended(quint64 id)
    {
        waitUntil([&] {
            return m_desk.session().actions.hasEnded(id);
        });
        return m_desk.wait(id);
    }

    /// The next question of this call. The number is 0 when the call ended first.
    FileConflict asked(quint64 id)
    {
        QSignalSpy& conflicts = m_desk.session().conflicts;
        waitUntil([&] {
            return !conflicts.isEmpty() || m_desk.session().actions.hasEnded(id);
        });
        return conflicts.isEmpty() ? FileConflict{} : conflicts.takeFirst().at(0).value<FileConflict>();
    }

    /// Before each call of the worker. The calls of the other actions have no event.
    int atCall(Run& run, int& count, QThread*& worker)
    {
        if (!run.isOn || (worker && worker != QThread::currentThread())) {
            return 0;
        }
        worker = QThread::currentThread();
        ++count;
        if (run.event == "dead" && count >= run.number) {
            run.isHit = true;
            return EIO;
        }
        if (count != run.number) {
            return 0;
        }
        run.isHit = true;
        if (run.event == "fault") {
            return EIO;
        }
        if (run.event == "other") {
            if (run.in.isEmpty()) {
                run.writtenOver = content(at("a"));
            } else {
                ::rename(at("a").constData(), from("moved").constData());
            }
            putAnother(at("a"), "precious");
        } else if (run.event == "cancel") {
            m_desk->cancel(run.id);
        } else {
            run.reached.release();
            QMetaObject::invokeMethod(qApp, [] { }, Qt::QueuedConnection); // wakes the test
            if (run.event == "end") {
                FileCalls::waitUntilMainWaits(run.isEnding);
            } else {
                run.goOn.acquire();
            }
        }
        return 0;
    }

    void watch(Run& run)
    {
        FileCalls::setHook([this, &run, count = 0, worker = static_cast<QThread*>(nullptr)](const Call& call) mutable {
            if (run.event != "look") {
                return atCall(run, count, worker);
            }
            if (run.isOn && (where("new").isEmpty() || where("old").isEmpty())) {
                run.lost += call.function + ' ';
            }
            return 0;
        });
    }

    /// The user does it while the call stands still. It can fail, but it must end. The result
    /// is the number of an action that ends only after the call goes on, or 0.
    quint64 act(const QByteArray& action)
    {
        if (action == "undo") {
            ended(m_desk->undo());
        } else if (action == "rename") {
            ended(m_desk->rename("a", idOf("a"), QStringLiteral("q")));
        } else if (action == "trash") {
            ended(m_desk->moveToTrash({"a"}, idsOf({"a"})));
        } else if (action == "move out") {
            ended(m_desk->moveTo({"a"}, idsOf({"a"}), from("out")));
        } else if (action == "empty") {
            const FileActionResult list = ended(m_desk->listTrash());
            const QSignalSpy progress(&*m_desk.session().actions, &FileActions::progress);
            const quint64 id = m_desk->emptyTrash(list.id);
            waitUntil([&] {
                return !progress.isEmpty() || m_desk.session().actions.hasEnded(id);
            });
            // It works to its end, or it waits for the call that stands still.
            FileCalls::waitUntilThreadWaits("empty-trash");
            return id;
        } else {
            const quint64 id = m_desk->copyHere({from("two/a")});
            if (const FileConflict conflict = asked(id); conflict.question != 0) {
                m_desk->answer(conflict.question,
                               conflict.canReplace ? FileConflictAnswer::Replace : FileConflictAnswer::KeepBoth);
            }
            if (!m_desk.session().actions.hasEnded(id) && asked(id).question != 0) {
                m_desk->cancel(id); // the entry changed after the answer
            }
            ended(id);
        }
        return 0;
    }

    /// Lets the call go on to its end. False when it was the end of the program.
    bool finish(Run& run, FileActionResult& result)
    {
        QSignalSpy& conflicts = m_desk.session().conflicts;
        const auto isEnd = [&] {
            return m_desk.session().actions.hasEnded(run.id);
        };
        waitUntil([&] {
            return isEnd() || !conflicts.isEmpty() || run.reached.available() > 0;
        });
        if (run.reached.tryAcquire()) {
            if (run.event == "end") {
                run.isEnding = true;
                m_desk.stop();
                return false;
            }
            const quint64 late = act(run.event);
            run.goOn.release();
            if (late != 0) {
                ended(late);
            }
            waitUntil([&] {
                return isEnd() || !conflicts.isEmpty();
            });
        }
        if (!isEnd()) {
            m_desk->cancel(run.id); // a question that came again
        }
        result = ended(run.id);
        return true;
    }

    /// The entries of the call and of the other actions.
    void prepare(const QByteArray& way, bool isFolder)
    {
        m_desk.begin(*s_guard);
        const QByteArray in = isFolder ? "/in/x" : "";
        QVERIFY(!isFolder || (putFolder(at("z/in")) && putFolder(from("a/in"))));
        QVERIFY(put(at("z") + in, "old") && put(from("a") + in, "new"));
        QVERIFY(putFolder(from("out")) && putFolder(from("two")) && put(from("two/a"), "third"));
        // The action before the call, for "undo".
        ENDS(m_desk.wait(m_desk->rename("z", idOf("z"), QStringLiteral("a"))), NoError);
        if (way == "disk") {
            FileCalls::setDisks({{from(), 77, false}});
        }
    }

    /// What must be true after each event.
    void check(const Run& run, bool isMove, bool isEnd, const FileActionResult& result, bool isPlaced)
    {
        const List olds = where("old");
        const List news = where("new");
        const QByteArray state = QByteArray::number(run.number) + ": " + result.reason.toUtf8() + " | " + run.lost
            + "| old " + olds.join(' ') + " | new " + news.join(' ');
        QVERIFY2(run.lost.isEmpty(), state.constData());
        QVERIFY2(where("third").contains(from("two/a")), state.constData());
        // Only the user can empty the trash.
        QVERIFY2(!olds.isEmpty() || run.event == "empty" || run.writtenOver == "old", state.constData());
        if (run.event == "other") {
            // The other program writes over the file that has the name. That can be the new one.
            QVERIFY2(!run.isHit || !where("precious").isEmpty(), state.constData());
        }
        QVERIFY2(!news.isEmpty() || run.writtenOver == "new", state.constData());
        // The source of a copy stays, so the text of the new one counts at its own place.
        QVERIFY2(isMove || news.contains(from("a") + run.in), state.constData());
        const bool isAlone = !kOwnActions.contains(run.event) && run.event != "other";
        QVERIFY2(!isAlone || isEnd || result.error != FileActionError::NoError || isPlaced, state.constData());
        if (!isEnd && result.error != FileActionError::NoError) {
            for (const QByteArray& path : olds + news) {
                const QByteArray hidden = hiddenIn(path);
                QVERIFY2(hidden.isEmpty() || result.hiddenNames.contains(hidden)
                             || result.reason.contains(QString::fromUtf8(hidden)),
                         state.constData());
            }
        }
    }

    static void addRows(const List& events)
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("event");
        const bool isFull = qEnvironmentVariableIsSet("PHOSPHOR_SERVICE_FILES_FULL_SWEEP");
        for (const QByteArray& way : List{"copy", "move", "disk"}) {
            for (const bool isFolder : {false, true}) {
                for (const QByteArray& event : events) {
                    // The rest has the same ends, and takes long.
                    const bool isShort = event == "look" || (!isFolder && (event == "fault" || way == "move"));
                    if (isShort || isFull) {
                        QTest::addRow("%s, %s, %s", way.constData(), isFolder ? "folder" : "file", event.constData())
                            << way << isFolder << event;
                    }
                }
            }
        }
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

    void noTextIsLost_data()
    {
        addRows(kEvents + kOwnActions);
    }

    void noTextIsLost()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, event);
        for (int number = 1;; ++number) {
            prepare(way, isFolder);
            Run run{.event = event, .in = isFolder ? "/in/x" : "", .number = number};
            watch(run);
            run.id = m_desk.start(way != "copy");
            const FileConflict conflict = asked(run.id);
            QVERIFY(conflict.canReplace);
            run.isOn = true;
            m_desk->answer(conflict.question, FileConflictAnswer::Replace);
            FileActionResult result;
            const bool isEnd = !finish(run, result);
            run.isOn = false;
            check(run, way != "copy", isEnd, result, content(at("a") + run.in) == "new");
            if (QTest::currentTestFailed() || !run.isHit) {
                break;
            }
            // An undo must not tell more than it did.
            if (event == "empty" && m_desk->canUndo()) {
                const FileActionResult undone = ended(m_desk->undo());
                QVERIFY2(undone.error != FileActionError::NoError || content(at("a") + run.in) == "old",
                         qPrintable(QStringLiteral("%1: %2").arg(number).arg(undone.reason)));
            }
        }
    }

    void undoLosesNoText_data()
    {
        // The undo itself is the last action.
        addRows(kEvents + kOwnActions.sliced(1));
    }

    void undoLosesNoText()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, event);
        for (int number = 1;; ++number) {
            prepare(way, isFolder);
            ENDS(m_desk.wait(m_desk.replace(way != "copy")), NoError);
            Run run{.event = event, .in = isFolder ? "/in/x" : "", .number = number};
            watch(run);
            run.isOn = true;
            run.id = m_desk->undo();
            FileActionResult result;
            const bool isEnd = !finish(run, result);
            run.isOn = false;
            check(run, way != "copy", isEnd, result, content(at("a") + run.in) == "old");
            if (QTest::currentTestFailed() || !run.isHit) {
                break;
            }
        }
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    ReplaceSweepTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_replacesweep.moc"
