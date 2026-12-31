// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A copy and a move into a folder icon: a folder on the desktop, or a link to one.

#include "transfertest.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

const char* const kWays[] = {"copy", "move", "copy paths", "move paths"};

bool isMove(const QByteArray& way)
{
    return way.startsWith("move");
}

bool hasPaths(const QByteArray& way)
{
    return way.endsWith("paths");
}

/// The place of the sources: the desktop, or for paths a folder of another program.
QByteArray source(const QByteArray& way, const QByteArray& name)
{
    return hasPaths(way) ? from(name) : at(name);
}

/// The folder behind the link icon.
QByteArray place(const QByteArray& name = {})
{
    return root() + "/place" + (name.isEmpty() ? "" : "/") + name;
}

/// The names in the folder of the sources, without the icon.
List sources(const QByteArray& way)
{
    List list = names(hasPaths(way) ? from() : desktop());
    list.removeAll("Icon");
    return list;
}

/// Another program moves the folder away, and possibly makes a new one at its path, or deletes it.
void change(const QByteArray& folder, const QByteArray& how)
{
    if (how == "deleted") {
        clear(folder);
        return;
    }
    ::rename(folder.constData(), QByteArray(root() + "/gone").constData());
    if (how == "replaced") {
        putFolder(folder);
    }
}

} // namespace

class IntoFolderTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    quint64 start(const QByteArray& way, const List& list, const QByteArray& folder, const QString& id)
    {
        FileActions& actions = *m_actions->actions;
        if (hasPaths(way)) {
            return isMove(way) ? actions.movePathsInto(pathsOf(list), folder, id)
                               : actions.copyPathsInto(pathsOf(list), folder, id);
        }
        return isMove(way) ? actions.moveInto(list, idsOf(list), folder, id) : actions.copyInto(list, folder, id);
    }
    quint64 start(const QByteArray& way, const List& list)
    {
        return start(way, list, "Icon", idOf("Icon"));
    }
    FileActionResult wait(quint64 id)
    {
        return m_actions->actions.wait(id);
    }
    FileActionResult undo()
    {
        return wait((*m_actions)->undo());
    }
    /// The icon is a folder, or a link to `place()`. Gives the path of the folder.
    static QByteArray makeIcon(bool isLink)
    {
        const bool isMade = isLink ? putFolder(place()) && putLink(at("Icon"), place()) : putFolder(at("Icon"));
        return isMade ? isLink ? place() : at("Icon") : QByteArray();
    }
    static void addWays()
    {
        QTest::addColumn<QByteArray>("way");
        for (const char* const way : kWays) {
            QTest::newRow(way) << QByteArray(way);
        }
    }
    static void addWaysAndIcons()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isLink");
        for (const char* const way : kWays) {
            QTest::addRow("%s, folder", way) << QByteArray(way) << false;
            QTest::addRow("%s, link", way) << QByteArray(way) << true;
        }
    }
    static void addChanges()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isLink");
        QTest::addColumn<QByteArray>("how");
        for (const char* const way : kWays) {
            for (const char* const how : {"moved", "replaced", "deleted"}) {
                QTest::addRow("%s, folder, %s", way, how) << QByteArray(way) << false << QByteArray(how);
                QTest::addRow("%s, link, %s", way, how) << QByteArray(way) << true << QByteArray(how);
            }
        }
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        clear(place());
        clear(root() + "/gone");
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
        clear(place());
        clear(root() + "/gone");
        clear(desktop());
    }

    // ── The way there and back ─────────────────────────────────────────────

    void intoTheIcon_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<QByteArray>("link");
        QTest::addColumn<bool>("isOtherDisk");
        for (const char* const way : kWays) {
            for (const char* const link : {"", "/place", "../place"}) {
                for (const bool isOtherDisk : {false, true}) {
                    const char* const kind = *link == 0 ? "folder" : *link == '/' ? "link" : "relative link";
                    QTest::addRow("%s, %s%s", way, kind, isOtherDisk ? ", other disk" : "")
                        << QByteArray(way) << QByteArray(link) << isOtherDisk;
                }
            }
        }
    }

    void intoTheIcon()
    {
        QFETCH(QByteArray, way);
        QFETCH(QByteArray, link);
        QFETCH(bool, isOtherDisk);
        // The desktop folder can be deeper than one level, so the relative text counts the levels.
        QByteArray text = link;
        if (link.startsWith('/')) {
            text = place();
        } else if (!link.isEmpty()) {
            text = QFile::encodeName(QDir(QFile::decodeName(desktop())).relativeFilePath(QFile::decodeName(place())));
        }
        QVERIFY(link.isEmpty() ? putFolder(at("Icon")) : putFolder(place()) && putLink(at("Icon"), text));
        const QByteArray folder = link.isEmpty() ? at("Icon") : place();
        QVERIFY(put(source(way, "caf\xE9"), "a") && putFolder(source(way, "b")) && put(source(way, "b/x"), "x"));
        if (isOtherDisk) {
            FileCalls::setDisks({{folder, 77}});
        }
        const FileActionResult result = wait(start(way, {"caf\xE9", "b"}));
        ENDS(result, NoError);
        QCOMPARE(result.action, isMove(way) ? FileAction::Move : FileAction::Copy);
        QCOMPARE(result.fileNames, (List{"caf\xE9", "b"}));
        QCOMPARE(names(folder), (List{"b", "caf\xE9"}));
        QCOMPARE(content(folder + "/b/x"), QByteArray("x"));
        QCOMPARE(sources(way), isMove(way) ? List() : (List{"b", "caf\xE9"}));
        // The other disk of the test has no trash, so the copies stay there.
        const bool canGo = isMove(way) || !isOtherDisk;
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == (canGo ? FileActionError::NoError : FileActionError::NoTrash),
                 qPrintable(undone.reason));
        QCOMPARE(names(folder), canGo ? List() : (List{"b", "caf\xE9"}));
        QCOMPARE(sources(way), (List{"b", "caf\xE9"}));
        QCOMPARE(content(source(way, "b/x")), QByteArray("x"));
    }

    void aLinkToTheHome_data()
    {
        addWays();
    }
    void aLinkToTheHome()
    {
        QFETCH(QByteArray, way);
        const QByteArray home = QFile::encodeName(QDir::homePath());
        QVERIFY(putLink(at("Icon"), home) && put(source(way, "to-home"), "a"));
        ENDS(wait(start(way, {"to-home"})), NoError);
        QCOMPARE(content(home + "/to-home"), QByteArray("a"));
        clear(home + "/to-home");
    }

    /// As `copyHere()` and `moveHere()`.
    void aLinkToTheDesktop_data()
    {
        addWays();
    }
    void aLinkToTheDesktop()
    {
        QFETCH(QByteArray, way);
        QVERIFY(putLink(at("Icon"), desktop()) && put(source(way, "a"), "a"));
        const FileActionResult result = wait(start(way, {"a"}));
        ENDS(result, NoError);
        QVERIFY(m_actions->conflicts.isEmpty());
        const bool isSkipped = way == "move";
        QCOMPARE(result.skipped, isSkipped ? List{"a"} : List());
        QCOMPARE(names(desktop()), way == "copy" ? (List{"Icon", "a", "a 2"}) : (List{"Icon", "a"}));
        QCOMPARE((*m_actions)->canUndo(), !isSkipped);
    }

    /// The same as for the path of the trash.
    void aLinkIntoTheTrash_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::newRow("copy") << QByteArray("copy");
        QTest::newRow("move") << QByteArray("move");
    }
    void aLinkIntoTheTrash()
    {
        QFETCH(QByteArray, way);
        const QByteArray files = trash() + "/files";
        QVERIFY(putFolder(files) && putFolder(trash() + "/info") && put(at("a"), "a"));
        const FileActionResult byPath =
            wait(isMove(way) ? (*m_actions)->moveTo({"a"}, idsOf({"a"}), files) : (*m_actions)->copyTo({"a"}, files));
        const List pathNames = names(files);
        const List pathInfos = names(trash() + "/info");
        const bool isPathSource = exists(at("a"));
        m_actions = std::make_unique<Session>();
        clear(trash());
        QVERIFY(putFolder(files) && putFolder(trash() + "/info") && put(at("a"), "a") && putLink(at("Icon"), files));
        const FileActionResult byLink = wait(start(way, {"a"}));
        QCOMPARE(byLink.error, byPath.error);
        QCOMPARE(byLink.reason, byPath.reason);
        QCOMPARE(byLink.fileNames, byPath.fileNames);
        QCOMPARE(byLink.failures, byPath.failures);
        QCOMPARE(names(files), pathNames);
        QCOMPARE(names(trash() + "/info"), pathInfos);
        QCOMPARE(exists(at("a")), isPathSource);
    }

    /// The link itself is copied, and not the folder behind it.
    void theIconOfALinkIntoItsFolder()
    {
        QVERIFY(!makeIcon(true).isEmpty());
        ENDS(wait(start("copy", {"Icon"})), NoError);
        QCOMPARE(linkText(place("Icon")), place());
        QCOMPARE(names(place()), List{"Icon"});
    }

    // ── What the user saw ──────────────────────────────────────────────────

    void whatIsNotTheFolder_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<QByteArray>("now");
        QTest::addColumn<FileActionError>("error");
        QTest::addColumn<FolderState>("state");
        using enum FileActionError;
        for (const char* const way : kWays) {
            const auto add = [way](const char* now, FileActionError error, FolderState state = FolderState::Ready) {
                QTest::addRow("%s, %s", way, now) << QByteArray(way) << QByteArray(now) << error << state;
            };
            add("another folder", ChangedSince);
            add("a link to the folder", ChangedSince);
            add("another link", ChangedSince);
            add("another file", ChangedSince);
            add("no id", ChangedSince);
            add("a wrong id", ChangedSince);
            add("nothing", FolderUnusable, FolderState::Missing);
            add("a file", FolderUnusable, FolderState::NotAFolder);
            add("a link to a file", FolderUnusable, FolderState::NotAFolder);
            add("a dangling link", FolderUnusable, FolderState::Missing);
            add("a link to itself", FolderUnusable, FolderState::Missing);
        }
    }

    /// Nothing changes, and the result has one error for the whole call.
    void whatIsNotTheFolder()
    {
        QFETCH(QByteArray, way);
        QFETCH(QByteArray, now);
        QFETCH(FileActionError, error);
        QFETCH(FolderState, state);
        QVERIFY(put(source(way, "a"), "a") && put(source(way, "b"), "b"));
        QVERIFY(!makeIcon(now == "another link").isEmpty());
        QString id = idOf("Icon");
        const auto keepAway = [] {
            ::rename(at("Icon").constData(), QByteArray(root() + "/gone").constData());
        };
        if (now == "another folder") {
            change(at("Icon"), "replaced");
        } else if (now == "a link to the folder") {
            keepAway();
            QVERIFY(putLink(at("Icon"), root() + "/gone"));
        } else if (now == "another link") {
            keepAway(); // the new link has the same target
            QVERIFY(putLink(at("Icon"), place()));
        } else if (now == "another file") {
            keepAway();
            QVERIFY(put(at("Icon"), "precious"));
        } else if (now == "no id") {
            id.clear();
        } else if (now == "a wrong id") {
            id = QStringLiteral("no id");
        } else {
            clear(at("Icon"));
            if (now == "a file") {
                QVERIFY(put(at("Icon"), "precious"));
            } else if (now == "a link to a file") {
                QVERIFY(put(from("file"), "precious") && putLink(at("Icon"), from("file")));
            } else if (now == "a dangling link") {
                QVERIFY(putLink(at("Icon"), "nowhere"));
            } else if (now == "a link to itself") {
                QVERIFY(putLink(at("Icon"), "Icon"));
            }
            id = now == "nothing" ? id : idOf("Icon");
        }
        const List before = names(hasPaths(way) ? from() : desktop());
        const FileActionResult result = wait(start(way, {"a", "b"}, "Icon", id));
        QVERIFY2(result.error == error, qPrintable(result.reason));
        QCOMPARE(result.folderState, state);
        QVERIFY(result.failures.isEmpty() && result.fileNames.isEmpty() && result.skipped.isEmpty());
        QCOMPARE(names(hasPaths(way) ? from() : desktop()), before);
        QCOMPARE(content(source(way, "a")), QByteArray("a"));
        QVERIFY(names(place()).isEmpty() && names(root() + "/gone").isEmpty());
        QVERIFY(!(*m_actions)->canUndo());
    }

    void namesThatAreNoIcon()
    {
        QVERIFY(put(at("a"), "a") && putFolder(at("in/deep")));
        for (const QByteArray& name : {QByteArray(), QByteArray("."), QByteArray(".."), QByteArray("in/deep")}) {
            const FileActionResult result = wait(start("copy", {"a"}, name, idOf(name)));
            ENDS(result, InvalidName);
            QCOMPARE(result.nameError,
                     name.isEmpty()             ? FileNameError::Empty
                         : name.startsWith('.') ? FileNameError::IsDotOrDotDot
                                                : FileNameError::HasSlash);
            QVERIFY(result.failures.isEmpty());
        }
        QCOMPARE(names(desktop()), (List{"a", "in"}));
        QCOMPARE(names(at("in/deep")), List());
    }

    /// Earlier actions hold the call. The icon that counts is the one at the start of the work.
    void anotherIconWhileTheCallWaits_data()
    {
        addWaysAndIcons();
    }
    void anotherIconWhileTheCallWaits()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QVERIFY(!makeIcon(isLink).isEmpty() && put(source(way, "a"), "a"));
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "mkdirat";
        });
        const quint64 first = (*m_actions)->makeFolder(QStringLiteral("first"));
        const quint64 id = start(way, {"a"});
        const bool isReached = waitFor(gate.reached);
        ::rename(at("Icon").constData(), QByteArray(root() + "/gone").constData());
        const bool isPut =
            isLink ? putFolder(from("other")) && putLink(at("Icon"), from("other")) : putFolder(at("Icon"));
        gate.goOn.release();
        QVERIFY(isReached && isPut);
        ENDS(wait(first), NoError);
        const FileActionResult result = wait(id);
        ENDS(result, ChangedSince);
        QVERIFY(result.failures.isEmpty());
        QCOMPARE(content(source(way, "a")), QByteArray("a"));
        QVERIFY(names(at("Icon")).isEmpty() && names(from("other")).isEmpty() && names(place()).isEmpty());
    }

    /// The target of the link changes after the start. The files and the undo stay with the folder that was open.
    void anotherTargetDuringTheWork_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isOtherDisk");
        for (const char* const way : kWays) {
            QTest::addRow("%s", way) << QByteArray(way) << false;
            QTest::addRow("%s, other disk", way) << QByteArray(way) << true;
        }
    }
    void anotherTargetDuringTheWork()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isOtherDisk);
        const List all{"a", "b", "c"};
        for (const QByteArray& name : all) {
            QVERIFY(put(source(way, name), name));
        }
        QVERIFY(!makeIcon(true).isEmpty() && putFolder(root() + "/gone") && put(root() + "/gone/a", "precious"));
        if (isOtherDisk) {
            FileCalls::setDisks({{place(), 77}});
        }
        Gate gate;
        gate.hold([=, isOpen = false](const Call& call) mutable {
            // The look at the first source after the look at the open target.
            isOpen = isOpen || (call.function == "statx" && call.folder == place());
            return isOpen && call.function == "statx" && call.from == "a";
        });
        const quint64 id = start(way, all);
        const bool isReached = waitFor(gate.reached);
        ::unlink(at("Icon").constData());
        const bool isPut = putLink(at("Icon"), root() + "/gone");
        gate.goOn.release();
        QVERIFY(isReached && isPut);
        const FileActionResult result = wait(id);
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, all);
        QCOMPARE(names(place()), all);
        QCOMPARE(names(root() + "/gone"), List{"a"});
        // The other disk of the test has no trash, so the copies stay there.
        const bool canGo = isMove(way) || !isOtherDisk;
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == (canGo ? FileActionError::NoError : FileActionError::NoTrash),
                 qPrintable(undone.reason));
        QCOMPARE(names(place()), canGo ? List() : all);
        QCOMPARE(sources(way), all);
        QCOMPARE(content(root() + "/gone/a"), QByteArray("precious"));
    }

    // ── The files of a move with paths ─────────────────────────────────────

    void anotherFileWhileTheCallWaits()
    {
        QVERIFY(!makeIcon(false).isEmpty() && put(from("a"), "a") && put(from("b"), "b") && put(from("d"), "d"));
        Gate gate;
        QSemaphore seen;
        // Two threads ask at the same time.
        FileCalls::setHook([&, isHeld = std::make_shared<std::atomic_bool>()](const Call& call) {
            if (call.function == "mkdirat" && !isHeld->exchange(true)) {
                gate.reached.release();
                gate.goOn.acquire();
            }
            if (call.function == "statx" && call.from == "d" && call.folder == from()) {
                seen.release();
            }
            return 0;
        });
        const quint64 first = (*m_actions)->makeFolder(QStringLiteral("first"));
        const quint64 id = start("move paths", {"a", "b", "c", "d"});
        const bool isReached = waitFor(gate.reached) && waitFor(seen);
        if (isReached) {
            FileCalls::waitUntilThreadWaits("file-transfer");
        }
        const bool isPut = putAnother(from("a"), "precious") && put(from("c"), "new");
        gate.goOn.release();
        QVERIFY(isReached && isPut);
        ENDS(wait(first), NoError);
        const FileActionResult result = wait(id);
        ENDS(result, ChangedSince);
        QCOMPARE(result.fileNames, (List{"b", "d"}));
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.failures[0].fileName, from("a"));
        QCOMPARE(result.failures[1].fileName, from("c"));
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.error, FileActionError::ChangedSince);
            QCOMPARE(failure.outcome, FileOutcome::Unchanged);
        }
        QCOMPARE(names(from()), (List{"a", "c"}));
        QCOMPARE(content(from("a")), QByteArray("precious"));
        QCOMPARE(names(at("Icon")), (List{"b", "d"}));
    }

    void anotherFileDuringAQuestion_data()
    {
        QTest::addColumn<bool>("isOtherDisk");
        QTest::addColumn<FileConflictAnswer>("answer");
        for (const bool isOtherDisk : {false, true}) {
            const char* const disk = isOtherDisk ? "other disk" : "one disk";
            QTest::addRow("%s, keep both", disk) << isOtherDisk << FileConflictAnswer::KeepBoth;
            QTest::addRow("%s, replace", disk) << isOtherDisk << FileConflictAnswer::Replace;
        }
    }
    void anotherFileDuringAQuestion()
    {
        QFETCH(bool, isOtherDisk);
        QFETCH(FileConflictAnswer, answer);
        QVERIFY(!makeIcon(false).isEmpty() && put(at("Icon/a"), "old"));
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        if (isOtherDisk) {
            FileCalls::setDisks({{from(), 77}});
        }
        const quint64 id = start("move paths", {"a", "b"});
        const quint64 question = m_actions->conflict(id).question;
        QVERIFY(question != 0 && putAnother(from("a"), "precious") && putAnother(from("b"), "precious too"));
        (*m_actions)->answer(question, answer, true);
        const FileActionResult result = wait(id);
        ENDS(result, ChangedSince);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.fileNames, List());
        QCOMPARE(content(from("a")), QByteArray("precious"));
        QCOMPARE(content(from("b")), QByteArray("precious too"));
        QCOMPARE(names(at("Icon")), List{"a"});
        QCOMPARE(content(at("Icon/a")), QByteArray("old"));
    }

    /// Another program saves the file before each call in turn, after the first look at it.
    void anotherFileDuringTheMove()
    {
        int refusals = 0;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            cleanup();
            init();
            FileCalls::setSkipsSync(true);
            QVERIFY(!makeIcon(false).isEmpty() && put(from("a"), "a"));
            // The move needs no wait then.
            QVERIFY(setTime(from("a"), 1'000'000'000));
            FileCalls::setDisks({{from(), 77}});
            int count = 0;
            bool isSeen = false;
            FileCalls::setHook([&](const Call& call) {
                const int error = errno; // readdir() tells an error only there
                if (isSeen && ++count == number && exists(from("a"))) {
                    putAnother(from("a"), "precious");
                }
                isSeen = isSeen || (call.function == "statx" && call.from == "a" && call.folder == from());
                errno = error;
                return 0;
            });
            const FileActionResult result = wait(start("move paths", {"a"}));
            FileCalls::setHook({});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ": " + result.reason.toUtf8();
            const QByteArray there = exists(at("Icon/a")) ? content(at("Icon/a")) : QByteArray();
            QVERIFY2(there.isEmpty() || there == "a", what.constData());
            const bool isExchanged = content(from("a")) == "precious";
            QVERIFY2(isExchanged || there == "a", what.constData());
            // When the original is replaced after its removal began, the move is complete.
            QVERIFY2(!isExchanged || !there.isEmpty() || result.error == FileActionError::ChangedSince,
                     what.constData());
            refusals += result.error == FileActionError::ChangedSince ? 1 : 0;
        }
        QVERIFY(refusals > 1);
    }

    // ── A folder into itself ───────────────────────────────────────────────

    void aFolderIntoItself_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<QByteArray>("icon");
        QTest::addColumn<bool>("isFirst");
        for (const char* const way : kWays) {
            for (const char* const icon : {"itself", "link to itself", "link below"}) {
                QTest::addRow("%s, %s", way, icon) << QByteArray(way) << QByteArray(icon) << true;
            }
            QTest::addRow("%s, link below, after a file", way) << QByteArray(way) << QByteArray("link below") << false;
        }
    }

    /// The paths go through a link, so no comparison of the bytes shows it.
    void aFolderIntoItself()
    {
        QFETCH(QByteArray, way);
        QFETCH(QByteArray, icon);
        QFETCH(bool, isFirst);
        // The name is taken there, so the question must not come first.
        QVERIFY(putFolder(at("top/in/deep/top")) && putFolder(at("top/top")) && put(at("top/x"), "x"));
        QVERIFY(put(at("file"), "file") && putLink(from("desk"), desktop()));
        QVERIFY(icon == "itself" || putLink(at("Icon"), at(icon == "link below" ? "top/in/deep" : "top")));
        const QByteArray name = icon == "itself" ? "top" : "Icon";
        const QByteArray prefix = hasPaths(way) ? "desk/" : "";
        const List all = isFirst ? List{prefix + "top"} : List{prefix + "file", prefix + "top"};
        int changes = 0;
        FileCalls::setHook([&changes](const Call& call) {
            changes += call.function == "mkdirat" || call.function == "renameat2" || call.function == "linkat"
                    || call.function == "unlinkat"
                ? 1
                : 0;
            return 0;
        });
        const FileActionResult result = wait(start(way, all, name, idOf(name)));
        FileCalls::setHook({});
        ENDS(result, IntoItself);
        QVERIFY(m_actions->conflicts.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QVERIFY(!isFirst || changes == 0);
        QCOMPARE(names(at("top")), (List{"in", "top", "x"}));
        QCOMPARE(names(at("top/in/deep")), isFirst ? List{"top"} : (List{"file", "top"}));
        QVERIFY(names(at("top/in/deep/top")).isEmpty() && names(at("top/top")).isEmpty());
    }

    // ── Where each file is after a change of the folder ────────────────────

    void changedBeforeTheFirstFile_data()
    {
        addChanges();
    }

    /// Case 1 of the README: the folder was open, and no file is in it.
    void changedBeforeTheFirstFile()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QFETCH(QByteArray, how);
        const List all{"a", "b", "c"};
        for (const QByteArray& name : all) {
            QVERIFY(put(source(way, name), name));
        }
        const QByteArray folder = makeIcon(isLink);
        Gate gate;
        gate.hold([=, isOpen = false](const Call& call) mutable {
            isOpen = isOpen || (call.function == "statx" && call.folder == folder);
            return isOpen && call.function == "statx" && call.from == "a";
        });
        const quint64 id = start(way, all);
        const bool isReached = waitFor(gate.reached);
        change(folder, how);
        gate.goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = wait(id);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.fileNames, List());
        QCOMPARE(result.failures.size(), 3);
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.error, FileActionError::FolderUnusable);
            QCOMPARE(failure.targetFolder, how == "deleted" ? TargetFolder::Deleted : TargetFolder::Moved);
            QCOMPARE(failure.outcome, FileOutcome::Unchanged);
            QVERIFY(failure.newName.isEmpty() && failure.hiddenNames.isEmpty());
        }
        for (const QByteArray& name : all) {
            QCOMPARE(content(source(way, name)), name);
        }
        QVERIFY(names(folder).isEmpty() && names(root() + "/gone").isEmpty());
        QVERIFY(!(*m_actions)->canUndo());
    }

    void changedDuringTheCopy_data()
    {
        addChanges();
    }

    /// The change comes at the first byte, and the incomplete copy goes away again.
    void changedDuringTheCopy()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QFETCH(QByteArray, how);
        const QByteArray folder = makeIcon(isLink);
        QVERIFY(put(source(way, "a"), "a"));
        FileCalls::setDisks({{folder, 77}, {root() + "/gone", 77}});
        FileCalls::setHook([folder, how, isDone = false](const Call& call) mutable {
            const bool isWrite =
                call.function == "write" || call.function == "copy_file_range" || call.function == "ioctl";
            if (!isDone && isWrite && call.folder.startsWith(QByteArray(folder + "/.phosphor-"))) {
                isDone = true;
                change(folder, how);
            }
            return 0;
        });
        const FileActionResult result = wait(start(way, {"a"}));
        ENDS(result, FolderUnusable);
        QCOMPARE(result.fileNames, List());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].targetFolder, how == "deleted" ? TargetFolder::Deleted : TargetFolder::Moved);
        QVERIFY(result.failures[0].newName.isEmpty() && result.failures[0].hiddenNames.isEmpty());
        QCOMPARE(content(source(way, "a")), QByteArray("a"));
        QVERIFY(names(folder).isEmpty() && names(root() + "/gone").isEmpty());
    }

    void changedAfterTheFirstFile_data()
    {
        addChanges();
    }

    /// Case 2: the first of 3 is complete, and the change comes during the question about the second one.
    void changedAfterTheFirstFile()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QFETCH(QByteArray, how);
        for (const char* const name : {"a", "b", "c"}) {
            QVERIFY(put(source(way, name), name));
        }
        const QByteArray folder = makeIcon(isLink);
        QVERIFY(put(folder + "/b", "old"));
        const quint64 id = start(way, {"a", "b", "c"});
        const quint64 question = m_actions->conflict(id).question;
        QVERIFY(question != 0);
        change(folder, how);
        (*m_actions)->answer(question, FileConflictAnswer::KeepBoth);
        const FileActionResult result = wait(id);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.failures.size(), 2);
        for (const FileActionFailure& failure : result.failures) {
            QCOMPARE(failure.error, FileActionError::FolderUnusable);
            QCOMPARE(failure.targetFolder, how == "deleted" ? TargetFolder::Deleted : TargetFolder::Moved);
            QCOMPARE(failure.outcome, FileOutcome::Unchanged);
            QVERIFY(failure.newName.isEmpty());
        }
        QCOMPARE(content(source(way, "b")), QByteArray("b"));
        QCOMPARE(content(source(way, "c")), QByteArray("c"));
        QCOMPARE(names(folder), List());
        QCOMPARE(names(root() + "/gone"), how == "deleted" ? List() : (List{"a", "b"}));
        // The undo finds no folder, or another one, and changes nothing.
        const FileActionResult undone = undo();
        QCOMPARE(undone.error, how == "replaced" ? FileActionError::ChangedSince : FileActionError::FolderUnusable);
        QCOMPARE(names(root() + "/gone"), how == "deleted" ? List() : (List{"a", "b"}));
    }

    void changedAfterTheCopy_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<bool>("isLink");
        QTest::addColumn<bool>("isGone");
        for (const char* const way : {"move", "move paths"}) {
            for (const bool isLink : {false, true}) {
                for (const bool isGone : {false, true}) {
                    QTest::addRow("%s, %s, original is %s", way, isLink ? "link" : "folder", isGone ? "gone" : "there")
                        << QByteArray(way) << isLink << isGone;
                }
            }
        }
    }

    /// Cases 3 and 4: the copy of the move has its name. The original is there, or it is gone.
    void changedAfterTheCopy()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QFETCH(bool, isGone);
        const QByteArray folder = makeIcon(isLink);
        const QByteArray original = source(way, "a");
        QVERIFY(put(original, "a"));
        FileCalls::setDisks({{folder, 77}, {root() + "/gone", 77}});
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "fsync" && call.folder == folder) {
                isDone = true;
                change(folder, "replaced");
                if (isGone) {
                    clear(original);
                }
            }
            return 0;
        });
        const FileActionResult result = wait(start(way, {"a"}));
        ENDS(result, SourceKept);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.failures.size(), 1);
        const FileActionFailure& failure = result.failures[0];
        QCOMPARE(failure.outcome, isGone ? FileOutcome::OriginalGone : FileOutcome::BothStay);
        QCOMPARE(failure.isNewComplete, isGone);
        QCOMPARE(failure.targetFolder, TargetFolder::Moved);
        QCOMPARE(failure.newName, QByteArray("a"));
        QCOMPARE(exists(original), !isGone);
        QCOMPARE(content(root() + "/gone/a"), QByteArray("a"));
        QCOMPARE(names(folder), List());
    }

    void aHiddenPartStays_data()
    {
        addWaysAndIcons();
    }

    /// Case 5: the disk is full, and it does not remove the part in the folder that moved.
    void aHiddenPartStays()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        const QByteArray folder = makeIcon(isLink);
        QVERIFY(put(source(way, "a"), "a"));
        FileCalls::setDisks({{folder, 77}, {root() + "/gone", 77}});
        FileCalls::setHook([folder, isMoved = false](const Call& call) mutable {
            const bool isWrite =
                call.function == "write" || call.function == "copy_file_range" || call.function == "ioctl";
            if (isWrite && call.folder.startsWith(QByteArray(folder + "/.phosphor-"))) {
                isMoved = true;
                change(folder, "replaced");
                return ENOSPC;
            }
            if (isWrite && isMoved) {
                return ENOSPC;
            }
            return call.function == "unlinkat" && isMoved && isHidden(call.from) ? EACCES : 0;
        });
        const FileActionResult result = wait(start(way, {"a"}));
        FileCalls::setHook({});
        ENDS(result, DiskFull);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(result.failures[0].targetFolder, TargetFolder::Moved);
        QCOMPARE(result.failures[0].hiddenNames.size(), 1);
        QCOMPARE(result.failures[0].hiddenNames, names(root() + "/gone"));
        QCOMPARE(content(source(way, "a")), QByteArray("a"));
    }

    // ── The undo ───────────────────────────────────────────────────────────

    void undoAfterAChange_data()
    {
        addChanges();
    }

    /// The path of the open folder has another folder, or none. The undo changes nothing.
    void undoAfterAChange()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        QFETCH(QByteArray, how);
        const QByteArray folder = makeIcon(isLink);
        QVERIFY(put(source(way, "a"), "a"));
        ENDS(wait(start(way, {"a"})), NoError);
        change(folder, how);
        QVERIFY(how != "replaced" || put(folder + "/a", "precious"));
        const FileActionResult result = undo();
        QCOMPARE(result.error, how == "replaced" ? FileActionError::ChangedSince : FileActionError::FolderUnusable);
        QVERIFY(result.fileNames.isEmpty());
        QCOMPARE(names(root() + "/gone"), how == "deleted" ? List() : List{"a"});
        QCOMPARE(names(folder), how == "replaced" ? List{"a"} : List());
        QCOMPARE(exists(source(way, "a")), !isMove(way));
    }

    /// The rest of a canceled undo knows its folder too.
    void theRestOfAnUndo()
    {
        const QByteArray folder = makeIcon(false);
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        ENDS(wait(start("move paths", {"a", "b"})), NoError);
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "renameat2" && call.from == "b";
        });
        const quint64 id = (*m_actions)->undo();
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached);
        ENDS(wait(id), Canceled);
        QCOMPARE(names(from()), List{"b"});
        QVERIFY((*m_actions)->canUndo());
        change(folder, "replaced");
        QVERIFY(::link(QByteArray(root() + "/gone/a").constData(), at("Icon/a").constData()) == 0);
        ENDS(undo(), ChangedSince);
        QCOMPARE(names(from()), List{"b"});
        QCOMPARE(names(root() + "/gone"), List{"a"});
        QCOMPARE(names(folder), List{"a"});
    }

    // ── The rules of each copy and move ────────────────────────────────────

    void aNameThatIsTaken_data()
    {
        QTest::addColumn<QByteArray>("way");
        QTest::addColumn<FileConflictAnswer>("answer");
        for (const char* const way : kWays) {
            QTest::addRow("%s, skip", way) << QByteArray(way) << FileConflictAnswer::Skip;
            QTest::addRow("%s, keep both", way) << QByteArray(way) << FileConflictAnswer::KeepBoth;
            QTest::addRow("%s, replace", way) << QByteArray(way) << FileConflictAnswer::Replace;
        }
    }
    void aNameThatIsTaken()
    {
        QFETCH(QByteArray, way);
        QFETCH(FileConflictAnswer, answer);
        const QByteArray folder = makeIcon(true);
        QVERIFY(put(folder + "/a", "old") && put(source(way, "a"), "new"));
        const quint64 id = start(way, {"a"});
        const FileConflict asked = m_actions->conflict(id);
        QCOMPARE(asked.fileName, QByteArray("a"));
        QVERIFY(asked.canReplace);
        (*m_actions)->answer(asked.question, answer);
        const FileActionResult result = wait(id);
        ENDS(result, NoError);
        const bool isSkip = answer == FileConflictAnswer::Skip;
        const bool isReplace = answer == FileConflictAnswer::Replace;
        QCOMPARE(result.skipped, isSkip ? List{hasPaths(way) ? from("a") : "a"} : List());
        QCOMPARE(names(folder), isSkip || isReplace ? List{"a"} : (List{"a", "a 2"}));
        QCOMPARE(content(folder + "/a"), QByteArray(isReplace ? "new" : "old"));
        QCOMPARE(names(trash() + "/files"), isReplace ? List{"a"} : List());
        QCOMPARE(exists(source(way, "a")), isSkip || !isMove(way));
        if (!isSkip) {
            ENDS(undo(), NoError);
            QCOMPARE(names(folder), List{"a"});
            QCOMPARE(content(folder + "/a"), QByteArray("old"));
            QCOMPARE(content(source(way, "a")), QByteArray("new"));
        }
    }

    void aNameThatIsTakenInARace_data()
    {
        addWaysAndIcons();
    }
    void aNameThatIsTakenInARace()
    {
        QFETCH(QByteArray, way);
        QFETCH(bool, isLink);
        const QByteArray folder = makeIcon(isLink);
        QVERIFY(put(source(way, "a"), "new"));
        FileCalls::setHook([folder](const Call& call) {
            if (call.function == "renameat2" && call.to == "a") {
                put(folder + "/a", "precious");
            }
            return 0;
        });
        const FileActionResult result = wait(start(way, {"a"}));
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"a 2"});
        QCOMPARE(content(folder + "/a"), QByteArray("precious"));
        QCOMPARE(content(folder + "/a 2"), QByteArray("new"));
    }

    void aCancel_data()
    {
        addWays();
    }
    void aCancel()
    {
        QFETCH(QByteArray, way);
        const QByteArray folder = makeIcon(true);
        QVERIFY(put(folder + "/b", "old") && put(source(way, "a"), "a") && put(source(way, "b"), "b"));
        const quint64 id = start(way, {"a", "b"});
        QVERIFY(m_actions->conflict(id).question != 0);
        (*m_actions)->cancel(id);
        const FileActionResult result = wait(id);
        ENDS(result, Canceled);
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(names(folder), (List{"a", "b"}));
        QCOMPARE(content(folder + "/b"), QByteArray("old"));
        QCOMPARE(content(source(way, "b")), QByteArray("b"));
        ENDS(undo(), NoError);
        QCOMPARE(names(folder), List{"b"});
        QCOMPARE(content(source(way, "a")), QByteArray("a"));
    }

    /// The disk of the icon is mounted when somebody uses the folder, and the row has the id of the empty folder.
    void aDiskThatIsMountedLater()
    {
        QVERIFY(!makeIcon(false).isEmpty() && put(at("a"), "a"));
        const QString id = idOf("Icon");
        std::atomic<bool> isMounted = false;
        FileCalls::setDiskKind(0x0187); // AUTOFS_SUPER_MAGIC
        FileCalls::setStat([&isMounted](const QByteArray& path, struct statx& info) {
            info.stx_ino += isMounted && path == at("Icon") ? 1'000'000 : 0;
        });
        FileCalls::setHook([&isMounted](const Call& call) {
            // Only a call that asks for a folder mounts the disk.
            const bool isIcon = call.from == "Icon" || call.from == at("Icon");
            isMounted = isMounted || (call.function == "openat" && isIcon && (call.flags & O_DIRECTORY) != 0);
            return 0;
        });
        const FileActionResult result = wait(start("copy", {"a"}, "Icon", id));
        ENDS(result, NoError);
        QVERIFY(isMounted);
        QCOMPARE(names(at("Icon")), List{"a"});
    }

    void theEndWhileTheCallWaits_data()
    {
        QTest::addColumn<bool>("isCancel");
        QTest::newRow("end of the program") << false;
        QTest::newRow("cancel") << true;
    }

    /// The call still waits for an earlier action, and its thread has looked at the file.
    void theEndWhileTheCallWaits()
    {
        QFETCH(bool, isCancel);
        QVERIFY(!makeIcon(false).isEmpty() && put(from("a"), "a"));
        Gate gate;
        QSemaphore seen;
        // Two threads ask at the same time.
        FileCalls::setHook([&, isHeld = std::make_shared<std::atomic_bool>()](const Call& call) {
            if (call.function == "mkdirat" && !isHeld->exchange(true)) {
                gate.reached.release();
                gate.goOn.acquire();
            }
            if (call.function == "statx" && call.from == "a" && call.folder == from()) {
                seen.release();
            }
            return 0;
        });
        (*m_actions)->makeFolder(QStringLiteral("first"));
        const quint64 id = start("move paths", {"a"});
        const bool isReached = waitFor(gate.reached) && waitFor(seen);
        if (isCancel) {
            (*m_actions)->cancel(id);
            gate.goOn.release();
            const FileActionResult result = wait(id);
            QVERIFY(isReached);
            ENDS(result, Canceled);
            QVERIFY(result.fileNames.isEmpty());
        } else {
            m_actions.reset(); // waits 500 ms for the held one
            gate.goOn.release();
            QVERIFY(isReached && FileCalls::waitForThreads());
        }
        QCOMPARE(content(from("a")), QByteArray("a"));
        QCOMPARE(names(at("Icon")), List());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    IntoFolderTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_intofolder.moc"
