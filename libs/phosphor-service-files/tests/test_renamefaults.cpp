// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A disk that stops a rename between the two names, or does it and then refuses the look at the
// new name. Each hidden name that stays must be told, and no file is lost.

#include "transfertest.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <memory>
#include <utility>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

QByteArray info(const QByteArray& name)
{
    return trash() + "/info/" + name + ".trashinfo";
}

/// Every place that the actions of this test use.
List allNames()
{
    return names(desktop()) + names(from()) + names(trash() + "/files") + names(trash() + "/info");
}

bool tells(const FileActionResult& result, const QByteArray& name)
{
    bool isTold = result.reason.contains(QString::fromUtf8(name)) || result.hiddenNames.contains(name);
    for (const FileActionFailure& failure : result.failures) {
        isTold = isTold || failure.hiddenNames.contains(name) || failure.reason.contains(QString::fromUtf8(name));
    }
    return isTold;
}

/// What the result says for sure is there.
bool isTrue(const FileActionResult& result)
{
    const List now = allNames();
    static const QRegularExpression sure(QStringLiteral("It has the name \"([^\"]+)\" now"));
    const auto match = sure.match(result.reason);
    return !match.hasMatch() || now.contains(match.captured(1).toUtf8());
}

/// A failure must not say that there is no new one when it is there.
bool tellsTheNewOne(const FileActionResult& result, const QByteArray& name)
{
    return result.failures.isEmpty()
        || (result.failures[0].outcome != FileOutcome::Unchanged && result.failures[0].newName == name);
}

bool hasText()
{
    return content(at("a")) == "text" || content(at("A")) == "text" || content(at("b")) == "text"
        || content(from("a")) == "text" || content(trashed("a")) == "text";
}

} // namespace

class RenameFaultsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult wait(quint64 id) const
    {
        return m_actions->actions.wait(id);
    }

    /// Starts the action on the entry "a".
    quint64 start(const QByteArray& way) const
    {
        FileActions& actions = *m_actions->actions;
        if (way == "rename" || way == "change of case") {
            return actions.rename("a", idOf("a"), way == "rename" ? QStringLiteral("b") : QStringLiteral("A"));
        }
        return way == "folder" ? actions.makeFolder(QStringLiteral("n"))
            : way == "link"    ? actions.makeLink("a", QStringLiteral("n"))
            : way == "copy"    ? actions.copyHere(pathsOf({"a"}))
            : way == "trash"   ? actions.moveToTrash({"a"}, idsOf({"a"}))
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

    void hiddenNameIsTold_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<int>("error");
        for (const char* const how : {"no look", "never a look", "both names"}) {
            for (const int error : {EIO, EEXIST, ENOENT, EINVAL}) {
                for (const char* const way :
                     {"rename", "change of case", "folder", "link", "copy", "move", "other disk", "trash"}) {
                    QTest::addRow("%s, %s, %d", way, how, error)
                        << QByteArray(way) << false << QByteArray(how) << error;
                    QTest::addRow("undo: %s, %s, %d", way, how, error)
                        << QByteArray(way) << true << QByteArray(how) << error;
                }
                QTest::addRow("empty the trash, %s, %d", how, error)
                    << QByteArray("empty") << false << QByteArray(how) << error;
            }
        }
    }

    /// Each rename of an action in turn.
    void hiddenNameIsTold()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isUndo);
        QFETCH(QByteArray, how);
        QFETCH(int, error);
        const bool hasBoth = how == "both names";
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            cleanup();
            init();
            const bool isOutside = way == "copy" || way == "move" || way == "other disk";
            QVERIFY(put(isOutside ? from("a") : at("a"), "text"));
            FileCalls::setIgnoresCase(way == "change of case");
            if (way == "other disk") {
                FileCalls::setDisks({{from(), 77, false}});
            } else if (way == "empty") {
                ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
            }
            int count = 0;
            QByteArray unseen;
            const auto setFaults = [&] {
                FileCalls::setHook([&](const Call& call) {
                    if (call.function == "statx" && !unseen.isEmpty() && call.from == unseen) {
                        unseen = how == "no look" ? QByteArray() : unseen;
                        return EIO;
                    }
                    // Only a rename in one folder. A folder can have only one name.
                    const bool isInside = isHidden(call.from) || isHidden(call.to);
                    const bool isHalf = hasBoth && call.function == "renameat2" && isInside && ++count == number
                        && ::link(QByteArray(call.folder + '/' + call.from).constData(),
                                  QByteArray(call.folder + '/' + call.to).constData())
                            == 0;
                    return isHalf ? error : 0;
                });
                FileCalls::setRenameFault([&](const Call& call) {
                    if (hasBoth || ++count != number) {
                        return 0;
                    }
                    unseen = call.to;
                    return error;
                });
            };
            if (!isUndo) {
                setFaults();
            }
            FileActionResult result = way == "empty" ? m_actions->actions.empty() : wait(start(way));
            if (isUndo) {
                ENDS(result, NoError);
                setFaults();
                result = wait((*m_actions)->undo());
            }
            FileCalls::setHook({});
            FileCalls::setRenameFault({});
            const List now = allNames();
            const QByteArray what =
                "rename " + QByteArray::number(number) + ": " + result.reason.toUtf8() + " | " + now.join(' ');
            for (const QByteArray& name : now) {
                QVERIFY2(!isHidden(name) || tells(result, name), what.constData());
            }
            QVERIFY2(isTrue(result), what.constData());
            if (isOutside && !isUndo && names(desktop()).contains("a")) {
                QVERIFY2(tellsTheNewOne(result, "a"), what.constData());
            }
            QVERIFY2(way == "empty" || hasText(), what.constData());
            if (way == "rename" && !isUndo && names(desktop()) == List{"b"}) {
                QVERIFY2(result.error == FileActionError::NoError || result.fileName == "b", what.constData());
            }
            isEnd = count < number;
        }
    }

    void sourceThatGoesAfterAnUnseenName_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("other disk") << true;
    }

    /// The rename to the new name fails, and so do the first looks after it. Then the disk shows the
    /// copy with its hidden name, and another program deletes the source during the look at it. The
    /// hidden copy is the only one, and the result must say so.
    void sourceThatGoesAfterAnUnseenName()
    {
        QFETCH(bool, isMove);
        int only = 0;
        for (int refused = 1; refused <= 10; ++refused) {
            cleanup();
            init();
            QVERIFY(put(from("a"), "text"));
            if (isMove) {
                FileCalls::setDisks({{from(), 77, false}});
            }
            bool hasFailed = false;
            int looks = 0;
            FileCalls::setHook([&](const Call& call) {
                const bool isInside = call.folder == desktop() && isHidden(call.from) && !isHidden(call.to);
                if (call.function == "renameat2" && isInside) {
                    hasFailed = true;
                    return EIO;
                }
                if (hasFailed && call.function == "statx" && call.folder == desktop() && !call.from.isEmpty()) {
                    return ++looks <= refused ? EIO : 0;
                }
                if (looks > refused && call.function == "openat" && call.folder == from() && call.from == "a") {
                    clear(from("a"));
                }
                return 0;
            });
            const FileActionResult result = wait(start(isMove ? "other disk" : "copy"));
            FileCalls::setHook({});
            QVERIFY(hasFailed);
            const List now = names(desktop());
            if (exists(from("a")) || !std::ranges::any_of(now, isHidden)) {
                continue;
            }
            ++only;
            const QByteArray what = QByteArray::number(refused) + " looks: " + result.reason.toUtf8();
            QCOMPARE(result.failures.size(), 1);
            QVERIFY2(result.failures[0].outcome == FileOutcome::OriginalGone, what.constData());
            QVERIFY2(result.failures[0].hasHiddenCopy, what.constData());
            QCOMPARE(result.failures[0].hiddenNames, now);
        }
        QVERIFY(only > 0);
    }

    void newOneThatNobodyCanSee_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isDeleted");
        QTest::addColumn<bool>("isEach");
        QTest::addColumn<int>("error");
        for (const int error : {EIO, EEXIST, ENOENT}) {
            for (const bool isEach : {false, true}) {
                const char* const looks = isEach ? "each look" : "the look at it";
                QTest::addRow("move, %s, %d", looks, error) << QByteArray("move") << false << isEach << error;
                if (!isEach) {
                    QTest::addRow("move, a new file has the old name, %d", error)
                        << QByteArray("move") << true << isEach << error;
                }
                for (const bool isDeleted : {false, true}) {
                    const char* const what = isDeleted ? "the source is deleted" : "the source stays";
                    QTest::addRow("copy, %s, %s, %d", what, looks, error)
                        << QByteArray("copy") << isDeleted << isEach << error;
                    QTest::addRow("other disk, %s, %s, %d", what, looks, error)
                        << QByteArray("other disk") << isDeleted << isEach << error;
                }
            }
        }
    }

    /// The disk gives the new one its name, reports an error, and refuses the look at that name, or
    /// each look in the folders of the rename. The new one can be the only one, so the result must tell its name.
    void newOneThatNobodyCanSee()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isDeleted);
        QFETCH(bool, isEach);
        QFETCH(int, error);
        QVERIFY(put(from("a"), "text"));
        if (way == "other disk") {
            FileCalls::setDisks({{from(), 77, false}});
        }
        bool isNamed = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isRefused = isEach
                ? !call.from.isEmpty() && (call.folder == desktop() || (way == "move" && call.folder == from()))
                : call.from == "a" && call.folder == desktop();
            return isNamed && call.function == "statx" && isRefused ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            if (call.to != "a") {
                return 0;
            }
            isNamed = true;
            if (way == "move" && isDeleted) {
                put(from("a"), "theirs");
            } else if (isDeleted) {
                ::unlink(from("a").constData());
            }
            return error;
        });
        const FileActionResult result = wait(start(way));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QVERIFY(isNamed);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        const QByteArray reason = failure.reason.toUtf8();
        const bool isGone = isDeleted || way == "move";
        QVERIFY2(failure.outcome == (isGone ? FileOutcome::OriginalGone : FileOutcome::BothStay), reason.constData());
        QCOMPARE(failure.canOriginalBeThere, way == "move");
        QCOMPARE(failure.newName, QByteArray("a"));
        QVERIFY(!failure.isNewComplete);
        QVERIFY2(failure.error != FileActionError::NoError && failure.error != FileActionError::SourceMissing,
                 reason.constData());
        QVERIFY2(!reason.contains("no new one") && !reason.contains("another file"), reason.constData());
        QCOMPARE(reason.contains("no old name any more"), way == "move" && !isEach);
    }

    void oneRefusedLook_data()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way : {"change of case", "copy", "move", "other disk"}) {
            QTest::newRow(way) << QByteArray(way);
        }
    }

    /// The disk does the last rename with an error, and refuses one look. The next look tells it.
    void oneRefusedLook()
    {
        QFETCH(QByteArray, way);
        const bool isCase = way == "change of case";
        const QByteArray to = isCase ? "A" : "a";
        QVERIFY(put(isCase ? at("a") : from("a"), "text"));
        FileCalls::setIgnoresCase(isCase);
        if (way == "other disk") {
            FileCalls::setDisks({{from(), 77, false}});
        }
        int refusals = 0;
        FileCalls::setHook([&](const Call& call) {
            return call.function == "statx" && call.from == to && call.folder == desktop() && refusals-- > 0 ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            refusals = call.to == to ? 1 : 0;
            return call.to == to ? EIO : 0;
        });
        const FileActionResult result = wait(start(way));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        ENDS(result, NoError);
        QCOMPARE(names(desktop()), List{to});
    }

    /// The last rename of a change of case is done, and no look at the new name works.
    void caseThatNobodyCanSee()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setIgnoresCase(true);
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            return isDone && call.function == "statx" && call.from == "A" ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            isDone = isDone || call.to == "A";
            return call.to == "A" ? EIO : 0;
        });
        const FileActionResult result = wait(start("change of case"));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QCOMPARE(names(desktop()), List{"A"});
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(result.fileName, QByteArray("A"));
        QVERIFY2(!result.reason.contains(QLatin1String(".phosphor-")), qPrintable(result.reason));
    }

    /// Another program takes the copy away after two refused looks, and no look at the source works.
    void copyThatIsTakenAway()
    {
        QVERIFY(put(from("a"), "text"));
        int looks = -1;
        FileCalls::setHook([&](const Call& call) {
            if (looks < 0 || call.function != "statx" || call.from != "a") {
                return 0;
            }
            if (call.folder == desktop() && ++looks == 2) {
                ::unlink(at("a").constData());
                return EIO;
            }
            return call.folder == from() || looks < 2 ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            if (call.to != "a") {
                return 0;
            }
            looks = 0;
            ::unlink(from("a").constData());
            return EIO;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QCOMPARE(names(desktop()), List());
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QVERIFY2(failure.reason.contains(QLatin1String("the copy is not there")), qPrintable(failure.reason));
        QCOMPARE(failure.outcome, FileOutcome::OriginalGone);
        QVERIFY(failure.canOriginalBeThere);
    }

    /// The rename of the copy is not done, and no look at its name works. The hidden name shows
    /// that, so the copy goes away.
    void renameThatWasNotDone()
    {
        QVERIFY(put(from("a"), "text"));
        bool isTried = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.to == "a") {
                isTried = true;
                return EIO;
            }
            return isTried && call.function == "statx" && call.from == "a" && call.folder == desktop() ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(isTried);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].newName, QByteArray());
    }

    void oldNameThatNobodyCanSee_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("isEach");
        for (const int error : {EIO, EEXIST, ENOENT}) {
            QTest::addRow("the old name, %d", error) << error << false;
            QTest::addRow("both names, %d", error) << error << true;
        }
    }

    /// The rename is done with an error, and the disk refuses the look at the old name.
    void oldNameThatNobodyCanSee()
    {
        QFETCH(int, error);
        QFETCH(bool, isEach);
        QVERIFY(put(at("a"), "text"));
        bool isDone = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isRefused = call.from == "a" || (isEach && call.from == "b");
            return isDone && call.function == "statx" && isRefused ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call&) {
            isDone = true;
            return error;
        });
        const FileActionResult result = wait(start("rename"));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QCOMPARE(names(desktop()), List{"b"});
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(result.fileName, QByteArray("b"));
        QVERIFY2(result.reason.contains(QLatin1String(isEach ? "It can have the name \"b\"" : "It has the name \"b\"")),
                 qPrintable(result.reason));
    }

    /// The name is taken, and the disk refuses some looks after that. The file at the name is the
    /// older one.
    void takenNameThatNobodyCanSee()
    {
        QVERIFY(put(at("a"), "text") && put(at("b"), "older"));
        for (int refusals = 1; refusals <= 6; ++refusals) {
            bool isTried = false;
            int left = refusals;
            FileCalls::setHook([&](const Call& call) {
                isTried = isTried || call.function == "renameat2";
                const bool isLook = isTried && call.function == "statx" && !call.from.isEmpty();
                return isLook && left > 0 && left-- > 0 ? EIO : 0;
            });
            const FileActionResult result = wait(start("rename"));
            FileCalls::setHook({});
            QVERIFY(result.error != FileActionError::NoError);
            QVERIFY2(!result.reason.contains(QLatin1String("It has the name")), qPrintable(result.reason));
            QCOMPARE(content(at("a")) + content(at("b")), QByteArray("textolder"));
        }
    }

    void refusedLooksAfterARealFault_data()
    {
        QTest::addColumn<bool>("isDeleted");
        QTest::newRow("the source stays") << false;
        QTest::newRow("the source is deleted") << true;
    }

    /// The copy does not get its name, and the disk refuses the three looks after that. Then the
    /// disk works again. No other program took the copy.
    void refusedLooksAfterARealFault()
    {
        QFETCH(bool, isDeleted);
        QVERIFY(put(from("a"), "text"));
        int refusals = 0;
        bool isNamed = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.to == "a" && !isNamed) {
                isNamed = true;
                refusals = 3;
                if (isDeleted) {
                    ::unlink(from("a").constData());
                }
                return EIO;
            }
            return call.function == "statx" && call.folder == desktop() && !call.from.isEmpty() && refusals-- > 0 ? EIO
                                                                                                                  : 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(isNamed);
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QVERIFY2(!failure.reason.contains(QLatin1String("Another program")), qPrintable(failure.reason));
        QCOMPARE(failure.newName, QByteArray());
        QCOMPARE(failure.outcome, isDeleted ? FileOutcome::OriginalGone : FileOutcome::Unchanged);
        QCOMPARE(failure.hasHiddenCopy, isDeleted);
        QCOMPARE(names(desktop()).size(), isDeleted ? 1 : 0);
        QCOMPARE(failure.hiddenNames, names(desktop()));
        QVERIFY(failure.error != FileActionError::SourceMissing);
    }

    /// The disk stops between the two names, and refuses each look at the new one.
    void halfRenameThatNobodyCanSee()
    {
        QVERIFY(put(from("a"), "text"));
        bool isNamed = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && call.to == "a" && !isNamed) {
                isNamed = ::link(at(call.from).constData(), at("a").constData()) == 0;
                return EIO;
            }
            return isNamed && call.function == "statx" && call.folder == desktop() && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(isNamed);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        for (const QByteArray& name : names(desktop())) {
            QVERIFY2(name == "a" || tells(result, name), name.constData());
        }
    }

    void secondLinkThatNobodyCanSee_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<int>("refusals");
        for (const int error : {EIO, EEXIST}) {
            QTest::addRow("one look, %d", error) << error << 1;
            QTest::addRow("each look, %d", error) << error << 1000;
        }
    }

    /// A disk with no safe rename gives the copy its name as a second link, reports an error, and
    /// refuses the look at it.
    void secondLinkThatNobodyCanSee()
    {
        QFETCH(int, error);
        QFETCH(int, refusals);
        QVERIFY(put(from("a"), "text"));
        bool isNamed = false;
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (call.function == "linkat" && call.to == "a" && !isNamed) {
                isNamed = ::link(at(call.from).constData(), at("a").constData()) == 0;
                return error;
            }
            const bool isLook = isNamed && call.function == "statx" && call.from == "a" && call.folder == desktop();
            return isLook && ++count <= refusals ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(isNamed);
        QCOMPARE(content(at("a")), QByteArray("text"));
        if (refusals == 1) {
            ENDS(result, NoError);
            QCOMPARE(names(desktop()), List{"a"});
            return;
        }
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::BothStay);
        for (const QByteArray& name : names(desktop())) {
            QVERIFY2(name == "a" || tells(result, name), name.constData());
        }
    }

    void hiddenLinkThatNobodyCanSee_data()
    {
        QTest::addColumn<int>("refusals");
        QTest::newRow("one look") << 1;
        QTest::newRow("each look") << 1000;
    }

    /// The same for the second hidden name, which tries the way of the links before the content.
    void hiddenLinkThatNobodyCanSee()
    {
        QFETCH(int, refusals);
        QVERIFY(put(from("a"), "text"));
        QByteArray linked;
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (call.function == "linkat" && isHidden(call.to) && linked.isEmpty()) {
                linked = ::link(at(call.from).constData(), at(call.to).constData()) == 0 ? call.to : linked;
                return EIO;
            }
            const bool isLook = !linked.isEmpty() && call.function == "statx" && call.from == linked;
            return isLook && ++count <= refusals ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY(!linked.isEmpty());
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(names(desktop()), refusals == 1 ? List() : List{linked});
        QCOMPARE(result.hiddenNames, names(desktop()));
    }

    /// The undo of a new folder that another program used. The folder has its name again, but the
    /// first look does not tell it.
    void wayBackOfAFolder()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait(start("folder")), NoError);
        bool isBack = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "unlinkat" && isHidden(call.from)) {
                return ENOTEMPTY;
            }
            return isBack && call.function == "statx" && call.from == "n" && std::exchange(isBack, false) ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            isBack = call.to == "n";
            return isBack ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QVERIFY(result.error != FileActionError::NoError);
        QCOMPARE(names(desktop()), (List{"a", "n"}));
        QVERIFY2(!result.reason.contains(QLatin1String(".phosphor-")), qPrintable(result.reason));
    }

    void hiddenInfoFileIsTold_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("the name of the entry") << QByteArray("renameat2");
        QTest::newRow("the name of the info file") << QByteArray("linkat");
    }

    /// The entry cannot go, and each name for its way back is taken. Its info file has the hidden
    /// name too.
    void hiddenInfoFileIsTold()
    {
        QFETCH(QByteArray, function);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        FileCalls::setHook([&function](const Call& call) {
            const bool isRemoval =
                call.function == "unlinkat" && isHidden(call.from) && call.folder == trash() + "/files";
            const bool isBack = call.function == function && call.to.startsWith('a');
            return isRemoval ? EACCES : isBack ? EEXIST : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        const List left = names(trash() + "/files") + names(trash() + "/info");
        QCOMPARE(left.size(), 2);
        for (const QByteArray& name : left) {
            QVERIFY2(isHidden(name) && tells(emptied, name), qPrintable(emptied.failures[0].reason));
        }
    }

    void falseFaultOfTheSecondLink_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::newRow("link") << QByteArray("linkat");
        QTest::newRow("removal of the old name") << QByteArray("unlinkat");
    }

    /// A disk with no safe rename. It gives the copy a second name, and removes the first one.
    void falseFaultOfTheSecondLink()
    {
        QFETCH(QByteArray, function);
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (call.function == function && isHidden(call.from) && call.folder == desktop()) {
                const QByteArray old = at(call.from);
                const bool isDone = function == "linkat" ? ::link(old.constData(), at(call.to).constData()) == 0
                                                         : ::unlink(old.constData()) == 0;
                return isDone ? EIO : 0;
            }
            return 0;
        });
        const FileActionResult result = wait((*m_actions)->copyHere(pathsOf({"a"})));
        FileCalls::setHook({});
        ENDS(result, NoError);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("text"));
        QVERIFY(result.hiddenNames.isEmpty());
    }

    /// The disk refuses each look at the entry with its hidden name, from the first one after the
    /// rename, and the way back is done with a fault too. The entry keeps its old place.
    void emptyThatNobodyCanSee()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        bool isBack = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isRemoval =
                call.function == "unlinkat" && isHidden(call.from) && call.folder == trash() + "/files";
            const bool isLook = isBack && call.function == "statx" && call.from == "a";
            return isRemoval ? EACCES : isLook ? EIO : 0;
        });
        FileCalls::setRenameFault([&](const Call& call) {
            isBack = isBack || call.to == "a";
            return call.to == "a" ? EIO : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QVERIFY(isBack);
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), List{"a"});
        QVERIFY(content(info("a")).contains(QByteArray("Path=" + at("a"))));
    }

    void otherEntryGoesBack_data()
    {
        QTest::addColumn<bool>("isDone");
        QTest::newRow("done with an error") << true;
        QTest::newRow("not done") << false;
    }

    /// Another program replaces the entry just before it gets its hidden name. So the other one goes
    /// back, and the disk reports an error for that.
    void otherEntryGoesBack()
    {
        QFETCH(bool, isDone);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        FileCalls::setHook([isDone](const Call& call) {
            if (call.function == "renameat2" && isHidden(call.to)) {
                putAnother(trashed("a"), "other");
            }
            return !isDone && call.function == "renameat2" && call.to == "a" ? EIO : 0;
        });
        FileCalls::setRenameFault([](const Call& call) {
            return call.to == "a" ? EIO : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QCOMPARE(emptied.failures.size(), 1);
        const List left = names(trash() + "/files") + names(trash() + "/info");
        QCOMPARE(left.size(), isDone ? 2 : 3);
        for (const QByteArray& name : left) {
            QVERIFY2(!isHidden(name) || tells(emptied, name), qPrintable(emptied.failures[0].reason));
        }
        const bool tellsHidden = emptied.failures[0].reason.contains(QLatin1String(".phosphor-"));
        QVERIFY2(tellsHidden != isDone, qPrintable(emptied.failures[0].reason));
    }

    /// The error says that the entry is gone, but it is there.
    void entryThatIsNotGone()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const quint64 list = wait((*m_actions)->listTrash()).id;
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" ? ENOENT : 0;
        });
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list));
        FileCalls::setHook({});
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), (List{"a", "a.trashinfo"}));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    RenameFaultsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_renamefaults.moc"
