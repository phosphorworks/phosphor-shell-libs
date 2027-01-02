// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The question about a taken name, the progress, the stop and the undo of a
// copy. A semaphore in the hook holds the worker when a test needs "during".

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <atomic>
#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

using List = QByteArrayList;

constexpr int kTimeoutMs = 60000;

QByteArray from(const QByteArray& name = {})
{
    return root() + "/source" + (name.isEmpty() ? "" : "/") + name;
}

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

QByteArray trashed(const QByteArray& name)
{
    return trash() + "/files/" + name;
}

bool setTime(const QByteArray& path, time_t seconds)
{
    const timespec times[2] = {{0, UTIME_OMIT}, {seconds, 0}};
    return ::utimensat(AT_FDCWD, path.constData(), times, AT_SYMLINK_NOFOLLOW) == 0;
}

/// A copy starts through the event loop of this thread, so the loop must run.
bool waitFor(QSemaphore& semaphore, int count = 1)
{
    return QTest::qWaitFor(
        [&] {
            return semaphore.tryAcquire(count);
        },
        kTimeoutMs);
}

/// A copy that starts tells its progress first. One that must wait takes the whole
/// time here.
bool hasStarted(const QSignalSpy& progress)
{
    return QTest::qWaitFor(
        [&progress] {
            return !progress.isEmpty();
        },
        1000);
}

/// Holds the copy at the first call that fits, until `goOn`.
struct Gate
{
    QSemaphore reached;
    QSemaphore goOn;
    /// How often the held function was called, also after the hold.
    std::atomic<int> calls = 0;

    void hold(const QByteArray& function, const QByteArray& path = {})
    {
        FileCalls::setHook([this, function, path, isDone = false](const Call& call) mutable {
            calls += call.function == function ? 1 : 0;
            if (!isDone && call.function == function && call.folder.endsWith(path)) {
                isDone = true;
                reached.release();
                goOn.acquire();
            }
            // A reflink would leave no parts.
            return function == "copy_file_range" && call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
    }
    [[nodiscard]] bool isReached()
    {
        return waitFor(reached);
    }
};

/// The id of an entry of the desktop folder, as the model gives it.
QString idOf(const QByteArray& name)
{
    return FileCalls::idAt(desktop() + '/' + name);
}

} // namespace

class TransferTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;
    std::unique_ptr<QSignalSpy> m_questions;

    quint64 copyHere(const List& sources)
    {
        List paths;
        for (const QByteArray& name : sources) {
            paths.append(from(name));
        }
        return (*m_actions)->copyHere(paths);
    }

    /// Waits for the next question.
    FileConflict question()
    {
        if (m_questions->isEmpty() && !m_questions->wait(kTimeoutMs)) {
            return {};
        }
        return m_questions->takeFirst().at(0).value<FileConflict>();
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
        m_actions = std::make_unique<Actions>();
        m_questions = std::make_unique<QSignalSpy>(&**m_actions, &FileActions::conflict);
    }

    void cleanup()
    {
        m_questions.reset();
        m_actions.reset();
        FileCalls::end();
        clear(from());
    }

    // ── The question ───────────────────────────────────────────────────────

    void questionKnowsAnArchive()
    {
        QVERIFY(put(at("a.zip"), "old") && put(from("a.zip"), "new"));
        copyHere({"a.zip"});
        const FileConflict asked = question();
        QCOMPARE(asked.existing.kind, EntryKind::Archive);
        QCOMPARE(asked.incoming.kind, EntryKind::Archive);
        (*m_actions)->answer(asked.question, FileConflictAnswer::Skip);
    }

    void questionHasTheFacts()
    {
        QVERIFY(put(at("Notes.txt"), "old") && put(from("Notes.txt"), "longer") && putFolder(at("Folder"))
                && putFolder(from("Folder")) && put(from("free"), "x") && put(at("p.png"), "1")
                && putLink(from("p.png"), "nowhere"));
        QVERIFY(setTime(at("Notes.txt"), 1000) && setTime(from("Notes.txt"), 2000));
        QVERIFY(setTime(at("Folder"), 4000) && setTime(from("Folder"), 3000));
        const quint64 id = copyHere({"Notes.txt", "free", "Folder", "p.png"});
        const FileConflict first = question();
        QCOMPARE(first.id, id);
        QVERIFY(first.question != 0 && first.question != id);
        QCOMPARE(first.fileName, QByteArray("Notes.txt"));
        QCOMPARE(first.label, QStringLiteral("Notes.txt"));
        QCOMPARE(first.others, quint64(2));
        QCOMPARE(first.existing.folder, desktop());
        QCOMPARE(first.existing.place, QStringLiteral("Desktop"));
        QCOMPARE(first.existing.size, qint64(3));
        QCOMPARE(first.existing.modified, qint64(1000) * 1000000000);
        QCOMPARE(first.existing.kind, EntryKind::File);
        QCOMPARE(first.existing.mimeType, QStringLiteral("text/plain"));
        QVERIFY(!first.existing.isNewer && first.incoming.isNewer);
        QCOMPARE(first.incoming.folder, from());
        QCOMPARE(first.incoming.place, QStringLiteral("source"));
        QCOMPARE(first.incoming.size, qint64(6));
        QCOMPARE(names(desktop()), (List{"Folder", "Notes.txt", "p.png"})); // nothing is made before the answer
        (*m_actions)->answer(first.question, FileConflictAnswer::KeepBoth);

        const FileConflict second = question();
        QCOMPARE(second.fileName, QByteArray("Folder"));
        QCOMPARE(second.others, quint64(1));
        QCOMPARE(second.existing.kind, EntryKind::Folder);
        QVERIFY(second.existing.isNewer && !second.incoming.isNewer);
        (*m_actions)->answer(second.question, FileConflictAnswer::Skip);

        const FileConflict third = question();
        QCOMPARE(third.others, quint64(0));
        QCOMPARE(third.existing.kind, EntryKind::Picture);
        QVERIFY(third.incoming.isSymlink && third.incoming.kind == EntryKind::File);
        (*m_actions)->answer(third.question, FileConflictAnswer::KeepBoth);

        const FileActionResult result = m_actions->wait(id);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, (List{"Notes 2.txt", "free", "p 2.png"}));
        QCOMPARE(result.skipped, List{from("Folder")});
        QCOMPARE(content(at("Notes.txt")), QByteArray("old"));
        QCOMPARE(content(at("Notes 2.txt")), QByteArray("longer"));
        QCOMPARE(names(desktop()), (List{"Folder", "Notes 2.txt", "Notes.txt", "free", "p 2.png", "p.png"}));
    }

    void answerForAll_data()
    {
        QTest::addColumn<FileConflictAnswer>("answer");
        QTest::newRow("skip") << FileConflictAnswer::Skip;
        QTest::newRow("keep both") << FileConflictAnswer::KeepBoth;
    }

    void answerForAll()
    {
        QFETCH(FileConflictAnswer, answer);
        List sources;
        for (const char* const name : {"a", "b", "c"}) {
            QVERIFY(put(at(name), "old") && put(from(name), "new"));
            sources.append(name);
        }
        const quint64 id = copyHere(sources);
        (*m_actions)->answer(question().question, answer, true);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::NoError);
        QVERIFY(m_questions->isEmpty());
        const bool isSkip = answer == FileConflictAnswer::Skip;
        QCOMPARE(result.fileNames, isSkip ? List() : (List{"a 2", "b 2", "c 2"}));
        QCOMPARE(result.skipped.size(), isSkip ? 3 : 0);
        QCOMPARE(content(at("b")), QByteArray("old"));
        QCOMPARE((*m_actions)->canUndo(), !isSkip);
    }

    /// Two clicks on one button must not answer the question that comes next.
    void eachQuestionTakesOneAnswer()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new") && put(at("b"), "old") && put(from("b"), "new"));
        const quint64 id = copyHere({"a", "b"});
        const quint64 first = question().question;
        (*m_actions)->answer(0, FileConflictAnswer::KeepBoth, true);
        (*m_actions)->answer(first + 1000, FileConflictAnswer::KeepBoth, true);
        (*m_actions)->answer(first, FileConflictAnswer::Skip);
        (*m_actions)->answer(first, FileConflictAnswer::KeepBoth, true);
        const FileConflict second = question();
        QCOMPARE(second.fileName, QByteArray("b"));
        (*m_actions)->answer(first, FileConflictAnswer::KeepBoth, true);
        QVERIFY(!m_actions->hasEnded(id));
        (*m_actions)->answer(second.question, FileConflictAnswer::Skip);
        QCOMPARE(m_actions->wait(id).skipped, (List{from("a"), from("b")}));
        QCOMPARE(names(desktop()), (List{"a", "b"}));
    }

    /// Two files of one call have one name. The second one meets the first copy.
    void sameNameTwiceInOneCallAsks()
    {
        QVERIFY(putFolder(from("one")) && putFolder(from("two")) && put(from("one/a"), "1") && put(from("two/a"), "2"));
        const quint64 id = copyHere({"one/a", "two/a", "one/a"});
        const FileConflict asked = question();
        QCOMPARE(asked.existing.size, qint64(1));
        QCOMPARE(asked.incoming.place, QStringLiteral("two"));
        (*m_actions)->answer(asked.question, FileConflictAnswer::KeepBoth);
        QCOMPARE(m_actions->wait(id).fileNames, (List{"a", "a 2"}));
        QCOMPARE(content(at("a")), QByteArray("1"));
    }

    void questionStopsNoOtherAction()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new") && put(from("b"), "b"));
        const quint64 id = copyHere({"a"});
        const quint64 asked = question().question;
        SUCCEEDS((*m_actions)->makeFolder(QStringLiteral("folder")));
        SUCCEEDS(copyHere({"b"}));
        QCOMPARE(m_actions->empty().error, FileActionError::NoError);
        QVERIFY(!m_actions->hasEnded(id));
        (*m_actions)->answer(asked, FileConflictAnswer::KeepBoth);
        SUCCEEDS(id);
        QCOMPARE(names(desktop()), (List{"a", "a 2", "b", "folder"}));
    }

    /// QML can pass each number.
    void unknownAnswerIsNoAnswer()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const quint64 id = copyHere({"a"});
        const quint64 asked = question().question;
        for (const int number : {-1, 0, 4, 100, 257, 258, 259, 65537}) {
            (*m_actions)->answer(asked, static_cast<FileConflictAnswer>(number), true);
        }
        SUCCEEDS((*m_actions)->makeFolder(QStringLiteral("folder")));
        QVERIFY(!m_actions->hasEnded(id));
        (*m_actions)->answer(asked, FileConflictAnswer::KeepBoth);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.fileNames, List{"a 2"});
    }

    /// The target folder gets another place while the copy waits or works. Nothing
    /// goes into a folder that the user cannot see there, such as one in the trash.
    void targetThatMovesAway_data()
    {
        QTest::addColumn<QByteArray>("moment");
        QTest::addColumn<bool>("hasNewFolder");
        for (const char* const moment : {"question", "next entry", "name"}) {
            QTest::addRow("%s", moment) << QByteArray(moment) << false;
            QTest::addRow("%s, with a new folder", moment) << QByteArray(moment) << true;
        }
    }

    void targetThatMovesAway()
    {
        QFETCH(QByteArray, moment);
        QFETCH(bool, hasNewFolder);
        const bool isAsked = moment == "question";
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && put(at("c"), "c") && putFolder(at("t"))
                && (!isAsked || put(at("t/a"), "old")));
        const auto move = [hasNewFolder] {
            ::rename(at("t").constData(), from("t").constData());
            if (hasNewFolder) {
                putFolder(at("t"));
            }
        };
        std::atomic<int> reads = 0;
        FileCalls::setHook([=, &reads, isDone = false](const Call& call) mutable {
            reads += call.function == "ioctl" ? 1 : 0;
            const QByteArray next = moment == "name" ? QByteArray("a") : QByteArray("b");
            // The count of the entries opens them too, before the copy of "a".
            const bool isIt = moment == "name" ? call.function == "ioctl"
                                               : call.function == "statx" && call.from == next && exists(at("t/a"));
            if (!isAsked && !isDone && isIt) {
                isDone = true;
                move();
            }
            return 0;
        });
        const quint64 id = (*m_actions)->copyTo({"a", "b", "c"}, at("t"));
        if (isAsked) {
            const quint64 asked = question().question;
            QVERIFY(asked != 0);
            move();
            (*m_actions)->answer(asked, FileConflictAnswer::KeepBoth);
        }
        const FileActionResult result = m_actions->wait(id);
        QVERIFY2(result.error == FileActionError::FolderUnusable, qPrintable(result.reason));
        QCOMPARE(result.folderState, FolderState::Missing);
        QCOMPARE(result.failures.size(), moment == "next entry" ? 2 : 3);
        QVERIFY(!isAsked || reads == 0); // nothing is copied for a folder that is gone
        QCOMPARE(result.fileNames, moment == "next entry" ? List{"a"} : List());
        QCOMPARE(names(from("t")), moment == "name" ? List() : List{"a"});
        QCOMPARE(names(at("t")), List());
        QCOMPARE(names(desktop()), hasNewFolder ? (List{"a", "b", "c", "t"}) : (List{"a", "b", "c"}));
    }

    /// Another copy runs into a folder that this one copies. Its hidden part is no
    /// file of the user.
    void hiddenPartOfAnotherCopyIsLeftOut_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("just made") << QByteArray("openat");
        QTest::newRow("in a file") << QByteArray("copy_file_range");
    }

    void hiddenPartOfAnotherCopyIsLeftOut()
    {
        QFETCH(QByteArray, function);
        QVERIFY(putFolder(at("t")) && put(at("t/z"), "z") && putFolder(from("a"))
                && put(from("a/x"), QByteArray(3000000, 'x')));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<bool> isHeld = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == function
                && (function != "openat" || (call.from.startsWith(".phosphor-") && call.folder == at("t")));
            if (isIt && !isHeld.exchange(true)) {
                reached.release();
                goOn.acquire();
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
        Actions other;
        other->setFolder(QFile::decodeName(from()));
        const quint64 id = other->copyTo({"a"}, at("t"));
        const bool isReached = waitFor(reached);
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        const FileActionResult result = m_actions->wait((*m_actions)->duplicate({"t"}));
        goOn.release();
        QVERIFY(isReached);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(at("t 2")), List{"z"});
        const auto last = progress.last().at(0).value<FileTransferProgress>();
        QCOMPARE(last.entriesTotal, quint64(2)); // "t" and "z"
        QCOMPARE(other.wait(id).error, FileActionError::NoError);
        QCOMPARE(names(at("t")), (List{"a", "z"}));
        // It is a file of the user now.
        QVERIFY(::rename(at("t/a").constData(), at("t/.phosphor-a").constData()) == 0);
        SUCCEEDS((*m_actions)->duplicate({"t"}));
        QCOMPARE(names(at("t 3")), (List{".phosphor-a", "z"}));
    }

    /// The other copy ends between the look at its hidden part and the question if a
    /// copy has it.
    void partThatGetsItsNameNowIsLeftOut()
    {
        QVERIFY(putFolder(at("t")) && put(at("t/z"), "z") && put(from("a"), QByteArray(3000000, 'x')));
        QSemaphore reached;
        QSemaphore goOn;
        FileCalls::setHook([&, isHeld = false](const Call& call) mutable {
            if (call.function == "copy_file_range" && !isHeld) {
                isHeld = true;
                reached.release();
                goOn.acquire();
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
        std::atomic<bool> isArmed = false;
        std::atomic<bool> hasEnded = false;
        FileCalls::setStat([&](const QByteArray& path, struct statx&) {
            // In the copy, and not in the count before it.
            const bool isIt = path.startsWith(at("t/.phosphor-")) && names(desktop()) != List{"t"};
            if (isIt && isArmed.exchange(false)) {
                goOn.release();
                for (int i = 0; i < kTimeoutMs && !hasEnded; ++i) {
                    ::usleep(1000);
                }
            }
        });
        Actions other;
        other->setFolder(QFile::decodeName(from()));
        QObject::connect(&*other, &FileActions::finished, &*other, [&hasEnded] {
            hasEnded = true;
        });
        const quint64 id = other->copyTo({"a"}, at("t"));
        const bool isReached = waitFor(reached);
        isArmed = true;
        const FileActionResult result = m_actions->wait((*m_actions)->duplicate({"t"}));
        const bool wasSeen = !isArmed;
        goOn.release();
        QCOMPARE(other.wait(id).error, FileActionError::NoError);
        QVERIFY(isReached && wasSeen && hasEnded);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(names(at("t 2")), List{"z"});
        QCOMPARE(names(at("t")), (List{"a", "z"}));
    }

    /// The name alone tells nothing. But a hidden part can go at each moment.
    void hiddenNameAloneIsAFile()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/.phosphor-1"), "text") && put(from("top/.phosphor-2"), "x"));
        FileCalls::setHook([](const Call& call) {
            // In the copy, and not in the count before it.
            if (call.function == "openat" && call.from == ".phosphor-2" && !names(desktop()).isEmpty()) {
                ::unlink(from("top/.phosphor-2").constData());
            }
            return 0;
        });
        SUCCEEDS(copyHere({"top"}));
        QCOMPARE(names(at("top")), List{".phosphor-1"});
        QCOMPARE(content(at("top/.phosphor-1")), QByteArray("text"));
    }

    void cancelEndsTheQuestion()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new") && put(from("b"), "b") && put(from("c"), "c"));
        const quint64 id = copyHere({"b", "a", "c"});
        const quint64 asked = question().question;
        (*m_actions)->cancel(id);
        (*m_actions)->answer(asked, FileConflictAnswer::KeepBoth); // too late
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("a"));
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QCOMPARE(content(at("a")), QByteArray("old"));
        SUCCEEDS((*m_actions)->undo()); // what is complete can be undone
        QCOMPARE(names(desktop()), List{"a"});
    }

    void destructorEndsTheQuestion()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        // A thread that hangs at the question costs 500 ms each time. A busy machine
        // can do so too, but not in each try.
        qint64 best = kTimeoutMs;
        for (int i = 0; i < 10 && best >= 250; ++i) {
            copyHere({"a"});
            QVERIFY(question().question != 0);
            m_questions.reset();
            QElapsedTimer timer;
            timer.start();
            m_actions->end();
            best = qMin(best, timer.elapsed());
            QVERIFY(FileCalls::waitForThreads());
            m_actions = std::make_unique<Actions>();
            m_questions = std::make_unique<QSignalSpy>(&**m_actions, &FileActions::conflict);
        }
        QVERIFY2(best < 250, qPrintable(QString::number(best)));
        QCOMPARE(names(desktop()), List{"a"});
    }

    // ── A file onto itself, and a duplicate ────────────────────────────────

    void duplicateGetsTheNextNumber()
    {
        QVERIFY(put(at("a.tar.gz"), "x") && putFolder(at("v1.2")) && put(at("v1.2/in"), "in")
                && put(at("a 2.tar.gz"), "y") && put(at("caf\xE9"), "z"));
        const FileActionResult result =
            m_actions->wait((*m_actions)->duplicate({"a.tar.gz", "v1.2", "caf\xE9", "a.tar.gz"}));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.action, FileAction::Duplicate);
        QCOMPARE(result.fileNames, (List{"a 3.tar.gz", "v1.2 2", "caf\xE9 2"}));
        QCOMPARE(content(at("v1.2 2/in")), QByteArray("in"));
        QCOMPARE(content(at("a 2.tar.gz")), QByteArray("y"));
        QVERIFY(m_questions->isEmpty());
        QCOMPARE((*m_actions)->undoAction(), FileAction::Duplicate);
    }

    void fileOntoItselfAsksNothing_data()
    {
        QTest::addColumn<bool>("isHardLink");
        QTest::newRow("through a link") << false;
        QTest::newRow("second hard link") << true;
    }

    void fileOntoItselfAsksNothing()
    {
        QFETCH(bool, isHardLink);
        QVERIFY(put(at("a"), "text") && putLink(from("desk"), desktop()));
        QVERIFY(::link(at("a").constData(), from("a").constData()) == 0);
        const FileActionResult result = m_actions->wait(copyHere({isHardLink ? "a" : "desk/a"}));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, List{"a 2"});
        QVERIFY(m_questions->isEmpty());
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void copyToAnotherFolder()
    {
        QVERIFY(put(at("a"), "a") && putFolder(at("b")) && put(from("a"), "old"));
        const quint64 id = (*m_actions)->copyTo({"a", "b"}, from());
        (*m_actions)->answer(question().question, FileConflictAnswer::KeepBoth);
        QCOMPARE(m_actions->wait(id).fileNames, (List{"a 2", "b"}));
        QCOMPARE(names(from()), (List{"a", "a 2", "b"}));
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        // The undo works in the folder of the copy.
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        // The home folder is good as a target, and its path has each byte.
        QVERIFY(putFolder(from("caf\xE9")));
        SUCCEEDS((*m_actions)->copyTo({"a"}, from("caf\xE9")));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(from("caf\xE9")), List());
        const QByteArray home = QFile::encodeName(s_guard->home());
        SUCCEEDS((*m_actions)->copyTo({"a"}, home));
        QVERIFY(exists(home + "/a"));
        SUCCEEDS((*m_actions)->undo());
        QVERIFY(!exists(home + "/a"));
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void undoMovesTheCopiesToTheTrash()
    {
        QVERIFY(put(from("a"), "a") && putFolder(from("b")) && put(from("b/x"), "x") && put(at("old"), "old"));
        SUCCEEDS(copyHere({"a", "b"}));
        QCOMPARE((*m_actions)->undoAction(), FileAction::Copy);
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QVERIFY(undone.isUndo && undone.action == FileAction::Copy);
        QCOMPARE(undone.fileNames, (List{"a", "b"}));
        QCOMPARE(names(desktop()), List{"old"});
        QCOMPARE(content(trashed("a")), QByteArray("a"));
        QCOMPARE(content(trashed("b/x")), QByteArray("x"));
        QCOMPARE(names(from()), (List{"a", "b"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void undoLeavesAChangedCopy_data()
    {
        QTest::addColumn<bool>("isReplaced");
        QTest::newRow("written") << false;
        QTest::newRow("replaced") << true;
    }

    void undoLeavesAChangedCopy()
    {
        QFETCH(bool, isReplaced);
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        QVERIFY(setTime(from("a"), 1000));
        SUCCEEDS(copyHere({"a", "b"}));
        if (isReplaced) {
            QVERIFY(put(at("new"), "a") && setTime(at("new"), 1000));
            QVERIFY(::rename(at("new").constData(), at("a").constData()) == 0);
        } else {
            QVERIFY(put(at("a"), "work of the user"));
        }
        const FileActionResult undone = m_actions->wait((*m_actions)->undo());
        QCOMPARE(undone.error, FileActionError::ChangedSince);
        QCOMPARE(undone.fileNames, List{"b"});
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(content(at("a")), isReplaced ? QByteArray("a") : QByteArray("work of the user"));
    }

    void undoWithNoTrashLeavesTheCopy()
    {
        QVERIFY(put(from("a"), "a"));
        SUCCEEDS(copyHere({"a"}));
        clear(trash());
        QVERIFY(put(trash(), "no folder"));
        FAILS((*m_actions)->undo(), NoTrash);
        QCOMPARE(content(at("a")), QByteArray("a"));
        clear(trash());
    }

    void undoThatCannotTellThePlace_data()
    {
        QTest::addColumn<bool>("isCopy");
        QTest::addColumn<QByteArray>("event");
        QTest::addColumn<bool>("canBe");
        QTest::addColumn<bool>("isInTrash");
        for (const bool isCopy : {true, false}) {
            const auto row = [isCopy](const char* event, bool canBe, bool isInTrash) {
                QTest::addRow("%s, %s", isCopy ? "copy" : "new text file", event)
                    << isCopy << QByteArray(event) << canBe << isInTrash;
            };
            row("last look fails", true, true);
            row("move fails, no look works", true, false);
            row("move reports a fault, no look works", true, true);
            row("other file cannot go back, no look works", true, true);
            row("move fails", false, false);
            row("move fails, no look into the trash", true, false);
            row("move fails, no look at the name", true, false);
            row("other file cannot go back", false, true);
            row("no trash", false, false);
        }
    }

    /// The disk fails while the undo moves the new one to the trash. `canBeInTrash` is false
    /// when the looks showed where it is.
    void undoThatCannotTellThePlace()
    {
        QFETCH(bool, isCopy);
        QFETCH(QByteArray, event);
        QFETCH(bool, canBe);
        QFETCH(bool, isInTrash);
        QVERIFY(put(from("a"), ""));
        SUCCEEDS(isCopy ? copyHere({"a"}) : (*m_actions)->makeTextFile(QStringLiteral("a")));
        if (event == "no trash") {
            clear(trash());
            QVERIFY(put(trash(), "no folder"));
        }
        const QByteArray files = trash() + "/files";
        const bool isOther = event.startsWith("other file");
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                ++moves;
                if (isOther) {
                    // Another program saves the file before each move.
                    put(at("new"), moves == 1 ? "theirs" : "newest");
                    ::rename(at("new").constData(), at("a").constData());
                } else if (event == "move reports a fault, no look works") {
                    ::rename(at("a").constData(), QByteArray(files + "/a").constData());
                }
                return event == "last look fails" || isOther ? 0 : EIO;
            }
            if (moves == 0 || call.function != "statx" || call.from != "a") {
                return 0;
            }
            const bool isTrash = call.folder == files;
            const bool fails = event == "last look fails" ? isTrash
                : event.endsWith("no look works")         ? moves == (isOther ? 2 : 1)
                : event.endsWith("into the trash")        ? isTrash
                                                          : event.endsWith("at the name") && !isTrash;
            return fails ? EIO : 0;
        });
        const FileActionResult result = m_actions->wait((*m_actions)->undo());
        FileCalls::setHook({});
        const char* const reason = qPrintable(result.reason);
        QVERIFY2(result.error != FileActionError::NoError, reason);
        QCOMPARE(result.failures.size(), isCopy ? 1 : 0);
        QVERIFY2((isCopy ? result.failures[0].canBeInTrash : result.canBeInTrash) == canBe, reason);
        QCOMPARE(result.reason.contains(QLatin1String("can be in the trash as")), canBe);
        if (event == "no trash") {
            clear(trash());
        }
        QCOMPARE(exists(files + "/a"), isInTrash);
        QCOMPARE(exists(at("a")), !isInTrash || isOther);
        // Without its info file, nothing could bring it back.
        QCOMPARE(exists(trash() + "/info/a.trashinfo"), canBe || isInTrash);
    }

    void undoWithAFalseFault_data()
    {
        QTest::addColumn<bool>("isCopy");
        QTest::newRow("copy") << true;
        QTest::newRow("new text file") << false;
    }

    /// The move reports a fault, and the file is in the trash. So the undo is done.
    void undoWithAFalseFault()
    {
        QFETCH(bool, isCopy);
        QVERIFY(put(from("a"), ""));
        SUCCEEDS(isCopy ? copyHere({"a"}) : (*m_actions)->makeTextFile(QStringLiteral("a")));
        FileCalls::setHook([](const Call& call) {
            if (call.function != "renameat2") {
                return 0;
            }
            ::rename(at("a").constData(), QByteArray(trash() + "/files/a").constData());
            return EIO;
        });
        SUCCEEDS((*m_actions)->undo());
        QVERIFY(exists(trash() + "/files/a") && exists(trash() + "/info/a.trashinfo"));
        QVERIFY(!exists(at("a")));
    }

    /// One list for all: the copy is a step between two others.
    void undoGoesThroughOneList()
    {
        QVERIFY(put(from("a"), "a"));
        SUCCEEDS((*m_actions)->makeFolder(QStringLiteral("one")));
        SUCCEEDS(copyHere({"a"}));
        SUCCEEDS((*m_actions)->rename("a", idOf("a"), QStringLiteral("b")));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(desktop()), (List{"a", "one"}));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(desktop()), List{"one"});
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(desktop()), List());
        FAILS((*m_actions)->undo(), NothingToUndo);
    }

    void failedCopyIsNoStep()
    {
        const FileActionResult result = m_actions->wait(copyHere({"gone"}));
        QCOMPARE(result.error, FileActionError::SourceMissing);
        QVERIFY(!(*m_actions)->canUndo());
        SUCCEEDS(copyHere({}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The copy waits for the actions before it.
    void earlierActionsComeFirst()
    {
        QVERIFY(put(at("a"), "a"));
        Gate gate;
        gate.hold("renameat2");
        (*m_actions)->rename("a", idOf("a"), QStringLiteral("b"));
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        const quint64 id = (*m_actions)->duplicate({"b"});
        const bool isReached = gate.isReached();
        const bool isEarly = hasStarted(progress);
        gate.goOn.release();
        QVERIFY(isReached && !isEarly);
        SUCCEEDS(id);
        QCOMPARE(names(desktop()), (List{"b", "b 2"}));
    }

    // ── Progress and stop ──────────────────────────────────────────────────

    void progressTellsBytesAndEntries()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x\n"), QByteArray(5000, 'x')) && putLink(from("top/l"), "x")
                && put(from("a"), QByteArray(700, 'a')) && put(at("a"), "old"));
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        const quint64 id = copyHere({"top", "a"});
        // While the user reads the question, the total is known.
        (*m_actions)->answer(question().question, FileConflictAnswer::Skip);
        SUCCEEDS(id);
        QVERIFY(progress.size() >= 2);
        const auto first = progress.first().at(0).value<FileTransferProgress>();
        QVERIFY(first.id == id && !first.isTotalKnown && first.bytesDone == 0);
        const auto last = progress.last().at(0).value<FileTransferProgress>();
        QVERIFY(last.isTotalKnown);
        QCOMPARE(last.bytesTotal, quint64(5700));
        QCOMPARE(last.bytesDone, quint64(5700));
        // Nobody copied the skipped file.
        QCOMPARE(last.bytesCopied, quint64(5000));
        QCOMPARE(last.entriesTotal, quint64(4));
        QCOMPARE(last.entriesDone, quint64(4));
        QVERIFY(!last.label.contains(u'\n'));
    }

    /// The first copy has its name on the desktop, and the second one waits for an answer.
    void progressTellsTheFirstNewName()
    {
        QVERIFY(put(from("a"), "new") && put(from("b"), "new") && put(at("b"), "old"));
        QVERIFY(putFolder(from("c")) && put(at("c"), "old"));
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        const auto told = [&progress] {
            return progress.constLast().at(0).value<FileTransferProgress>().firstNewName;
        };
        const quint64 id = copyHere({"b", "a", "c"});
        const quint64 first = question().question;
        QVERIFY(!progress.isEmpty());
        QCOMPARE(told(), QByteArray());
        (*m_actions)->answer(first, FileConflictAnswer::KeepBoth);
        const auto second = question();
        QCOMPARE(second.fileName, QByteArray("c"));
        QCOMPARE(told(), QByteArray("b 2"));
        (*m_actions)->answer(second.question, FileConflictAnswer::Skip);
        SUCCEEDS(id);
        QCOMPARE(told(), QByteArray("b 2"));
    }

    /// 10 signals in a second at most, but for the first and the last one.
    void progressIsJoined()
    {
        QVERIFY(putFolder(from("top")));
        for (int i = 0; i < 2000; ++i) {
            QVERIFY(put(from("top/" + QByteArray::number(i)), "x"));
        }
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        QElapsedTimer timer;
        timer.start();
        SUCCEEDS(copyHere({"top"}));
        const qint64 most = timer.elapsed() / 100 + 2;
        QVERIFY2(progress.size() <= most, qPrintable(QString::number(progress.size())));
    }

    void cancelRemovesTheIncompleteCopy_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<QByteArray>("path");
        QTest::newRow("before the count ends") << QByteArray("openat") << QByteArray("/source/top");
        QTest::newRow("in a file") << QByteArray("copy_file_range") << QByteArray();
        QTest::newRow("at the last call") << QByteArray("fchmod") << QByteArray(" top");
    }

    void cancelRemovesTheIncompleteCopy()
    {
        QFETCH(QByteArray, function);
        QFETCH(QByteArray, path);
        QVERIFY(putFolder(from("top/inner")) && put(from("top/inner/x"), QByteArray(3000000, 'x'))
                && put(from("b"), "b"));
        Gate gate;
        gate.hold(function, path);
        const quint64 id = copyHere({"top", "b"});
        const bool isReached = gate.isReached();
        (*m_actions)->cancel(id + 1); // another id does nothing
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::Canceled);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, from("top"));
        QCOMPARE(names(desktop()), List());
        QVERIFY(!(*m_actions)->canUndo());
        QCOMPARE(names(from()), (List{"b", "top"}));
        if (function == "copy_file_range") {
            QCOMPARE(gate.calls.load(), 1); // the file has two more parts
        }
    }

    void cancelBeforeTheStart()
    {
        QVERIFY(put(from("a"), "a"));
        Gate gate;
        gate.hold("mkdirat");
        // The copy waits behind this action.
        const quint64 folder = (*m_actions)->makeFolder(QStringLiteral("folder"));
        QSignalSpy progress(&**m_actions, &FileActions::transferProgress);
        const quint64 id = copyHere({"a"});
        const bool isReached = gate.isReached();
        const bool isEarly = hasStarted(progress);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached && !isEarly);
        SUCCEEDS(folder);
        QCOMPARE(m_actions->wait(id).error, FileActionError::Canceled);
        QCOMPARE(names(desktop()), List{"folder"});
    }

    void longCopyStopsNoOtherAction()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        Gate gate;
        gate.hold("ioctl");
        const quint64 id = copyHere({"a"});
        const bool isReached = gate.isReached();
        const FileActionError folder = m_actions->wait((*m_actions)->makeFolder(QStringLiteral("folder"))).error;
        const FileActionError other = m_actions->wait(copyHere({"b"})).error;
        const bool isRunning = !m_actions->hasEnded(id);
        gate.goOn.release();
        QVERIFY(isReached && isRunning);
        QCOMPARE(folder, FileActionError::NoError);
        QCOMPARE(other, FileActionError::NoError);
        SUCCEEDS(id);
        QCOMPARE(names(desktop()), (List{"a", "b", "folder"}));
    }

    void destructorRemovesTheIncompleteCopy()
    {
        QVERIFY(putFolder(from("top")) && put(from("top/x"), QByteArray(3000000, 'x')) && put(from("late"), "x"));
        QSemaphore started;
        std::atomic<bool> isEnding = false;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "copy_file_range") {
                isDone = true;
                started.release();
                FileCalls::waitUntilMainWaits(isEnding);
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0;
        });
        copyHere({"top", "late"});
        const bool isStarted = waitFor(started);
        m_questions.reset();
        isEnding = true;
        m_actions->end();
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY(isStarted);
        QCOMPARE(names(desktop()), List());
    }

    /// The disk hangs, as a dead network folder does.
    void destructorDoesNotHang()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "ioctl") {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        copyHere({"a"});
        copyHere({"b"});
        const bool isStarted = waitFor(started, 2);
        m_questions.reset();
        QElapsedTimer timer;
        timer.start();
        m_actions->end();
        const qint64 elapsed = timer.elapsed();
        goOn.release(2);
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY(isStarted);
        QVERIFY2(elapsed < 5000, qPrintable(QString::number(elapsed)));
        QCOMPARE(names(desktop()), List());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TransferTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_transfer.moc"
