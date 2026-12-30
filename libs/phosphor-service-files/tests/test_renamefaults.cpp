// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A disk that stops a rename between the two names, or does it and then refuses the look at the
// new name. Each hidden name that stays must be told, and no file is lost.

#include "transfertest.h"

#include <QCoreApplication>

#include <memory>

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
    return names(desktop()) + names(from()) + names(trash() + "/files");
}

bool tells(const FileActionResult& result, const QByteArray& name)
{
    bool isTold = result.reason.contains(QString::fromUtf8(name)) || result.hiddenNames.contains(name);
    for (const FileActionFailure& failure : result.failures) {
        isTold = isTold || failure.hiddenNames.contains(name) || failure.reason.contains(QString::fromUtf8(name));
    }
    return isTold;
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
        QTest::addColumn<bool>("hasBoth");
        for (const bool hasBoth : {false, true}) {
            const char* const text = hasBoth ? "both names" : "no look";
            for (const char* const way :
                 {"rename", "change of case", "folder", "link", "copy", "move", "other disk", "trash"}) {
                QTest::addRow("%s, %s", way, text) << QByteArray(way) << false << hasBoth;
                QTest::addRow("undo: %s, %s", way, text) << QByteArray(way) << true << hasBoth;
            }
            QTest::addRow("empty the trash, %s", text) << QByteArray("empty") << false << hasBoth;
        }
    }

    /// Each rename of an action in turn.
    void hiddenNameIsTold()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isUndo);
        QFETCH(bool, hasBoth);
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
                        unseen.clear();
                        return EIO;
                    }
                    // Only a rename in one folder. A folder can have only one name.
                    const bool isInside = isHidden(call.from) || isHidden(call.to);
                    const bool isHalf = hasBoth && call.function == "renameat2" && isInside && ++count == number
                        && ::link(QByteArray(call.folder + '/' + call.from).constData(),
                                  QByteArray(call.folder + '/' + call.to).constData())
                            == 0;
                    return isHalf ? EIO : 0;
                });
                FileCalls::setRenameFault([&](const Call& call) {
                    if (hasBoth || ++count != number) {
                        return 0;
                    }
                    unseen = call.to;
                    return EIO;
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
            QVERIFY2(way == "empty" || hasText(), what.constData());
            isEnd = count < number;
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
