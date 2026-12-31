// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A move to the trash that the library cannot be sure of. The entry can be the only copy of a file
// that nobody wanted to delete. So it keeps its info file, and "Empty trash" leaves it alone.

#include "transfertest.h"

#include <QCoreApplication>

#include <filesystem>
#include <memory>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

bool isTrashLook(const Call& call)
{
    return call.function == "statx" && call.from == "a" && call.folder == trash() + "/files";
}

QByteArray info(const QByteArray& name)
{
    return trash() + "/info/" + name + ".trashinfo";
}

/// The lines that the trash specification knows. Other programs read only those.
QByteArrayList knownLines(const QByteArray& text)
{
    QByteArrayList lines = text.split('\n');
    lines.removeIf([](const QByteArray& line) {
        return line != "[Trash Info]" && !line.startsWith("Path=") && !line.startsWith("DeletionDate=");
    });
    return lines;
}

} // namespace

class TrashDoubtTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    FileActionResult wait(quint64 id) const
    {
        return m_actions->actions.wait(id);
    }

    /// Moves "a" of the desktop folder to the trash in one of the three ways.
    FileActionResult moveAway(const QByteArray& way) const
    {
        return wait(way == "trash" ? (*m_actions)->moveToTrash({"a"}, idsOf({"a"})) : (*m_actions)->undo());
    }
    /// Makes the entry "a" that `moveAway()` takes.
    void makeEntry(const QByteArray& way) const
    {
        if (way == "trash") {
            QVERIFY(put(at("a")));
        } else if (way == "undo of a copy") {
            QVERIFY(put(from("a")));
            ENDS(wait((*m_actions)->copyHere(pathsOf({"a"}))), NoError);
        } else {
            ENDS(wait((*m_actions)->makeTextFile(QStringLiteral("a"))), NoError);
        }
    }
    /// The next start of the program knows only what the disk has.
    void restart()
    {
        m_actions.reset();
        QVERIFY(FileCalls::waitForThreads());
        m_actions = std::make_unique<Session>();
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

    void doubtfulEntryStays_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<QByteArray>("event");
        for (const char* const way : {"trash", "undo of a copy", "undo of a new text file"}) {
            for (const char* const event :
                 {"taken, other file", "taken, no look", "fault, no look", "last look fails", "cannot go back",
                  "cannot go back, no look", "end of the process", "other disk, other file", "other disk, no look",
                  "both names, fault", "both names, taken", "both names, other disk"}) {
                QTest::addRow("%s: %s", way, event) << QByteArray(way) << QByteArray(event);
            }
        }
    }

    /// Nobody can tell the user for sure that the entry is in the trash. After a restart, the list
    /// has it, with its old place for other programs too, and "Empty trash" deletes only the others.
    void doubtfulEntryStays()
    {
        QFETCH(QByteArray, way);
        QFETCH(QByteArray, event);
        QVERIFY(put(at("sure"), "sure"));
        ENDS(wait((*m_actions)->moveToTrash({"sure"}, idsOf({"sure"}))), NoError);
        makeEntry(way);
        const bool isTaken = event.startsWith("taken");
        const bool isStuck = event.startsWith("cannot go back");
        const bool isOther = isStuck || event.endsWith("other file");
        const bool isBoth = event.startsWith("both names");
        const int fault = isTaken || event == "both names, taken" ? EEXIST : event.contains("other disk") ? EXDEV : EIO;
        const QByteArray atTheEnd = from("trash at the end");
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2") {
                ++moves;
                if (moves == 1 && isOther) {
                    putAnother(at("a"), "theirs");
                }
                if (moves == 1 && isBoth) {
                    ::link(at("a").constData(), trashed("a").constData());
                    return fault;
                }
                if (moves == 1 && (isTaken || event == "fault, no look" || event.startsWith("other disk"))) {
                    ::rename(at("a").constData(), trashed("a").constData());
                    return fault;
                }
                return moves > 1 && isStuck ? EIO : 0;
            }
            if (moves == 0 || !isTrashLook(call)) {
                return 0;
            }
            if (event == "end of the process" && !exists(atTheEnd)) {
                std::filesystem::copy(trash().toStdString(), atTheEnd.toStdString(),
                                      std::filesystem::copy_options::recursive);
            }
            return event == "last look fails" || (event.endsWith("no look") && (!isStuck || moves > 1)) ? EIO : 0;
        });
        const FileActionResult result = moveAway(way);
        FileCalls::setHook({});
        if (event == "end of the process") {
            clear(trash());
            QVERIFY(::rename(atTheEnd.constData(), trash().constData()) == 0);
        } else if (event != "last look fails" || way != "trash") {
            QVERIFY(result.error != FileActionError::NoError);
            QVERIFY2(result.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(result.reason));
            // The name in the trash is not taken, and there is a trash.
            QVERIFY(fault == EIO || result.error == FileActionError::OtherError);
        }
        if (way == "trash" && !result.failures.isEmpty()) {
            // Only a look that found it there leaves no doubt.
            QCOMPARE(result.failures[0].canBeInTrash, !isStuck || event.endsWith("no look"));
            // Nothing was replaced.
            QCOMPARE(result.failures[0].replacedAt, QByteArray());
            QCOMPARE(result.failures[0].replacedState, ReplacedState::NotTold);
        }
        QCOMPARE(names(trash() + "/files"), (List{"a", "sure"}));
        QCOMPARE(content(trashed("a")), QByteArray(isOther ? "theirs" : ""));
        const QByteArray origin = content(info("a"));
        QCOMPARE(knownLines(origin).size(), 3);
        QCOMPARE(knownLines(origin)[1], "Path=" + at("a"));

        restart();
        const FileActionResult list = wait((*m_actions)->listTrash());
        QCOMPARE(list.count, 2);
        const FileActionResult emptied = wait((*m_actions)->emptyTrash(list.id));
        QCOMPARE(names(trash() + "/files"), List{"a"});
        QCOMPARE(content(trashed("a")), QByteArray(isOther ? "theirs" : ""));
        QCOMPARE(content(info("a")), origin);
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(emptied.failures[0].fileName, QByteArray("a"));
        QVERIFY(!emptied.failures[0].isPartial);
        QVERIFY(emptied.failures[0].isUnsure);
        QVERIFY(emptied.failures[0].isInTrash);
        QVERIFY2(emptied.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(emptied.reason));
        // It stays an entry of the trash.
        QCOMPARE(wait((*m_actions)->listTrash()).count, 1);
    }

    void sureEntryIsAsBefore_data()
    {
        QTest::addColumn<QByteArray>("event");
        for (const char* const event : {"no fault", "taken, seen", "fault, seen", "other disk, seen"}) {
            QTest::newRow(event) << QByteArray(event);
        }
    }

    /// A look proves the move. The info file has only the lines of the specification, and the
    /// entry goes with the others.
    void sureEntryIsAsBefore()
    {
        QFETCH(QByteArray, event);
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([event](const Call& call) {
            if (call.function != "renameat2" || event == "no fault") {
                return 0;
            }
            ::rename(at("a").constData(), trashed("a").constData());
            return event == "taken, seen" ? EEXIST : event == "fault, seen" ? EIO : EXDEV;
        });
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook({});
        const QByteArray text = content(info("a"));
        QVERIFY(text.endsWith('\n'));
        QCOMPARE(knownLines(text).join('\n') + '\n', text);
        QCOMPARE(knownLines(text).size(), 3);
        restart();
        ENDS(m_actions->actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
    }

    void doubtfulEntryAtAHiddenName_data()
    {
        QTest::addColumn<bool>("isSameFile");
        QTest::addColumn<bool>("isEnd");
        QTest::newRow("another file, no way back") << false << false;
        QTest::newRow("another file, end of the process") << false << true;
        QTest::newRow("the same file, no way back") << true << false;
        QTest::newRow("the same file, end of the process") << true << true;
    }

    /// While "Empty trash" gives a sure entry its hidden name, the entry leaves the trash, and a
    /// doubtful one takes its name. That one must not get the info file of the sure one.
    void doubtfulEntryAtAHiddenName()
    {
        QFETCH(bool, isSameFile);
        QFETCH(bool, isEnd);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        const QByteArray text = content(info("a"));
        const FileActionResult list = wait((*m_actions)->listTrash());
        QCOMPARE(list.count, 1);
        const QByteArray atTheEnd = from("trash at the end");
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && ++moves == 1) {
                if (!isSameFile) {
                    putAnother(trashed("a"), "theirs");
                }
                putAnother(info("a"), text + "X-Phosphor-Unsure=true\n");
            } else if (call.function == "renameat2") {
                return ENOSPC;
            } else if (isEnd && moves == 1 && !exists(atTheEnd)) {
                std::filesystem::copy(trash().toStdString(), atTheEnd.toStdString(),
                                      std::filesystem::copy_options::recursive);
            }
            return 0;
        });
        wait((*m_actions)->emptyTrash(list.id));
        FileCalls::setHook({});
        if (isEnd) {
            clear(trash());
            QVERIFY(::rename(atTheEnd.constData(), trash().constData()) == 0);
        }
        const List left = names(trash() + "/files");
        QCOMPARE(left.size(), 1);
        QVERIFY(left[0].startsWith(".phosphor-"));

        restart();
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), left);
        QCOMPARE(content(trashed(left[0])), QByteArray(isSameFile ? "text" : "theirs"));
    }

    void infoFileThatTheDiskHides_data()
    {
        QTest::addColumn<int>("error");
        QTest::newRow("it is not there") << ENOENT;
        QTest::newRow("no right to read it") << EACCES;
    }

    /// The look finds the info file, but the disk does not open it.
    void infoFileThatTheDiskHides()
    {
        QFETCH(int, error);
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook([error](const Call& call) {
            return call.function == "openat" && call.from == "a.trashinfo" ? error : 0;
        });
        const FileActionResult emptied = m_actions->actions.empty();
        FileCalls::setHook({});
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("text"));
    }

    /// The right entry is in the trash after a fault, but it can also be at its old name.
    void noLookAtTheOldName()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([hasMoved = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                hasMoved = true;
                ::link(at("a").constData(), trashed("a").constData());
                return EIO;
            }
            return hasMoved && call.function == "statx" && call.from == "a" && call.folder == desktop() ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        FileCalls::setHook({});
        QVERIFY2(result.reason.contains(QString::fromUtf8(trashed("a"))), qPrintable(result.reason));
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), List{"a"});
    }

    /// The library does not read such a file, so nobody can tell if the entry is doubtful.
    void hugeInfoFile()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        QVERIFY(put(info("a"), content(info("a")) + QByteArray(70 * 1024, 'x')));
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("text"));
    }

    /// The undo knows the entry, so it brings a doubtful one back too.
    void undoOfADoubtfulEntry()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([hasMoved = false](const Call& call) mutable {
            hasMoved = hasMoved || call.function == "renameat2";
            return hasMoved && isTrashLook(call) ? EIO : 0;
        });
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook({});
        ENDS(wait((*m_actions)->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
    }

    /// The disk does not take the last change of the info file. Then the entry stays doubtful,
    /// which costs no file.
    void infoFileThatCannotChange()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "ftruncate" ? EIO : 0;
        });
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook({});
        QCOMPARE(knownLines(content(info("a"))).size(), 3);
        QCOMPARE(m_actions->actions.empty().failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("text"));
    }

    /// Nobody can tell if the entry is doubtful, so it stays for this time.
    void infoFileThatCannotBeRead()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.from == "a.trashinfo" ? EIO : 0;
        });
        const FileActionResult emptied = m_actions->actions.empty();
        FileCalls::setHook({});
        QCOMPARE(emptied.failures.size(), 1);
        QCOMPARE(content(trashed("a")), QByteArray("text"));
        QVERIFY(exists(info("a")));
        ENDS(m_actions->actions.empty(), NoError);
        QCOMPARE(names(trash() + "/files"), List());
    }

    /// The look at the name in the trash fails before the move. An older entry can be there, so
    /// nothing moves.
    void noLookBeforeTheMove()
    {
        QVERIFY(put(at("a"), "text"));
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            moves += call.function == "renameat2" ? 1 : 0;
            return isTrashLook(call) ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"})));
        FileCalls::setHook({});
        ENDS(result, OtherError);
        QCOMPARE(moves, 0);
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(names(trash() + "/files") + names(trash() + "/info"), List());
    }

    /// The undo brought another file back, and the look into the trash fails after it. The result
    /// must not say that an entry is in the trash.
    void noLookAfterAnotherFileCameBack()
    {
        QVERIFY(put(at("a"), "text"));
        ENDS(wait((*m_actions)->moveToTrash({"a"}, idsOf({"a"}))), NoError);
        FileCalls::setHook([hasMoved = false](const Call& call) mutable {
            if (call.function == "renameat2") {
                hasMoved = true;
                putAnother(trashed("a"), "theirs");
            }
            return hasMoved && isTrashLook(call) ? EIO : 0;
        });
        const FileActionResult result = wait((*m_actions)->undo());
        FileCalls::setHook({});
        ENDS(result, ChangedSince);
        QCOMPARE(content(at("a")), QByteArray("theirs"));
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(!result.failures[0].isInTrash);
        QVERIFY2(!result.reason.contains(QLatin1String("in the trash as")), qPrintable(result.reason));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashDoubtTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashdoubt.moc"
