// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// "Replace" that ends in the middle: where the old entry is then, what the undo tells,
// and that a complete copy with no original stays.

#include "replacetest.h"

#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>

#include <atomic>
#include <cstdio>
#include <functional>
#include <tuple>
#include <utility>

#include <sys/resource.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace ReplaceTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

bool tells(const FileActionFailure& failure, QLatin1String text)
{
    return failure.reason.contains(text);
}

/// The names that the user sees or does not see.
List hiddenNames(const QByteArray& folder)
{
    List hidden;
    for (const QByteArray& name : names(folder)) {
        if (isHidden(name)) {
            hidden.append(name);
        }
    }
    return hidden;
}

/// An `emptyTrash()` with an older list gives the old entry of a "Replace" a hidden name for a moment.
class HidingRace
{
public:
    ~HidingRace()
    {
        if (m_desk && m_id != 0) {
            // A check failed before `end()`. Both workers must be done before the semaphores go.
            (*m_desk)->cancel(m_id);
            (*m_desk)->cancel(m_emptied);
            releaseAll();
            std::ignore = end(*m_desk);
        }
        FileCalls::setHook({});
    }
    Q_DISABLE_COPY_MOVE(HidingRace)
    HidingRace() = default;

    /// `isMoment` is the call of the "Replace" that waits until the entry is hidden. `then` gives the
    /// `errno` value of that call. False when the removal does not begin.
    [[nodiscard]] bool begin(const Desk& desk, std::function<bool(const Call&)> isMoment,
                             std::function<int(HidingRace&)> then)
    {
        m_desk = &desk;
        if (!put(at("a"), "older")
            || desk.wait(desk->moveToTrash({"a"}, idsOf({"a"}))).error != FileActionError::NoError
            || !put(at("a"), "old") || !put(from("a"), "new")) {
            return false;
        }
        m_id = desk.start(false);
        const quint64 question = desk.conflict(m_id).question;
        FileCalls::setHook([this, isMoment = std::move(isMoment), then = std::move(then)](const Call& call) mutable {
            return onCall(call, isMoment, then);
        });
        m_emptied = desk.session().actions.startEmpty();
        const bool hasReached = waitFor(m_isReached);
        desk->answer(question, FileConflictAnswer::Replace);
        return hasReached;
    }

    /// For `then`: the removal goes on, and this waits for `waitForTheRemoval()`.
    void endTheRemoval()
    {
        m_isOver.release();
        m_hasEnded.acquire();
    }

    void waitForTheRemoval(const Desk& desk)
    {
        std::ignore = desk.wait(m_emptied);
        m_hasEnded.release();
    }

    [[nodiscard]] FileActionResult end(const Desk& desk)
    {
        FileActionResult result = desk.wait(m_id);
        m_wasHidden = m_step == 3;
        releaseAll();
        std::ignore = desk.wait(m_emptied);
        m_desk = nullptr;
        FileCalls::setHook({});
        return result;
    }

    [[nodiscard]] bool wasHidden() const
    {
        return m_wasHidden;
    }

private:
    void releaseAll()
    {
        m_isThere.release();
        m_isHidden.release();
        m_isOver.release();
        m_hasEnded.release();
    }

    /// Both threads come here, but each one only waits for the other.
    int onCall(const Call& call, std::function<bool(const Call&)>& isMoment,
               const std::function<int(HidingRace&)>& then)
    {
        const bool isInTrash = call.folder == trash() + "/files";
        if (m_step == 0 && call.function == "renameat2" && isInTrash && call.from == "a") {
            m_step = 1;
            ::unlink(trashed("a").constData());
            ::unlink(QByteArray(trash() + "/info/a.trashinfo").constData());
            m_isReached.release();
            m_isThere.acquire();
        } else if (m_step == 1 && isMoment(call)) {
            m_step = 2;
            m_isThere.release();
            m_isHidden.acquire();
            return then(*this);
        } else if (m_step == 2 && call.function == "statx" && isInTrash && isHidden(call.from)) {
            m_step = 3;
            m_isHidden.release();
            m_isOver.acquire();
        }
        return 0;
    }

    const Desk* m_desk = nullptr; ///< Until `end()`.
    quint64 m_id = 0;
    quint64 m_emptied = 0;
    QSemaphore m_isReached;
    QSemaphore m_isThere;
    QSemaphore m_isHidden;
    QSemaphore m_isOver;
    QSemaphore m_hasEnded;
    std::atomic<int> m_step = 0;
    bool m_wasHidden = false;
};

/// The program ends at the call that gives the new entry its name, as with a crash.
int runChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    const FileTestGuard guard;
    setGuard(&guard);
    guard.checkEnvironment();
    const QByteArray in = mode.endsWith("folder") ? "/in/x" : "";
    if (!putFolder(from()) || (!in.isEmpty() && (!putFolder(at("a/in")) || !putFolder(from("a/in"))))
        || !put(at("a") + in, "old") || !put(from("a") + in, "new")) {
        return 2;
    }
    std::printf("%s\n%s\n%s\n", desktop().constData(), trash().constData(), from().constData());
    std::fflush(stdout);
    QCoreApplication app(argc, argv);
    FileCalls::setHook([](const Call& call) {
        if (givesTheName(call)) {
            ::_exit(0);
        }
        return 0;
    });
    FileActions actions;
    actions.setFolder(guard.desktop());
    QObject::connect(&actions, &FileActions::conflict, &app, [&actions](const FileConflict& asked) {
        actions.answer(asked.question, FileConflictAnswer::Replace);
    });
    mode.startsWith("move") ? actions.moveHere({from("a")}) : actions.copyHere({from("a")});
    QTest::qWait(kTimeoutMs);
    return 3;
}

} // namespace

class ReplaceBackTest : public QObject
{
    Q_OBJECT

    Desk m_desk;

    static void bothWays()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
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

    // ── The old one stays in the trash ─────────────────────────────────────

    void oldEntryThatCannotComeBackIsTold_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("why");
        for (const bool isMove : {false, true}) {
            for (const char* const why : {"taken", "fault", "no look"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", why) << isMove << QByteArray(why);
            }
        }
    }

    /// The new entry could not get the name, and the old one could not come back.
    void oldEntryThatCannotComeBackIsTold()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, why);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([why, isTold = false](const Call& call) mutable {
            if (givesTheName(call)) {
                isTold = true;
                if (why == "taken") {
                    put(at("a"), "precious");
                    return 0;
                }
                return EIO;
            }
            const bool isLook = call.folder.startsWith(trash()) && call.from == "a" && call.function == "statx";
            return bringsBack(call) || (isTold && isLook && why == "no look") ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        QCOMPARE(result.error, why == "taken" ? FileActionError::Exists : FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.replacedAt, trashed("a"));
        QCOMPARE(failure.replacedState, why == "no look" ? ReplacedState::CanBeInTrash : ReplacedState::InTrash);
        QCOMPARE(failure.outcome, FileOutcome::Unchanged);
        QVERIFY2(tells(failure, QLatin1String(why == "no look" ? "can be in the trash as " : "stays in the trash as "))
                     && tells(failure, QLatin1String("Trash/files/a\"")),
                 qPrintable(failure.reason));
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(entriesWithNoInfo(trash()), List());
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), why == "taken" ? List{"a"} : List());
        QVERIFY(why != "taken" || content(at("a")) == "precious");
        QVERIFY(!m_desk->canUndo());
    }

    void newNameThatNobodyCanSee_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isDone");
        QTest::addColumn<bool>("isHiddenSeen");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, not done", isMove ? "move" : "copy") << isMove << false << true;
            QTest::addRow("%s, done", isMove ? "move" : "copy") << isMove << true << true;
        }
        QTest::newRow("copy, not done, no look at the hidden name") << false << false << false;
    }

    /// The disk reports an error when the new entry gets the name, and refuses each look at the
    /// name after that. The way back of the old entry shows if the new one has the name.
    void newNameThatNobodyCanSee()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isDone);
        QFETCH(bool, isHiddenSeen);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        bool isTried = false;
        bool isFirst = false;
        bool isBack = false;
        FileCalls::setHook([&](const Call& call) {
            if (givesTheName(call)) {
                isFirst = isDone && !isTried;
                isTried = true;
                return isDone ? 0 : EIO;
            }
            isBack = isBack || bringsBack(call);
            const bool isLook = call.function == "statx" && call.from == "a" && !call.folder.startsWith(trash());
            const bool isHiddenLook = call.function == "statx" && isHidden(call.from) && !isHiddenSeen && !isBack;
            return isTried && (isLook || isHiddenLook) ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call&) {
            return std::exchange(isFirst, false) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QVERIFY(isTried);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(content(at("a")), QByteArray(isDone ? "new" : "old"));
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray(isDone && isMove ? "(no file)" : "new"));
        QCOMPARE(failure.newName, isDone ? QByteArray("a") : QByteArray());
        QCOMPARE(failure.replacedAt, isDone ? trashed("a") : QByteArray());
        QCOMPARE(failure.replacedState, isDone ? ReplacedState::InTrash : ReplacedState::NotTold);
        QCOMPARE(content(trashed("a")), QByteArray(isDone ? "old" : "(no file)"));
        if (isDone) {
            QVERIFY(failure.outcome != FileOutcome::Unchanged);
            return;
        }
        QVERIFY2(!tells(failure, QLatin1String("can be in the new folder")), qPrintable(failure.reason));
    }

    /// The disk says that the name is taken, but no look tells which entry has it. It can be the new
    /// one, so the old one does not go for it.
    void takenNameThatNobodyCanSee()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        const quint64 id = m_desk.start(true);
        const quint64 question = m_desk.conflict(id).question;
        FileCalls::setHook([isTried = false](const Call& call) mutable {
            isTried = isTried || (call.function == "renameat2" && call.folder == from() && call.from == "a");
            const bool isLook = call.function == "statx" && call.from == "a" && !call.folder.startsWith(trash());
            return isTried && isLook ? EIO : 0;
        });
        m_desk->answer(question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk.wait(id);
        FileCalls::setHook({});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QVERIFY(result.failures[0].canOriginalBeThere);
        QCOMPARE(result.failures[0].replacedState, ReplacedState::NotTold);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(trash() + "/files"), List());
    }

    void lookThatFailsAfterTheOldWent_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isStuck");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, goes back", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, cannot go back", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// Only a missing entry tells that the trash was emptied.
    void lookThatFailsAfterTheOldWent()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isStuck);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isStuck, hasGone = false](const Call& call) mutable {
            hasGone = hasGone || takesTheOld(call);
            const bool isLook =
                hasGone && call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
            return isLook || (isStuck && bringsBack(call)) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QVERIFY2(!result.reason.contains(QLatin1String("another program")), qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, isStuck ? trashed("a") : QByteArray());
        QCOMPARE(result.failures[0].replacedState, isStuck ? ReplacedState::CanBeInTrash : ReplacedState::NotTold);
        QCOMPARE(result.reason.contains(QLatin1String("can be in the trash as ")), isStuck);
        QCOMPARE(content(isStuck ? trashed("a") : at("a")), QByteArray("old"));
        QCOMPARE(names(desktop()), isStuck ? List() : List{"a"});
        QCOMPARE(content(from("a")), QByteArray("new"));
        QVERIFY(!m_desk->canUndo());
    }

    void otherFileThatCannotGoBackIsTold_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("look");
        for (const bool isMove : {false, true}) {
            for (const char* const look : {"finds it", "fails after it", "fails before it"}) {
                QTest::addRow("%s, the look %s", isMove ? "move" : "copy", look) << isMove << QByteArray(look);
            }
        }
    }

    /// Another program puts its file at the name just before the move to the trash, and
    /// then one more. The first one is in the trash, and the user learns it.
    void otherFileThatCannotGoBackIsTold()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, look);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([look, hasGone = false, isStuck = false, looks = 0](const Call& call) mutable {
            if (takesTheOld(call)) {
                hasGone = true;
                putAnother(at("a"), "precious");
            } else if (bringsBack(call)) {
                isStuck = true;
                put(at("a"), "also precious");
            }
            const bool isLook =
                hasGone && call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
            looks += isLook ? 1 : 0;
            return isLook && ((look == "fails after it" && isStuck) || (look == "fails before it" && looks == 1)) ? EIO
                                                                                                                  : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        QCOMPARE(result.error, look == "fails before it" ? FileActionError::OtherError : FileActionError::ChangedSince);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        // That is only for the old one.
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::NotTold);
        const QLatin1String text(look == "fails after it" ? "It can be in the trash as "
                                                          : "The new one is in the trash as ");
        QVERIFY2(tells(result.failures[0], text), qPrintable(result.reason));
        QCOMPARE(content(trashed("a")), QByteArray("precious"));
        // With no look, nothing tries to go back over the name.
        QCOMPARE(content(at("a")), QByteArray(look == "fails before it" ? "(no file)" : "also precious"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    void changedOldEntryThatCannotGoBack_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isBack");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, in the trash", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, at its name", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// A program wrote into the old entry just before it went. The disk reports an error for the way
    /// back, and no look into the trash works after it.
    void changedOldEntryThatCannotGoBack()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isBack);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isBack, isStuck = false](const Call& call) mutable {
            if (takesTheOld(call)) {
                put(at("a"), "old, and more");
            } else if (bringsBack(call)) {
                isStuck = true;
                return isBack ? 0 : EIO;
            }
            return isStuck && call.function == "statx" && call.from == "a" && call.folder == trash() + "/files" ? EIO
                                                                                                                : 0;
        });
        FileCalls::setRenameFault([](const Call& call) {
            return bringsBack(call) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        ENDS(result, ChangedSince);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        // The path is told only when it can lead to the old one.
        QCOMPARE(result.failures[0].replacedAt, isBack ? QByteArray() : trashed("a"));
        QCOMPARE(result.failures[0].replacedState, isBack ? ReplacedState::NotTold : ReplacedState::CanBeInTrash);
        QCOMPARE(content(isBack ? at("a") : trashed("a")), QByteArray("old, and more"));
        QCOMPARE(content(isBack ? trashed("a") : at("a")), QByteArray("(no file)"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    void otherFileThatIsGoneHasNoPath_data()
    {
        bothWays();
    }

    /// The user empties the trash before the file of the other program can go back.
    void otherFileThatIsGoneHasNoPath()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                putAnother(at("a"), "precious");
            } else if (bringsBack(call)) {
                emptyTheTrash();
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        // An emptyTrash() of another process can hide a file for a moment, so nobody knows that it is gone.
        ENDS(result, ChangedSince);
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::NotTold);
        QVERIFY2(tells(result.failures[0], QLatin1String("It can be in the trash as ")), qPrintable(result.reason));
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), List());
    }

    void oldEntryThatDidNotGoHasNoPath_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isOther");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, at its name", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, other file in the trash", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The disk does not tell if the old entry went. But the look finds it at its name, or finds
    /// another file at the name in the trash.
    void oldEntryThatDidNotGoHasNoPath()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isOther);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isOther, hasTried = false](const Call& call) mutable {
            if (takesTheOld(call)) {
                hasTried = true;
                if (isOther) {
                    put(trashed("a"), "other");
                    ::unlink(at("a").constData());
                    return EEXIST;
                }
                return EIO;
            }
            const bool isLook = call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
            return hasTried && isLook && !isOther ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::NotTold);
        QCOMPARE(content(at("a")), QByteArray(isOther ? "(no file)" : "old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }

    void oldEntryThatIsHiddenForAMoment_data()
    {
        QTest::addColumn<bool>("isFault");
        QTest::newRow("done") << false;
        QTest::newRow("fault") << true;
    }

    void oldEntryThatIsHiddenForAMoment()
    {
        QFETCH(bool, isFault);
        HidingRace race;
        QVERIFY(race.begin(m_desk, givesTheName, [isFault](HidingRace&) {
            return isFault ? EIO : 0;
        }));
        const FileActionResult result = race.end(m_desk);
        QVERIFY(race.wasHidden());
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        if (isFault) {
            ENDS(result, OtherError);
            QCOMPARE(result.failures[0].replacedAt, trashed("a"));
            QCOMPARE(result.failures[0].replacedState, ReplacedState::CanBeInTrash);
            QVERIFY2(tells(result.failures[0], QLatin1String("It can be in the trash as ")), qPrintable(result.reason));
            return;
        }
        ENDS(result, NoError);
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("old"));
    }

    /// While the old entry has a hidden name, another program puts its file at the name in the trash.
    /// The new one does not get its name, and the path would lead to that file.
    void otherFileWhileTheOldIsHidden()
    {
        HidingRace race;
        QVERIFY(race.begin(m_desk, givesTheName, [](HidingRace&) {
            putAnother(trashed("a"), "of a third program");
            return EIO;
        }));
        const FileActionResult result = race.end(m_desk);
        QVERIFY(race.wasHidden());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QVERIFY2(tells(result.failures[0], QLatin1String("not at its name in the trash just now")),
                 qPrintable(result.reason));
        QCOMPARE(content(trashed("a")), QByteArray("of a third program"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        const List hidden = hiddenNames(trash() + "/files");
        QCOMPARE(hidden.size(), 1);
        QCOMPARE(content(trash() + "/files/" + hidden[0]), QByteArray("old"));
    }

    /// The same, but the removal ends first, so the old entry keeps its hidden name. Then the other
    /// file goes, and nothing is at the name.
    void oldEntryThatStaysHidden()
    {
        HidingRace race;
        QVERIFY(race.begin(m_desk, givesTheName, [](HidingRace& race) {
            putAnother(trashed("a"), "of a third program");
            race.endTheRemoval();
            clear(trashed("a"));
            return EIO;
        }));
        race.waitForTheRemoval(m_desk);
        const FileActionResult result = race.end(m_desk);
        QVERIFY(race.wasHidden());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::CanBeInTrash);
        QVERIFY2(!tells(result.failures[0], QLatin1String("not in the trash any more")), qPrintable(result.reason));
        const List hidden = hiddenNames(trash() + "/files");
        QCOMPARE(hidden.size(), 1);
        QCOMPARE(content(trash() + "/files/" + hidden[0]), QByteArray("old"));
    }

    /// The old entry has a hidden name just after it went, and the file of another program is at its
    /// place. That file goes to the desktop, but the old one did not come back.
    void otherFileComesBackForAHiddenOne()
    {
        HidingRace race;
        const auto looksAfterIt = [hasGone = false](const Call& call) mutable {
            hasGone = hasGone || takesTheOld(call);
            return hasGone && call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
        };
        QVERIFY(race.begin(m_desk, looksAfterIt, [](HidingRace&) {
            putAnother(trashed("a"), "of a third program");
            return 0;
        }));
        const FileActionResult result = race.end(m_desk);
        QVERIFY(race.wasHidden());
        ENDS(result, ChangedSince);
        // A new question would hide that the old one is not at its name.
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QVERIFY2(tells(result.failures[0], QLatin1String("It can be in the trash as ")), qPrintable(result.reason));
        QCOMPARE(content(at("a")), QByteArray("of a third program"));
        QCOMPARE(content(from("a")), QByteArray("new"));
        // It has its name again, and its info file is still there.
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QVERIFY(exists(trash() + "/info/a.trashinfo"));
    }

    void trashThatIsEmptiedInTheMiddle_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFault");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, done", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, fault", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The old entry is gone then, so no undo can bring it back, and no path tells it.
    void trashThatIsEmptiedInTheMiddle()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFault);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isFault](const Call& call) {
            if (givesTheName(call)) {
                emptyTheTrash();
                return isFault ? EIO : 0;
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        QVERIFY(!m_desk->canUndo());
        QCOMPARE(content(isFault ? from("a") : at("a")), QByteArray("new"));
        if (!isFault) {
            ENDS(result, NoError);
            return;
        }
        ENDS(result, OtherError);
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(result.failures[0].replacedState, ReplacedState::NotInTrash);
        QVERIFY2(!result.reason.contains(QLatin1String("Trash/files")), qPrintable(result.reason));
        // The reason tells it one time.
        QVERIFY2(result.reason.count(QLatin1String("is not in the trash any more")) == 1, qPrintable(result.reason));
    }

    /// Another program takes the hidden name of the complete copy, and the source changed. The old
    /// one cannot come back.
    void copyThatAnotherProgramTookTellsWhereTheOldIs()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        QByteArray hidden;
        FileCalls::setHook([&hidden](const Call& call) {
            if (takesTheOld(call)) {
                for (const QByteArray& name : names(desktop())) {
                    if (isHidden(name) && content(at(name)) == "new") {
                        hidden = name;
                        putAnother(at(name), "precious");
                        putAnother(from("a"), "newer");
                    }
                }
            }
            return bringsBack(call) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(false));
        QVERIFY(!hidden.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, ReplacedState::InTrash);
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        // The rename took the file of the other program, and nothing removes that one.
        QCOMPARE(content(at("a")), QByteArray("precious"));
        QCOMPARE(content(from("a")), QByteArray("newer"));
    }

    /// Another program saves the source just before the rename, so its file goes back.
    void otherSourceGoesBackAndIsTold()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && givesTheName(call)) {
                isDone = true;
                putAnother(from("a"), "precious");
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        ENDS(result, ChangedSince);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("precious"));
        QCOMPARE(names(trash() + "/files"), List());
        QVERIFY2(result.reason.contains(QLatin1String("in the old folder now, with the name \"a\"")),
                 qPrintable(result.reason));
    }

    // ── A move to another disk ─────────────────────────────────────────────

    void sourceThatStaysCanBeUndone()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "renameat2" && call.to == "a" && call.folder == desktop()) {
                isDone = true;
                putAnother(from("a"), "newer");
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(result.failures[0].replacedAt, QByteArray());
        QCOMPARE(content(at("a")), QByteArray("new"));
        QVERIFY(m_desk->canUndo());
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("newer"));
        QCOMPARE(names(desktop()), List{"a"});
    }

    void sourceThatIsPartlyGoneTellsWhereTheOldIs_data()
    {
        QTest::addColumn<bool>("isSeen");
        QTest::newRow("look") << true;
        QTest::newRow("look fails") << false;
    }

    void sourceThatIsPartlyGoneTellsWhereTheOldIs()
    {
        QFETCH(bool, isSeen);
        QVERIFY(put(at("a"), "old") && putFolder(from("a")) && put(from("a/x"), "x") && put(from("a/y"), "y"));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([isSeen, count = 0](const Call& call) mutable {
            const bool isIt = call.function == "unlinkat" && call.folder == from("a") && ++count == 2;
            const bool isLook = call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
            return isIt || (isLook && count > 1 && !isSeen) ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        FileCalls::setHook({});
        ENDS(result, SourceKept);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalPartial);
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, isSeen ? ReplacedState::InTrash : ReplacedState::CanBeInTrash);
        QVERIFY(result.reason.contains(QString::fromUtf8(trashed("a"))));
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QVERIFY(!m_desk->canUndo());
    }

    /// Another program takes the new entry away before the source goes.
    void newEntryThatIsGoneGivesOneFailure()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setDisks({{from(), 77, false}});
        FileCalls::setHook([isDone = false](const Call&) mutable {
            if (!isDone && content(at("a")) == "new") {
                isDone = true;
                clear(at("a"));
            }
            return 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(true));
        ENDS(result, SourceKept);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QCOMPARE(result.failures[0].replacedAt, trashed("a"));
        QCOMPARE(result.failures[0].replacedState, ReplacedState::InTrash);
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(content(trashed("a")), QByteArray("old"));
    }

    // ── A complete copy ────────────────────────────────────────────────────

    void completeCopyWithNoOriginalStays_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("step");
        QTest::addColumn<QByteArray>("source");
        for (const bool isMove : {false, true}) {
            for (const char* const step : {"old is back", "old is in the trash", "old is gone", "name is taken",
                                           "name is taken, old is gone", "old changed"}) {
                for (const char* const source : {"same", "gone", "changed"}) {
                    QTest::addRow("%s, %s, source %s", isMove ? "move" : "copy", step, source)
                        << isMove << QByteArray(step) << QByteArray(source);
                }
            }
        }
    }

    /// The new entry did not replace the old one. Its copy goes only when the source has
    /// the same content. The place of the old entry does not count.
    void completeCopyWithNoOriginalStays()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, step);
        QFETCH(QByteArray, source);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        if (isMove) {
            FileCalls::setDisks({{from(), 77, false}});
        }
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (bringsBack(call) && step == "old is in the trash") {
                return EIO;
            }
            const bool isQuestion = step == "old changed";
            if (isDone || !(isQuestion ? takesTheOld(call) : givesTheName(call))) {
                return 0;
            }
            isDone = true;
            if (source == "gone") {
                clear(from("a"));
            } else if (source == "changed") {
                putAnother(from("a"), "newer");
            }
            if (step.endsWith("old is gone")) {
                emptyTheTrash();
            }
            if (isQuestion || step.startsWith("name is taken")) {
                putAnother(at("a"), "precious");
                return 0;
            }
            return EIO;
        });
        const quint64 id = m_desk.replace(isMove);
        const bool isCopyGone = source == "same";
        if (isCopyGone && step == "old changed") {
            QVERIFY(m_desk.conflict(id).question != 0);
            m_desk->cancel(id);
        }
        const FileActionResult result = m_desk.wait(id);
        FileCalls::setHook({});
        QVERIFY(m_desk.session().conflicts.isEmpty());
        QCOMPARE(hiddenNames(desktop()), List());
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        const bool isInTrash = step == "old is in the trash" || step == "name is taken";
        const bool isPrecious = step.startsWith("name is taken") || step == "old changed";
        const bool isFree = step == "old is in the trash" || step == "old is gone";
        QCOMPARE(failure.replacedAt, isInTrash ? trashed("a") : QByteArray());
        QCOMPARE(failure.replacedState,
                 isInTrash                          ? ReplacedState::InTrash
                     : step.endsWith("old is gone") ? ReplacedState::NotInTrash
                                                    : ReplacedState::NotTold);
        QVERIFY(!isInTrash || content(trashed("a")) == "old");
        QVERIFY(!isPrecious || content(at("a")) == "precious");
        QVERIFY(step != "old is back" || content(at("a")) == "old");
        if (isCopyGone) {
            QCOMPARE(result.fileNames, List());
            QCOMPARE(names(desktop()), isFree ? List() : List{"a"});
            QCOMPARE(content(from("a")), QByteArray("new"));
            QCOMPARE(failure.newName, QByteArray());
            return;
        }
        const QByteArray name = isFree ? "a" : "a 2";
        QCOMPARE(result.fileNames, List{name});
        QCOMPARE(failure.newName, name);
        QCOMPARE(content(at(name)), QByteArray("new"));
        QCOMPARE(failure.outcome, source == "gone" ? FileOutcome::OriginalGone : FileOutcome::BothStay);
        QVERIFY(!isMove || failure.error == FileActionError::SourceKept);
        QVERIFY2(tells(failure, QLatin1String("is copied, but the old one is gone, changed")),
                 qPrintable(failure.reason));
        QVERIFY2(!isInTrash || tells(failure, QLatin1String("stays in the trash as ")), qPrintable(failure.reason));
    }

    void hiddenCopyWithNoOriginalStays_data()
    {
        bothWays();
    }

    /// The old entry changed, so the question would come again. But the source is gone, and the
    /// disk refuses each name for the complete copy. The user learns where it is.
    void hiddenCopyWithNoOriginalStays()
    {
        QFETCH(bool, isMove);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        if (isMove) {
            FileCalls::setDisks({{from(), 77, false}});
        }
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && takesTheOld(call)) {
                isDone = true;
                clear(from("a"));
                putAnother(at("a"), "precious");
            }
            const bool isName = call.function == "renameat2" && isHidden(call.from) && !isHidden(call.to);
            return isName && call.folder == desktop() ? EIO : 0;
        });
        const FileActionResult result = m_desk.wait(m_desk.replace(isMove));
        FileCalls::setHook({});
        QVERIFY(m_desk.session().conflicts.isEmpty());
        ENDS(result, ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QCOMPARE(hiddenNames(desktop()).size(), 1);
        QCOMPARE(result.failures[0].hiddenNames, hiddenNames(desktop()));
        QCOMPARE(content(at(hiddenNames(desktop())[0])), QByteArray("new"));
        QCOMPARE(content(at("a")), QByteArray("precious"));
    }

    // ── The program ends ───────────────────────────────────────────────────

    void endBetweenTheTwoSteps_data()
    {
        QTest::addColumn<QByteArray>("mode");
        for (const char* const mode : {"copy file", "copy folder", "move file", "move folder"}) {
            QTest::newRow(mode) << QByteArray(mode);
        }
    }

    /// No entry has the name then, and both are complete.
    void endBetweenTheTwoSteps()
    {
        QFETCH(QByteArray, mode);
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EXIT_MODE"), QString::fromLatin1(mode));
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(child.waitForFinished(2 * kTimeoutMs));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
        const List folders = child.readAllStandardOutput().trimmed().split('\n');
        QCOMPARE(folders.size(), 3);
        for (const QByteArray& folder : folders) {
            QVERIFY(s_guard->contains(QFile::decodeName(folder)));
        }
        const QByteArray in = mode.endsWith("folder") ? "/in/x" : "";
        QCOMPARE(names(folders[1] + "/files"), List{"a"});
        QCOMPARE(content(folders[1] + "/files/a" + in), QByteArray("old"));
        QCOMPARE(names(folders[1] + "/info"), List{"a.trashinfo"});
        QVERIFY(content(folders[1] + "/info/a.trashinfo").contains(QByteArray("Path=" + folders[0] + "/a\n")));
        QCOMPARE(content(folders[2] + "/a" + in), QByteArray("new"));
        const List left = names(folders[0]);
        if (mode.startsWith("move")) {
            QCOMPARE(left, List());
            return;
        }
        QCOMPARE(left.size(), 1);
        QVERIFY(isHidden(left[0]));
        QCOMPARE(content(folders[0] + '/' + left[0] + in), QByteArray("new"));
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void firstPartOfTheUndoFails_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isEmptied");
        QTest::addColumn<bool>("isSeen");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, trash", isMove ? "move" : "copy") << isMove << false << true;
            QTest::addRow("%s, look fails", isMove ? "move" : "copy") << isMove << false << false;
            QTest::addRow("%s, emptied trash", isMove ? "move" : "copy") << isMove << true << false;
        }
    }

    /// The old entry comes back only when the name is free.
    void firstPartOfTheUndoFails()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isEmptied);
        QFETCH(bool, isSeen);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        QVERIFY(putAnother(at("a"), "precious"));
        if (isEmptied) {
            emptyTheTrash();
        }
        FileCalls::setHook([isFault = !isEmptied && !isSeen](const Call& call) {
            return isFault && call.function == "statx" && call.folder == trash() + "/files" ? EIO : 0;
        });
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        QCOMPARE(undone.error, isSeen ? FileActionError::ChangedSince : FileActionError::NotInTrash);
        QCOMPARE(undone.failures.size(), 1);
        const FileActionFailure& failure = undone.failures[0];
        QCOMPARE(failure.replacedAt, isEmptied ? QByteArray() : trashed("a"));
        QCOMPARE(failure.replacedState,
                 isEmptied    ? ReplacedState::NotInTrash
                     : isSeen ? ReplacedState::InTrash
                              : ReplacedState::CanBeInTrash);
        QVERIFY2(tells(failure,
                       QLatin1String(isEmptied    ? "is not in the trash any more"
                                         : isSeen ? "stays in the trash as "
                                                  : "can be in the trash as ")),
                 qPrintable(failure.reason));
        QCOMPARE(content(at("a")), QByteArray("precious"));
        QVERIFY(isEmptied || content(trashed("a")) == "old");
        QVERIFY(!m_desk->canUndo());
    }

    void secondPartOfTheUndoFails_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<QByteArray>("why");
        for (const bool isMove : {false, true}) {
            for (const char* const why : {"taken", "fault", "no trash to open"}) {
                QTest::addRow("%s, %s", isMove ? "move" : "copy", why) << isMove << QByteArray(why);
            }
        }
    }

    /// The new entry is back, and the old one is not.
    void secondPartOfTheUndoFails()
    {
        QFETCH(bool, isMove);
        QFETCH(QByteArray, why);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        FileCalls::setHook([=](const Call& call) {
            if (bringsBack(call) && why == "taken") {
                put(at("a"), "precious");
            }
            const bool isOpen = call.function != "renameat2" && call.from != "a 2" && !exists(at("a"))
                && (call.from == "Trash" || call.from == "files" || call.folder.startsWith(trash())
                    || call.from.startsWith(trash()));
            return (why == "fault" && bringsBack(call)) || (why == "no trash to open" && isOpen) ? EIO : 0;
        });
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        QCOMPARE(undone.error, why == "taken" ? FileActionError::Exists : FileActionError::OtherError);
        QCOMPARE(undone.failures.size(), 1);
        const FileActionFailure& failure = undone.failures[0];
        QCOMPARE(failure.replacedAt, trashed("a"));
        QCOMPARE(failure.replacedState,
                 why == "no trash to open" ? ReplacedState::CanBeInTrash : ReplacedState::InTrash);
        QVERIFY(!failure.isInTrash); // that value is about the new entry
        QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        const QLatin1String text(why == "no trash to open" ? "can be in the trash as " : "stays in the trash as ");
        QVERIFY2(tells(failure, text), qPrintable(failure.reason));
        QCOMPARE(failure.newName, isMove ? QByteArray("a") : QByteArray());
        QCOMPARE(failure.oldFolder, isMove ? from() : QByteArray());
        QCOMPARE(failure.oldName, failure.newName);
        QCOMPARE(undone.fileNames, List{"a"});
        QCOMPARE(content(trashed("a")), QByteArray("old"));
        QCOMPARE(content(isMove ? from("a") : trashed("a 2")), QByteArray("new"));
        QCOMPARE(names(desktop()), why == "taken" ? List{"a"} : List());
    }

    void undoTellsThatTheOldIsGone_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isOther");
        for (const bool isMove : {false, true}) {
            QTest::addRow("%s, no file", isMove ? "move" : "copy") << isMove << false;
            QTest::addRow("%s, other file at its name", isMove ? "move" : "copy") << isMove << true;
        }
    }

    /// The old entry goes between the look of the undo and the way back.
    void undoTellsThatTheOldIsGone()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isOther);
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        ENDS(m_desk.wait(m_desk.replace(isMove)), NoError);
        FileCalls::setHook([isOther](const Call& call) {
            if (takesTheOld(call)) {
                clear(trashed("a"));
                if (isOther) {
                    putAnother(trashed("a"), "other");
                }
            }
            return 0;
        });
        const FileActionResult undone = m_desk.wait(m_desk->undo());
        FileCalls::setHook({});
        ENDS(undone, NotInTrash);
        QCOMPARE(undone.fileNames, List{"a"});
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedAt, QByteArray());
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::NotInTrash);
        QCOMPARE(undone.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(content(from("a")), QByteArray("new"));
        QCOMPARE(names(desktop()), List());
    }

    /// The next undo can bring the old one back, so no path tells it as left.
    void canceledUndoCanGoOn()
    {
        QVERIFY(put(at("a"), "old") && put(from("a"), "new"));
        FileCalls::setDisks({{from(), 77, false}});
        ENDS(m_desk.wait(m_desk.replace(true)), NoError);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "copy_file_range" || call.function == "ioctl" || call.function == "write";
        });
        const quint64 id = m_desk->undo();
        const bool isReached = waitFor(gate.reached);
        m_desk->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult undone = m_desk.wait(id);
        ENDS(undone, Canceled);
        QCOMPARE(undone.failures.size(), 1);
        QCOMPARE(undone.failures[0].replacedAt, QByteArray());
        QCOMPARE(undone.failures[0].replacedState, ReplacedState::NotTold);
        QVERIFY(m_desk->canUndo());
        QCOMPARE(content(at("a")), QByteArray("new"));
        ENDS(m_desk.wait(m_desk->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("old"));
        QCOMPARE(content(from("a")), QByteArray("new"));
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EXIT_MODE"); !mode.isEmpty()) {
        return runChild(mode, argc, argv);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    ReplaceBackTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_replaceback.moc"
