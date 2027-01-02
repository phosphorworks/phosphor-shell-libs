// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A move on one disk, and its undo.

#include "transfertest.h"

#include <QCoreApplication>
#include <QFile>

#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

} // namespace

class MoveTest : public QObject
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
        clear(from());
        clear(desktop()); // also what a test locked before it failed
    }

    /// Nothing is copied, so also a pipe moves.
    void moveIsARename()
    {
        QVERIFY(put(from("a"), "text") && putFolder(from("b/in")) && put(from("b/in/x"), "x")
                && ::mkfifo(from("b/pipe").constData(), 0600) == 0 && putLink(from("l"), "nowhere"));
        const ino_t inode = statOf(from("b/in/x")).st_ino;
        int copies = 0;
        FileCalls::setHook([&copies](const Call& call) {
            copies += call.function == "ioctl" || call.function == "mkdirat" ? 1 : 0;
            return 0;
        });
        const FileActionResult result = move({"a", "b", "l"});
        ENDS(result, NoError);
        QCOMPARE(result.action, FileAction::Move);
        QCOMPARE(result.fileNames, (List{"a", "b", "l"}));
        QCOMPARE(result.count, quint64(3));
        QCOMPARE(names(desktop()), (List{"a", "b", "l"}));
        QCOMPARE(statOf(at("b/in/x")).st_ino, inode);
        QCOMPARE(names(from()), List());
        QCOMPARE(copies, 0);
        QCOMPARE((*m_actions)->undoAction(), FileAction::Move);
        const FileActionResult undone = undo();
        ENDS(undone, NoError);
        QVERIFY(undone.isUndo && undone.action == FileAction::Move);
        QCOMPARE(undone.fileNames, (List{"a", "b", "l"}));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(from()), (List{"a", "b", "l"}));
        QCOMPARE(copies, 0);
        QCOMPARE(names(trash() + "/files"), List());
    }

    void moveToAnotherFolder()
    {
        QVERIFY(put(at("caf\xE9"), "text"));
        ENDS(m_actions->actions.wait((*m_actions)->moveTo({"caf\xE9"}, idsOf({"caf\xE9"}), from())), NoError);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(from("caf\xE9")), QByteArray("text"));
        ENDS(undo(), NoError);
        QCOMPARE(content(at("caf\xE9")), QByteArray("text"));
    }

    void moveInPlaceDoesNothing()
    {
        QVERIFY(put(at("a"), "text") && putFolder(at("b")) && putLink(from("desk"), desktop()));
        for (const quint64 id : {(*m_actions)->moveHere({at("a"), at("b")}),
                                 (*m_actions)->moveTo({"a", "b"}, idsOf({"a", "b"}), desktop()),
                                 (*m_actions)->moveHere(pathsOf({"desk/a", "desk/b"}))}) {
            const FileActionResult result = m_actions->actions.wait(id);
            ENDS(result, NoError);
            QCOMPARE(result.fileNames, List());
            QCOMPARE(result.skipped.size(), 2);
        }
        QVERIFY(m_actions->conflicts.isEmpty());
        QVERIFY(!(*m_actions)->canUndo());
        QCOMPARE(names(desktop()), (List{"a", "b"}));
    }

    void nameThatIsTakenAsks()
    {
        QVERIFY(put(at("a.txt"), "old") && put(from("a.txt"), "new") && put(at("b"), "old") && put(from("b"), "new"));
        const quint64 id = (*m_actions)->moveHere(pathsOf({"a.txt", "b"}));
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::KeepBoth);
        (*m_actions)->answer(m_actions->conflict(id).question, FileConflictAnswer::Skip);
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"a 2.txt"});
        QCOMPARE(result.skipped, List{from("b")});
        QCOMPARE(names(from()), List{"b"});
        QCOMPARE(content(at("a.txt")), QByteArray("old"));
        // The undo gives the first name back, with no number.
        ENDS(undo(), NoError);
        QCOMPARE(names(from()), (List{"a.txt", "b"}));
        QCOMPARE(content(from("a.txt")), QByteArray("new"));
    }

    /// A plain rename of one hard link onto the other does nothing, and "Replace"
    /// would put the file into the trash.
    void secondHardLinkGetsANumber()
    {
        QVERIFY(put(at("a"), "text") && ::link(at("a").constData(), from("a").constData()) == 0);
        const FileActionResult result = move({"a"});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"a 2"});
        QVERIFY(m_actions->conflicts.isEmpty());
        QCOMPARE(names(desktop()), (List{"a", "a 2"}));
        QCOMPARE(names(from()), List());
    }

    void folderIntoItself_data()
    {
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("itself") << QByteArray("top");
        QTest::newRow("below") << QByteArray("top/inner/deep");
        QTest::newRow("through a link") << QByteArray("link");
    }

    void folderIntoItself()
    {
        QFETCH(QByteArray, target);
        // The name is taken there, so the question must not come first.
        QVERIFY(putFolder(at("top/inner/deep/top")) && putFolder(at("top/top")) && putFolder(at("top/inner/top"))
                && putLink(at("link"), at("top/inner")));
        const FileActionResult result =
            m_actions->actions.wait((*m_actions)->moveTo({"top"}, idsOf({"top"}), at(target)));
        ENDS(result, IntoItself);
        QCOMPARE(names(desktop()), (List{"link", "top"}));
        QCOMPARE(names(at("top/inner")), (List{"deep", "top"}));
    }

    // ── Other programs and bad disks ───────────────────────────────────────

    /// Another file takes the name of the source just before the rename.
    void wrongFileGoesBack()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "renameat2" && call.from == "a" && call.folder == from()) {
                isDone = true;
                putAnother(from("a"), "another");
            }
            return 0;
        });
        ENDS(move({"a"}), ChangedSince);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray("another"));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void nameThatIsTakenDuringTheMoveGetsANumber()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            if (call.function == "renameat2" && call.to == "a") {
                put(at("a"), "precious");
            }
            return 0;
        });
        const FileActionResult result = move({"a"});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"a 2"});
        QCOMPARE(content(at("a")), QByteArray("precious"));
        QCOMPARE(content(at("a 2")), QByteArray("text"));
    }

    void diskWithNoSafeRename()
    {
        QVERIFY(put(from("a"), "text") && putFolder(from("b")));
        int others = 0;
        FileCalls::setHook([&others](const Call& call) {
            others += call.function == "linkat" || call.function == "renameat" || call.function == "unlinkat" ? 1 : 0;
            return call.function == "renameat2" ? EINVAL : 0;
        });
        const FileActionResult result = move({"a", "b"});
        ENDS(result, NotSupported);
        QCOMPARE(result.failures.size(), 2);
        QVERIFY2(result.reason.contains(QLatin1String("is not moved")), qPrintable(result.reason));
        QCOMPARE(names(from()), (List{"a", "b"}));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(others, 0);
    }

    void missingRight()
    {
        QVERIFY(put(from("a"), "text"));
        FileCalls::setLockedFolder(from());
        ENDS(move({"a"}), NoPermission);
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(names(desktop()), List());
    }

    /// The user moves the target folder away while the question waits, or while the
    /// entry before is moved.
    void targetThatMovesAway_data()
    {
        QTest::addColumn<bool>("isAsked");
        QTest::addColumn<bool>("hasNewFolder");
        QTest::newRow("question") << true << false;
        QTest::newRow("question, with a new folder") << true << true;
        QTest::newRow("just before the rename") << false << false;
        QTest::newRow("just before the rename, with a new folder") << false << true;
    }

    void targetThatMovesAway()
    {
        QFETCH(bool, isAsked);
        QFETCH(bool, hasNewFolder);
        QVERIFY(put(at("a"), "text") && put(at("b"), "text") && putFolder(from("t"))
                && (!isAsked || put(from("t/a"), "old")));
        const auto moveAway = [hasNewFolder] {
            ::rename(from("t").constData(), from("gone").constData());
            if (hasNewFolder) {
                putFolder(from("t"));
            }
        };
        FileCalls::setHook([=, looks = 0](const Call& call) mutable {
            // The worker looks at the name in the target before the rename.
            if (!isAsked && call.function == "statx" && call.from == "a" && call.folder == from("t") && ++looks == 1) {
                moveAway();
            }
            return 0;
        });
        const quint64 id = (*m_actions)->moveTo({"a", "b"}, idsOf({"a", "b"}), from("t"));
        if (isAsked) {
            const quint64 asked = m_actions->conflict(id).question;
            moveAway();
            (*m_actions)->answer(asked, FileConflictAnswer::KeepBoth, true);
        }
        const FileActionResult result = m_actions->actions.wait(id);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QCOMPARE(names(from("gone")), isAsked ? List{"a"} : List());
        QCOMPARE(names(from("t")), List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    void sourceThatIsGone()
    {
        QVERIFY(put(from("b"), "b"));
        const FileActionResult result = move({"a", "b"});
        ENDS(result, SourceMissing);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(result.failures.size(), 1);
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void undoTakesTheEditsBack()
    {
        QVERIFY(put(from("a"), "text"));
        ENDS(move({"a"}), NoError);
        QVERIFY(put(at("a"), "with my edits"));
        ENDS(undo(), NoError);
        QCOMPARE(content(from("a")), QByteArray("with my edits"));
        QCOMPARE(names(desktop()), List());
    }

    /// The entry stays, with no question and no number.
    void undoThatCannotWork_data()
    {
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("name taken") << QByteArray("taken") << FileActionError::Exists;
        QTest::newRow("folder gone") << QByteArray("gone") << FileActionError::FolderUnusable;
        QTest::newRow("no right") << QByteArray("right") << FileActionError::NoPermission;
        QTest::newRow("another file") << QByteArray("another") << FileActionError::ChangedSince;
        QTest::newRow("file gone") << QByteArray("missing") << FileActionError::SourceMissing;
    }

    void undoThatCannotWork()
    {
        QFETCH(QByteArray, fault);
        QFETCH(FileActionError, expected);
        QVERIFY(put(from("a"), "text"));
        ENDS(move({"a"}), NoError);
        if (fault == "taken") {
            QVERIFY(put(from("a"), "precious"));
        } else if (fault == "gone") {
            clear(from());
        } else if (fault == "right") {
            FileCalls::setLockedFolder(from());
        } else if (fault == "another") {
            QVERIFY(putAnother(at("a"), "text"));
        } else {
            QVERIFY(::unlink(at("a").constData()) == 0);
        }
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == expected, qPrintable(undone.reason));
        QCOMPARE(undone.fileNames, List());
        QCOMPARE(undone.undoNames, List{"a"});
        QCOMPARE(undone.undoFolder, desktop());
        QVERIFY(m_actions->conflicts.isEmpty());
        QCOMPARE(names(desktop()), fault == "missing" ? List() : List{"a"});
        QCOMPARE(names(from()), fault == "taken" ? List{"a"} : List());
        if (fault == "taken") {
            QCOMPARE(content(from("a")), QByteArray("precious"));
        }
    }

    /// The undo of a move has a thread of its own. The undo after it must wait, and
    /// other actions must not.
    void undosComeOneAfterTheOther()
    {
        QVERIFY(put(from("a"), "text"));
        ENDS(m_actions->actions.wait((*m_actions)->makeFolder(QStringLiteral("folder"))), NoError);
        (*m_actions)->setFolder(QFile::decodeName(at("folder")));
        ENDS(move({"a"}), NoError);
        (*m_actions)->setFolder(QFile::decodeName(desktop()));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "renameat2" && call.from == "a";
        });
        const quint64 first = (*m_actions)->undo();
        const quint64 second = (*m_actions)->undo(); // the folder must be empty then
        const bool isReached = waitFor(gate.reached);
        const FileActionError other =
            m_actions->actions.wait((*m_actions)->makeTextFile(QStringLiteral("other"))).error;
        const bool isWaiting = !m_actions->actions.hasEnded(first) && !m_actions->actions.hasEnded(second);
        gate.goOn.release();
        QVERIFY(isReached && isWaiting);
        QCOMPARE(other, FileActionError::NoError);
        ENDS(m_actions->actions.wait(first), NoError);
        // The second one takes the folder back, and not the file that came later.
        ENDS(m_actions->actions.wait(second), NoError);
        QCOMPARE(names(desktop()), List{"other"});
        QCOMPARE((*m_actions)->undoAction(), FileAction::NewTextFile);
        QCOMPARE(content(from("a")), QByteArray("text"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    MoveTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_move.moc"
