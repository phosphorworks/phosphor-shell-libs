// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A copy is complete, and then its name fails or the user stops it. When another program
// took the original away meanwhile, the copy is the only one that is left.

#include "transfertest.h"

#include <QCoreApplication>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

/// The complete copy gets its name.
bool isNaming(const Call& call, const QByteArray& folder)
{
    return call.function == "renameat2" && call.folder == folder && isHidden(call.from) && !isHidden(call.to);
}

/// Another program deletes or changes the original "a".
void change(const QByteArray& folder, const QByteArray& original)
{
    const QByteArray a = folder + "/a";
    const bool isFolder = S_ISDIR(modeOf(a));
    if (original == "gone") {
        ::unlink((isFolder ? a + "/x" : a).constData());
        ::rmdir(a.constData());
    } else if (original == "changed") {
        put(isFolder ? a + "/x" : a, "a later text");
    }
}

} // namespace

class OnlyCopyTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult wait(quint64 id)
    {
        return m_actions->actions.wait(id);
    }

    quint64 start(bool isMove)
    {
        return isMove ? (*m_actions)->moveHere({from("a")}) : (*m_actions)->copyHere({from("a")});
    }

    static bool putA(const QByteArray& folder, bool isFolder)
    {
        return isFolder ? putFolder(folder + "/a") && put(folder + "/a/x", "text") : put(folder + "/a", "text");
    }

    static QByteArray textOf(const QByteArray& path)
    {
        return content(S_ISDIR(modeOf(path)) ? path + "/x" : path);
    }

    static void addRows()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("original");
        for (const char* const original : {"gone", "changed", "there"}) {
            for (const bool isMove : {false, true}) {
                for (const bool isFolder : {false, true}) {
                    QTest::addRow("%s of a %s, original is %s", isMove ? "move" : "copy", isFolder ? "folder" : "file",
                                  original)
                        << isMove << isFolder << QByteArray(original);
                }
            }
        }
    }

    /// The copy went away again, and the original is as before.
    static void onlyOriginalIsThere(const FileActionResult& result)
    {
        QCOMPARE(names(desktop()), List());
        QCOMPARE(textOf(from("a")), QByteArray("text"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.hiddenNames, List());
        QCOMPARE(result.fileNames, List());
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
        clear(desktop());
    }

    void nameThatFails_data()
    {
        addRows();
    }

    /// The disk gives the name to no entry, so the copy keeps its hidden one.
    void nameThatFails()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, original);
        QVERIFY(putA(from(), isFolder));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (!isNaming(call, desktop())) {
                return 0;
            }
            if (!isDone) {
                isDone = true;
                change(from(), original);
            }
            return EIO;
        });
        const FileActionResult result = wait(start(isMove));
        ENDS(result, OtherError);
        if (original == "there") {
            onlyOriginalIsThere(result);
            return;
        }
        const List left = names(desktop());
        QCOMPARE(left.size(), 1);
        QVERIFY(isHidden(left[0]));
        QCOMPARE(textOf(at(left[0])), QByteArray("text"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].hiddenNames, left);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QCOMPARE(result.failures[0].outcome, original == "gone" ? FileOutcome::OriginalGone : FileOutcome::Unchanged);
        QVERIFY2(result.reason.contains(QLatin1String("the complete copy stays")), qPrintable(result.reason));
        QCOMPARE(result.fileNames, List());
        QCOMPARE(exists(from("a")), original == "changed");
        QVERIFY(!(*m_actions)->canUndo());
    }

    void nameThatFailsOneTime_data()
    {
        addRows();
    }

    /// The copy gets its name with the next try.
    void nameThatFailsOneTime()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, original);
        QVERIFY(putA(from(), isFolder));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (isDone || !isNaming(call, desktop())) {
                return 0;
            }
            isDone = true;
            change(from(), original);
            return EIO;
        });
        const FileActionResult result = wait(start(isMove));
        if (original == "there") {
            ENDS(result, OtherError);
            onlyOriginalIsThere(result);
            return;
        }
        copyHasItsName(result, isMove, original);
        QCOMPARE(result.error, isMove ? FileActionError::SourceKept : FileActionError::OtherError);
    }

    void cancelAfterTheLastFile_data()
    {
        addRows();
    }

    void cancelAfterTheLastFile()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, original);
        QVERIFY(putA(from(), isFolder));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "close" && call.folder.startsWith(at(".phosphor-"));
        });
        const quint64 id = start(isMove);
        const bool isReached = waitFor(gate.reached);
        change(from(), original);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = wait(id);
        if (original == "there") {
            ENDS(result, Canceled);
            onlyOriginalIsThere(result);
            return;
        }
        copyHasItsName(result, isMove, original);
        QCOMPARE(result.error, isMove ? FileActionError::SourceKept : FileActionError::Canceled);
    }

    void cancelWithALaterEntry_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }

    /// The complete copy counts as done, and the second entry tells the cancel.
    void cancelWithALaterEntry()
    {
        QFETCH(bool, isMove);
        QVERIFY(putA(from(), false) && put(from("b"), "text b"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "close" && call.folder.startsWith(at(".phosphor-"));
        });
        const List both = pathsOf({"a", "b"});
        const quint64 id = isMove ? (*m_actions)->moveHere(both) : (*m_actions)->copyHere(both);
        const bool isReached = waitFor(gate.reached);
        change(from(), "gone");
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = wait(id);
        ENDS(result, Canceled);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.count, quint64(1));
        QVERIFY2(result.reason.contains(QLatin1String("1 of 2 entries are done")), qPrintable(result.reason));
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.failures[0].fileName, from("a"));
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[1].fileName, from("b"));
        QCOMPARE(result.failures[1].error, FileActionError::Canceled);
        QCOMPARE(result.failures[1].outcome, FileOutcome::Unchanged);
        QCOMPARE(content(from("b")), QByteArray("text b"));
    }

    void lastStepThatFails_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QByteArray>("step");
        QTest::addColumn<QByteArray>("original");
        for (const char* const original : {"gone", "there"}) {
            for (const bool isMove : {false, true}) {
                for (const bool isFolder : {false, true}) {
                    for (const char* const step : {"fchmod", "fsync", "close"}) {
                        if ((!isMove && !qstrcmp(step, "fsync")) || (isFolder && !qstrcmp(step, "close"))) {
                            continue; // the copy does not do it
                        }
                        QTest::addRow("%s of a %s, %s, original is %s", isMove ? "move" : "copy",
                                      isFolder ? "folder" : "file", step, original)
                            << isMove << isFolder << QByteArray(step) << QByteArray(original);
                    }
                }
            }
        }
    }

    /// The text is complete, but not the rights, or the way to the disk.
    void lastStepThatFails()
    {
        QFETCH(bool, isMove);
        QFETCH(bool, isFolder);
        QFETCH(QByteArray, step);
        QFETCH(QByteArray, original);
        QVERIFY(putA(from(), isFolder));
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            const bool isTop = call.folder.startsWith(at(".phosphor-")) && !call.folder.endsWith("/x");
            if (isDone || call.function != step || !isTop || textOf(call.folder) != "text") {
                return 0;
            }
            isDone = true;
            change(from(), original);
            return EIO;
        });
        const FileActionResult result = wait(start(isMove));
        if (original == "there") {
            ENDS(result, OtherError);
            onlyOriginalIsThere(result);
            return;
        }
        copyHasItsName(result, isMove, original);
    }

    /// Nothing tells if the copy is still at its hidden name, so it stays.
    void lookAtTheCopyThatFails()
    {
        QVERIFY(putA(from(), false));
        FileCalls::setHook([wasNamed = false, wasLooked = false](const Call& call) mutable {
            if (!wasNamed && isNaming(call, desktop())) {
                wasNamed = true;
                change(from(), "gone");
                return EIO;
            }
            if (wasNamed && !wasLooked && call.function == "statx" && call.folder == desktop() && isHidden(call.from)) {
                wasLooked = true;
                return EIO;
            }
            return 0;
        });
        copyHasItsName(wait(start(false)), false, "gone");
    }

    /// The first name fails, and another program replaces the copy before the next try.
    void copyThatIsReplacedLaterDoesNotCount()
    {
        QVERIFY(putA(from(), false));
        FileCalls::setHook([tries = 0](const Call& call) mutable {
            if (!isNaming(call, desktop())) {
                return 0;
            }
            if (++tries == 1) {
                change(from(), "gone");
                return EIO;
            }
            if (tries == 2) {
                putAnother(at(call.from), "other");
            }
            return 0;
        });
        const FileActionResult result = wait(start(false));
        ENDS(result, SourceMissing);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(result.fileNames, List());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QVERIFY(!result.failures[0].isNewComplete);
        QVERIFY2(!result.reason.contains(QLatin1String("copy stays")), qPrintable(result.reason));
    }

    /// What is not sure stays.
    void originalThatCannotBeRead_data()
    {
        QTest::addColumn<bool>("isMove");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }

    void originalThatCannotBeRead()
    {
        QFETCH(bool, isMove);
        QVERIFY(putA(from(), true));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && isNaming(call, desktop())) {
                isDone = true;
                return EIO;
            }
            return isDone && call.function == "openat" && call.folder == from() && call.from == "a" ? EIO : 0;
        });
        copyHasItsName(wait(start(isMove)), isMove, "changed");
        QCOMPARE(textOf(from("a")), QByteArray("text"));
    }

    /// Another program puts its own entry in the place of the copy. Then there is no copy.
    void copyThatIsReplacedDoesNotCount()
    {
        QVERIFY(putA(from(), false));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && isNaming(call, desktop())) {
                isDone = true;
                putAnother(at(call.from), "other");
                change(from(), "gone");
            }
            return 0;
        });
        const FileActionResult result = wait(start(false));
        ENDS(result, SourceMissing);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QVERIFY(!result.failures[0].isNewComplete);
        QVERIFY2(!result.reason.contains(QLatin1String("copy stays")), qPrintable(result.reason));
    }

    /// The same on a disk with no safe rename, where both names stay.
    void copyThatIsReplacedGetsNoMoreNames()
    {
        QVERIFY(putA(from(), false));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (!isDone && call.function == "linkat" && call.folder == desktop() && call.to == "a") {
                isDone = true;
                putAnother(at(call.from), "other");
                change(from(), "gone");
            }
            return 0;
        });
        const FileActionResult result = wait(start(false));
        ENDS(result, SourceMissing);
        const List left = names(desktop());
        QCOMPARE(left.size(), 2);
        QVERIFY(isHidden(left[0]));
        QCOMPARE(left[1], QByteArray("a"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray());
        QVERIFY(!result.failures[0].isNewComplete);
    }

    /// On a disk with no safe rename, the copy has two names for a moment, and another
    /// program replaces the new one.
    void copyWhoseNewNameIsReplacedStays()
    {
        QVERIFY(putA(from(), false));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                return EINVAL;
            }
            if (!isDone && call.function == "statx" && call.folder == desktop() && call.from == "a"
                && content(at("a")) == "text") {
                isDone = true;
                putAnother(at("a"), "other");
                change(from(), "gone");
            }
            return 0;
        });
        const FileActionResult result = wait(start(false));
        ENDS(result, ChangedSince);
        QCOMPARE(names(desktop()), (List{"a", "a 2"}));
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(content(at("a 2")), QByteArray("text"));
        QCOMPARE(result.fileNames, List{"a 2"});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
    }

    void undoWithATakenName_data()
    {
        QTest::addColumn<bool>("isFolder");
        QTest::newRow("file") << false;
        QTest::newRow("folder") << true;
    }

    /// An undo uses no number. But here it is better than no file at all.
    void undoWithATakenName()
    {
        QFETCH(bool, isFolder);
        QVERIFY(putA(from(), isFolder));
        ENDS(wait(start(true)), NoError);
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && isNaming(call, from())) {
                isDone = true;
                put(from("a"), "other");
                change(desktop(), "gone");
            }
            return 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        ENDS(result, SourceKept);
        QCOMPARE(names(from()), (List{"a", "a 2"}));
        QCOMPARE(content(from("a")), QByteArray("other"));
        QCOMPARE(textOf(from("a 2")), QByteArray("text"));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::OriginalGone);
        QCOMPARE(result.failures[0].newName, QByteArray("a 2"));
        QCOMPARE(names(desktop()), List());
    }

private:
    void copyHasItsName(const FileActionResult& result, bool isMove, const QByteArray& original)
    {
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(textOf(at("a")), QByteArray("text"));
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, original == "gone" ? FileOutcome::OriginalGone : FileOutcome::BothStay);
        QCOMPARE(result.failures[0].newName, QByteArray("a"));
        QCOMPARE(result.hiddenNames, List());
        QCOMPARE(exists(from("a")), original == "changed");
        QCOMPARE((*m_actions)->canUndo(), !isMove);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    OnlyCopyTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_onlycopy.moc"
