// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The rename, the trash and the move act only on the file that the user saw. The tests
// play another program that saves a file with a new one in its place.

#include "transfertest.h"

#include <PhosphorServiceFiles/DesktopFolderModel.h>
#include <PhosphorServiceFiles/NodeId.h>

#include <QCoreApplication>
#include <QFile>
#include <QHashFunctions>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

// Not in the namespace without a name, because lambdas of the class hold them.
enum class Act : quint8 {
    Rename,
    Trash,
    Move,
    MoveToOtherDisk,
};

enum class Kind : quint8 {
    File,
    Folder,
    Link,
};

namespace {

const FileTestGuard* s_guard = nullptr;

/// A folder that never changes. Each watch is on it while it is set, so no change starts
/// a scan. A network disk tells nothing either.
std::atomic<const char*> s_quietFolder = nullptr;

/// The path that an action gives to the entry "a" of the desktop folder.
QByteArray newPath(Act act)
{
    return act == Act::Rename ? at("b") : act == Act::Trash ? trashed("a") : from("a");
}

/// For `FileCalls::setStat()`: a disk that gives each name its own inode number, as some
/// FUSE disks do. An open file has the number of its present name.
void numberNames(const QByteArray& path, struct statx& info)
{
    if (path.startsWith(QByteArray(desktop() + '/'))) {
        info.stx_ino = qHashMulti(1, path, info.stx_ino) | 1U;
    }
}

QByteArray bornText(const QByteArray& path)
{
    struct statx info = {};
    ::statx(AT_FDCWD, path.constData(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &info);
    return QByteArray::number(qint64(info.stx_btime.tv_sec)) + '.' + QByteArray::number(info.stx_btime.tv_nsec);
}

bool putKind(Kind kind, const QByteArray& path, const QByteArray& text)
{
    return kind == Kind::File ? put(path, text)
        : kind == Kind::Link  ? putLink(path, text)
                              : putFolder(path) && put(path + "/file", text);
}

QByteArray textOfKind(Kind kind, const QByteArray& path)
{
    return kind == Kind::File ? content(path) : kind == Kind::Link ? linkText(path) : content(path + "/file");
}

/// All that a wrong action could change.
struct Places
{
    List desktopNames = names(desktop());
    List sourceNames = names(from());
    List trashNames = names(trash() + "/files");
    List infoNames = names(trash() + "/info");
    QByteArray text = content(at("a"));

    [[nodiscard]] bool operator==(const Places&) const = default;
};

} // namespace

extern "C" __attribute__((visibility("default"))) int inotify_add_watch(int queue, const char* path,
                                                                        uint32_t mask) noexcept
{
    static auto* const call =
        reinterpret_cast<int (*)(int, const char*, uint32_t)>(::dlsym(RTLD_NEXT, "inotify_add_watch"));
    const char* const quiet = s_quietFolder;
    return call(queue, quiet ? quiet : path, mask);
}

class FileIdTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    quint64 start(Act act, const List& files, const QStringList& ids)
    {
        FileActions& actions = *m_actions->actions;
        switch (act) {
        case Act::Rename:
            return actions.rename(files.constFirst(), ids.value(0), QStringLiteral("b"));
        case Act::Trash:
            return actions.moveToTrash(files, ids);
        default:
            return actions.moveTo(files, ids, from());
        }
    }

    FileActionResult run(Act act, const QString& id)
    {
        return m_actions->actions.wait(start(act, {"a"}, {id}));
    }

    static void addActs()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("rename") << Act::Rename;
        QTest::newRow("trash") << Act::Trash;
        QTest::newRow("move") << Act::Move;
        QTest::newRow("move to another disk") << Act::MoveToOtherDisk;
    }

    static void setDisk(Act act)
    {
        if (act == Act::MoveToOtherDisk) {
            FileCalls::setDisks({{from(), 77}});
        }
    }

    static QString idIn(const DesktopFolderModel& model, const QByteArray& name)
    {
        return model.data(model.index(model.rowOf(name)), DesktopFolderModel::FileIdRole).toString();
    }

    static bool waitForId(const DesktopFolderModel& model, const QByteArray& name)
    {
        return QTest::qWaitFor(
            [&] {
                return model.rowOf(name) >= 0 && idIn(model, name) == idOf(name);
            },
            kTimeoutMs);
    }

    /// Runs `act` one time, when the action gives the entry "a" its new place.
    static void beforeTheAction(std::function<void()> act, const QByteArray& name = "a")
    {
        FileCalls::setHook([act = std::move(act), name, isDone = false](const Call& call) mutable {
            if (call.function == "renameat2" && call.from == name && !std::exchange(isDone, true)) {
                act();
            }
            return 0;
        });
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        s_guard->resetDesktop();
        s_guard->removeTrash();
        clear(from());
        clear(root() + "/quiet");
        QVERIFY(putFolder(from()));
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        s_quietFolder = nullptr;
    }

    // ── The text of an id ──────────────────────────────────────────────────

    void textIsExact()
    {
        constexpr quint64 maxInode = std::numeric_limits<quint64>::max();
        for (const NodeId id : {NodeId{8, 1, 42, 1'700'000'000'123'456'789}, NodeId{0, 0, 1, 0},
                                NodeId{std::numeric_limits<quint32>::max(), std::numeric_limits<quint32>::max(),
                                       maxInode, std::numeric_limits<qint64>::max()},
                                NodeId{0, 45, maxInode - 1, std::numeric_limits<qint64>::min()}}) {
            const auto read = nodeIdFromText(toText(id));
            QVERIFY2(read && *read == id, qPrintable(toText(id)));
        }
        QCOMPARE(toText({}), QString());
        QCOMPARE(toText({8, 1, 0, 5}), QString());
    }

    void otherTextIsNoId_data()
    {
        QTest::addColumn<QString>("text");
        for (const char* const text : {"",
                                       ":::",
                                       "undefined",
                                       "null",
                                       "NaN",
                                       "[object ArrayBuffer]",
                                       "8:1:42",
                                       "8:1:42:0:0",
                                       "8:1:0:0",
                                       " 8:1:42:0",
                                       "8:1:42:0 ",
                                       "8:1:42:0\n",
                                       "08:1:42:0",
                                       "+8:1:42:0",
                                       "-8:1:42:0",
                                       "8:1:42:-0",
                                       "8:1:4.2e1:0",
                                       "8:1:0x2a:0",
                                       "8:1:42:",
                                       "4294967296:1:42:0",
                                       "8:1:18446744073709551616:0",
                                       "8:1:42:9223372036854775808",
                                       "8:1:42:0,8:1:42:0"}) {
            QTest::newRow(text) << QString::fromLatin1(text);
        }
        QTest::newRow("a zero at the end") << QString(QStringLiteral("8:1:42:0") + QChar(0));
        QTest::newRow("other digits") << QStringLiteral("8:1:\u0664\u0662:0");
    }

    void otherTextIsNoId()
    {
        QFETCH(QString, text);
        QVERIFY(!nodeIdFromText(text));
    }

    // ── What the user saw ──────────────────────────────────────────────────

    void modelGivesTheId()
    {
        QVERIFY(put(at("a"), "text") && putFolder(at("d")) && putLink(at("l"), "a"));
        const DesktopFolderModel model;
        for (const char* const name : {"a", "d", "l"}) {
            QVERIFY(waitForId(model, name));
            QVERIFY(nodeIdFromText(idIn(model, name)));
        }
        QVERIFY(idIn(model, "l") != idIn(model, "a")); // the link itself
        QCOMPARE(model.roleNames().value(DesktopFolderModel::FileIdRole), QByteArray("fileId"));
    }

    void savedFileIsNoOtherFileForTheUser_data()
    {
        addActs();
    }

    /// An editor saves with a new file in the place of the old one. The model reads the
    /// folder again, and the action works with the id from the model.
    void savedFileIsNoOtherFileForTheUser()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old"));
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        const QString old = idIn(model, "a");
        QVERIFY(putAnother(at("a"), "saved"));
        const Places before;
        ENDS(run(act, old), ChangedSince);
        QVERIFY(before == Places());
        QVERIFY(waitForId(model, "a"));
        const QString present = idIn(model, "a");
        QVERIFY(present != old);
        ENDS(run(act, present), NoError);
        QCOMPARE(content(newPath(act)), QByteArray("saved"));
        QVERIFY(!exists(at("a")));
    }

    void refusalReadsTheFolderAgain_data()
    {
        addActs();
    }

    /// No change comes to the model here, so only the refusal can start the scan.
    void refusalReadsTheFolderAgain()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        const QString old = idIn(model, "a");
        QVERIFY(putAnother(at("a"), "saved"));
        QTest::qWait(400); // longer than the window of the changes
        QCOMPARE(idIn(model, "a"), old);
        const Places before;
        ENDS(run(act, old), ChangedSince);
        QVERIFY(before == Places());
        QVERIFY(!(*m_actions)->canUndo());
        QVERIFY(waitForId(model, "a"));
        ENDS(run(act, idIn(model, "a")), NoError);
        QCOMPARE(content(newPath(act)), QByteArray("saved"));
        ENDS(m_actions->actions.wait((*m_actions)->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("saved"));
        s_quietFolder = nullptr;
    }

    void unreadableIdIsRefused_data()
    {
        QTest::addColumn<Act>("act");
        QTest::addColumn<int>("change");
        const std::pair<const char*, Act> acts[] = {{"rename", Act::Rename},
                                                    {"trash", Act::Trash},
                                                    {"move", Act::Move},
                                                    {"disk", Act::MoveToOtherDisk}};
        for (const auto& [name, act] : acts) {
            for (int change = 0; change < 5; ++change) {
                QTest::addRow("%s, %d", name, change) << act << change;
            }
        }
    }

    void unreadableIdIsRefused()
    {
        QFETCH(Act, act);
        QFETCH(int, change);
        setDisk(act);
        QVERIFY(put(at("a"), "text"));
        const QString right = idOf("a");
        QStringList parts = right.split(u':');
        const QString inode = parts[2];
        // As JavaScript shows a number of this size.
        parts[2] = QString::number(double(inode.toULongLong()) * 1e12, 'g', 17);
        const QString ids[] = {{}, QStringLiteral("undefined"), right.chopped(1), parts.join(u':'), inode};
        const Places before;
        const FileActionResult result = run(act, ids[change]);
        ENDS(result, ChangedSince);
        QVERIFY2(result.reason.startsWith(QLatin1String("Cannot ")), qPrintable(result.reason));
        QVERIFY(before == Places());
        QVERIFY(!(*m_actions)->canUndo());
        ENDS(run(act, right), NoError);
    }

    void eachNameNeedsItsOwnId_data()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("trash") << Act::Trash;
        QTest::newRow("move") << Act::Move;
        QTest::newRow("move to another disk") << Act::MoveToOtherDisk;
    }

    void eachNameNeedsItsOwnId()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "1") && put(at("b"), "2") && put(at("c"), "3"));
        const QString a = idOf("a");
        const QString b = idOf("b");
        const QString c = idOf("c");
        const Places before;
        const std::pair<List, QStringList> wrong[] = {
            {{"a", "b"}, {}},     {{"a", "b"}, {a}},    {{"a", "b"}, {a, b, c}}, {{"a", "b"}, {b, a}},
            {{"a", "a"}, {a, b}}, {{"a", "a"}, {b, a}}, {{"a", "a"}, {a, {}}}};
        for (const auto& [files, ids] : wrong) {
            const FileActionResult result = m_actions->actions.wait(start(act, files, ids));
            QCOMPARE(result.failures.size(), files[0] == files[1] ? 1 : 2);
            for (const FileActionFailure& failure : result.failures) {
                QCOMPARE(failure.error, FileActionError::ChangedSince);
            }
            QCOMPARE(result.fileNames, List());
            QVERIFY(before == Places());
        }
        // One that is refused does not stop the others.
        const FileActionResult result = m_actions->actions.wait(start(act, {"a", "b", "c", "c"}, {a, a, c, c}));
        QCOMPARE(result.fileNames, (List{"a", "c"}));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("b"));
        QCOMPARE(names(desktop()), List{"b"});
    }

    /// Nothing changes, so there is no wrong file.
    void unchangedNameNeedsNoCheck()
    {
        QVERIFY(put(at("a"), "old"));
        const QString old = idOf("a");
        QVERIFY(putAnother(at("a"), "saved"));
        const Places before;
        const quint64 id = (*m_actions)->rename("a", old, QStringLiteral("a"));
        ENDS(m_actions->actions.wait(id), NoError);
        QVERIFY(before == Places());
    }

    // ── A step of another program between the check and the action ──────────

    void replacedInBetween_data()
    {
        addActs();
    }

    void replacedInBetween()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        beforeTheAction([] {
            putAnother(at("a"), "other");
        });
        const FileActionResult result = run(act, id);
        ENDS(result, ChangedSince);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("other"));
        QVERIFY(!exists(newPath(act)));
        QCOMPARE(names(from()), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(!(*m_actions)->canUndo());
        FileCalls::setHook({});
        ENDS(run(act, idOf("a")), NoError);
        QCOMPARE(content(newPath(act)), QByteArray("other"));
    }

    void otherFileCannotGoBack_data()
    {
        QTest::addColumn<Act>("act");
        QTest::addColumn<bool>("isBroken");
        const std::pair<const char*, Act> acts[] = {{"rename", Act::Rename},
                                                    {"trash", Act::Trash},
                                                    {"move", Act::Move}};
        for (const auto& [name, act] : acts) {
            QTest::addRow("%s", name) << act << false;
            QTest::addRow("%s, the disk fails then", name) << act << true;
        }
    }

    /// Another program takes the name of the wrong file before it can go back.
    void otherFileCannotGoBack()
    {
        QFETCH(Act, act);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        QFETCH(bool, isBroken);
        FileCalls::setHook([act, isBroken, renames = 0](const Call& call) mutable {
            if (call.function == "renameat2" && !isHidden(call.from) && ++renames <= 2) {
                renames == 1 ? putAnother(at("a"), "other") : put(at("a"), "third");
            }
            // No look can tell then that the file is away from its new place.
            const bool isLook = call.function == "statx" && QByteArray(call.folder + '/' + call.from) == newPath(act);
            return isBroken && isLook && renames >= 2 ? EIO : 0;
        });
        const FileActionResult result = run(act, id);
        ENDS(result, ChangedSince);
        QCOMPARE(content(at("a")), QByteArray("third"));
        QCOMPARE(content(newPath(act)), QByteArray("other"));
        QVERIFY(!(*m_actions)->canUndo());
        // The place is in the result.
        if (act == Act::Rename) {
            QCOMPARE(result.fileName, QByteArray("b"));
            const QLatin1String text(isBroken ? "It can have the name \"b\" now" : "It has the name \"b\" now");
            QVERIFY2(result.reason.endsWith(text), qPrintable(result.reason));
        } else if (act == Act::Trash) {
            const QString path = QFile::decodeName(trashed("a"));
            const QLatin1String text(isBroken ? "It can be in the trash as \"" : "The new one is in the trash as \"");
            QVERIFY2(result.reason.endsWith(text + path + u'"'), qPrintable(result.reason));
        } else {
            const QLatin1String text(isBroken ? "The other one can be in the new folder, with the name \"a\""
                                              : "The other one is in the new folder, with the name \"a\"");
            QVERIFY2(result.reason.endsWith(text), qPrintable(result.reason));
        }
    }

    /// The copy to another disk takes time. The source goes only when nothing changed.
    void replacedDuringTheCopy()
    {
        setDisk(Act::MoveToOtherDisk);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "fsync" && call.folder == from() && !std::exchange(isDone, true)) {
                putAnother(at("a"), "other");
            }
            return 0;
        });
        const FileActionResult result = run(Act::MoveToOtherDisk, id);
        ENDS(result, SourceKept);
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(content(from("a")), QByteArray("old"));
        QCOMPARE(result.failures.constFirst().newName, QByteArray("a"));
    }

    void otherFileIsRead_data()
    {
        QTest::addColumn<Kind>("kind");
        QTest::addColumn<QByteArray>("way");
        const std::pair<const char*, Kind> kinds[] = {{"file", Kind::File},
                                                      {"folder", Kind::Folder},
                                                      {"link", Kind::Link}};
        for (const auto& [name, kind] : kinds) {
            for (const char* const way : {"stays", "gone", "back"}) {
                QTest::addRow("%s, %s", name, way) << kind << QByteArray(way);
            }
        }
    }

    /// Before each call in turn, another program gives the name to its own entry. It stays
    /// there, it is gone after the copy, or the first one gets its name again then.
    void otherFileIsRead()
    {
        QFETCH(Kind, kind);
        QFETCH(QByteArray, way);
        // The calls with the switch that let the copy read the other entry.
        List points;
        bool isEnd = false;
        for (int number = 1; !isEnd; ++number) {
            cleanup();
            init();
            setDisk(Act::MoveToOtherDisk);
            FileCalls::setSkipsSync(true);
            clear(root() + "/other");
            clear(root() + "/gone");
            QVERIFY(putKind(kind, at("a"), "seen") && putKind(kind, root() + "/other", "other"));
            // The move needs no wait then, and it makes the same calls each time.
            for (const QByteArray& path : List{at("a/file"), at("a"), root() + "/other/file", root() + "/other"}) {
                struct stat info{};
                QVERIFY(::lstat(path.constData(), &info) != 0 || setTime(path, 1'000'000'000));
            }
            const QString id = idOf("a");
            int count = 0;
            bool isSwitched = false;
            bool isDone = false;
            QByteArray point;
            FileCalls::setHook([&](const Call& call) {
                const int error = errno; // the end of a list and an error of readdir() differ only here
                if (++count == number && exists(at("a"))) {
                    point = call.function + ' ' + call.from;
                    ::rename(at("a").constData(), at("aside").constData());
                    ::rename(QByteArray(root() + "/other").constData(), at("a").constData());
                    isSwitched = true;
                } else if (isSwitched && !isDone && way != "stays" && !names(from()).isEmpty()
                           && textOfKind(kind, from(names(from()).constFirst())) == "other") {
                    isDone = true;
                    ::rename(at("a").constData(), QByteArray(root() + "/gone").constData());
                    if (way == "back") {
                        ::rename(at("aside").constData(), at("a").constData());
                    }
                }
                errno = error;
                return 0;
            });
            const FileActionResult result = run(Act::MoveToOtherDisk, id);
            FileCalls::setHook({});
            isEnd = count < number;
            const QByteArray what = "call " + QByteArray::number(number) + ", " + point + ": " + result.reason.toUtf8();
            const List texts{textOfKind(kind, at("a")), textOfKind(kind, at("aside")), textOfKind(kind, from("a"))};
            QVERIFY2(texts.contains("seen"), what.constData());
            QVERIFY2(!isSwitched || texts.contains("other") || textOfKind(kind, root() + "/gone") == "other",
                     what.constData());
            if (isEnd) {
                ENDS(result, NoError);
            } else if (isDone && texts[2] != "other") {
                // The copy of a folder is not complete when the folder goes away during the read.
                QVERIFY2(kind == Kind::Folder && names(from()).isEmpty(), what.constData());
            } else if (isDone) {
                // The copy can be the only one now, so it stays, and the result names it.
                points.append(point);
                QVERIFY2(result.error == FileActionError::SourceKept, what.constData());
                QCOMPARE(result.failures.size(), 1);
                QCOMPARE(result.failures[0].newName, QByteArray("a"));
                // The original has only another place, also when its name is free. When the exchange came before
                // the copy opened the entry, the library does not know the original. Then it promises nothing.
                const FileActionFailure& failure = result.failures[0];
                const bool isUnknown = failure.outcome == FileOutcome::OriginalGone && !failure.isNewComplete;
                QVERIFY2(failure.outcome == FileOutcome::BothStay || (way == "gone" && isUnknown), what.constData());
                // Only when the file of the user has its name again, the copy is the one that is not of it.
                const QLatin1String other("another program put its own file at the name, and that one was copied");
                const QLatin1String old("the old one is gone, changed or cannot be read");
                QVERIFY2(result.reason.contains(other) == (way == "back"), what.constData());
                QVERIFY2(result.reason.contains(old) == (way != "back"), what.constData());
            } else if (texts[0] == "other") {
                // Nothing of another file stays in the new folder, except when the move had already ended with the
                // right one.
                points.append(point);
                QVERIFY2(texts[2] != "other", what.constData());
                QVERIFY2(names(from()).isEmpty() ? result.error == FileActionError::ChangedSince
                                                 : texts[2] == "seen" && result.error == FileActionError::SourceKept,
                         what.constData());
            }
        }
        QVERIFY(points.contains("openat a") || kind == Kind::Folder);
    }

    void otherFileInTheRecord_data()
    {
        QTest::addColumn<Kind>("kind");
        QTest::newRow("file") << Kind::File;
        QTest::newRow("folder") << Kind::Folder;
        QTest::newRow("link") << Kind::Link;
    }

    /// The other entry has the name at each open, and the right one at each look by name. So
    /// only the record itself tells which one it is of.
    void otherFileInTheRecord()
    {
        QFETCH(Kind, kind);
        setDisk(Act::MoveToOtherDisk);
        QVERIFY(putKind(kind, at("a"), "seen") && putKind(kind, at("other"), "other"));
        // The disk has one time, so the exchange shows nothing.
        FileCalls::setStat([](const QByteArray&, struct statx& info) {
            info.stx_ctime = info.stx_mtime;
        });
        const QString id = idOf("a");
        FileCalls::setHook([isOther = false, isCopy = false](const Call& call) mutable {
            isCopy = isCopy || (call.function == "renameat2" && call.from == "a");
            const bool wantsOther = call.function == "openat";
            if (isCopy && call.from == "a" && (wantsOther || call.function == "statx") && wantsOther != isOther) {
                ::renameat2(AT_FDCWD, at("a").constData(), AT_FDCWD, at("other").constData(), RENAME_EXCHANGE);
                isOther = wantsOther;
            }
            return 0;
        });
        ENDS(run(Act::MoveToOtherDisk, id), ChangedSince);
        const List texts{textOfKind(kind, at("a")), textOfKind(kind, at("other"))};
        QVERIFY(texts.contains("seen") && texts.contains("other"));
        QCOMPARE(names(from()), List());
    }

    void replacedDuringAQuestion_data()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("move") << Act::Move;
        QTest::newRow("move to another disk") << Act::MoveToOtherDisk;
    }

    void replacedDuringAQuestion()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old") && put(from("a"), "taken"));
        const quint64 id = start(act, {"a"}, {idOf("a")});
        const FileConflict question = m_actions->conflict(id);
        QVERIFY(question.question != 0);
        QVERIFY(putAnother(at("a"), "other"));
        (*m_actions)->answer(question.question, FileConflictAnswer::KeepBoth);
        ENDS(m_actions->actions.wait(id), ChangedSince);
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(names(from()), List{"a"});
        QCOMPARE(content(from("a")), QByteArray("taken"));
    }

    void otherKindInBetween_data()
    {
        QTest::addColumn<Act>("act");
        QTest::addColumn<Kind>("kind");
        const std::pair<const char*, Act> acts[] = {{"rename", Act::Rename},
                                                    {"trash", Act::Trash},
                                                    {"move", Act::Move},
                                                    {"disk", Act::MoveToOtherDisk}};
        for (const auto& [name, act] : acts) {
            QTest::addRow("%s, folder", name) << act << Kind::Folder;
            QTest::addRow("%s, link", name) << act << Kind::Link;
        }
    }

    /// Another program gives the entry another name and puts one of its own there.
    void otherKindInBetween()
    {
        QFETCH(Act, act);
        QFETCH(Kind, kind);
        setDisk(act);
        QVERIFY(putKind(kind, at("a"), "old"));
        const QString id = idOf("a");
        beforeTheAction([kind] {
            ::rename(at("a").constData(), at("aside").constData());
            putKind(kind, at("a"), "other");
        });
        ENDS(run(act, id), ChangedSince);
        QCOMPARE(names(desktop()), (List{"a", "aside"}));
        QCOMPARE(textOfKind(kind, at("a")), QByteArray("other"));
        QCOMPARE(textOfKind(kind, at("aside")), QByteArray("old"));
        QCOMPARE(names(from()), List());
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(!(*m_actions)->canUndo());
        FileCalls::setHook({});
        ENDS(run(act, idOf("a")), NoError);
        QCOMPARE(textOfKind(kind, newPath(act)), QByteArray("other"));
    }

    void otherFileIsGone_data()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("rename") << Act::Rename;
        QTest::newRow("trash") << Act::Trash;
        QTest::newRow("move") << Act::Move;
    }

    /// Another program takes the wrong file away before it can go back. So the result names
    /// no place for it. In the trash, an "Empty trash" with an older list can hide it for a moment.
    /// So its info file stays, and the reason names the place where it can be.
    void otherFileIsGone()
    {
        QFETCH(Act, act);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        FileCalls::setHook([act, renames = 0](const Call& call) mutable {
            if (call.function == "renameat2" && !isHidden(call.from) && ++renames <= 2) {
                if (renames == 1) {
                    putAnother(at("a"), "other");
                } else {
                    ::unlink(newPath(act).constData());
                }
            }
            return 0;
        });
        const FileActionResult result = run(act, id);
        ENDS(result, ChangedSince);
        QCOMPARE(names(desktop()), List());
        QVERIFY(!exists(newPath(act)));
        QCOMPARE(result.fileName, QByteArray());
        const bool isTrash = act == Act::Trash;
        for (const char* const place : {" now", "in the new folder", " is in the trash as"}) {
            QVERIFY2(!result.reason.contains(QLatin1String(place)), qPrintable(result.reason));
        }
        QCOMPARE(result.reason.contains(QLatin1String("can be in the trash as")), isTrash);
        QCOMPARE(names(trash() + "/info"), isTrash ? List{"a.trashinfo"} : List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// Another program puts a file at the new name, directly after the rename. The library
    /// cannot tell it from one that came before the rename, so it goes to the old name.
    void replacedAfterTheRename()
    {
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "statx" && call.from == "b" && exists(at("b")) && !std::exchange(isDone, true)) {
                ::rename(at("b").constData(), at("aside").constData());
                put(at("b"), "third");
            }
            return 0;
        });
        ENDS(run(Act::Rename, id), ChangedSince);
        QCOMPARE(names(desktop()), (List{"a", "aside"}));
        QCOMPARE(content(at("a")), QByteArray("third"));
        QCOMPARE(content(at("aside")), QByteArray("old"));
    }

    /// The file of the user has its turn only after the copy of another one.
    void replacedDuringAnEarlierCopy()
    {
        setDisk(Act::MoveToOtherDisk);
        QVERIFY(put(at("a"), "old") && put(at("b"), "first"));
        const QString id = idOf("a");
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "fsync" && call.folder == from() && !std::exchange(isDone, true)) {
                putAnother(at("a"), "other");
            }
            return 0;
        });
        const FileActionResult result =
            m_actions->actions.wait(start(Act::MoveToOtherDisk, {"b", "a"}, {idOf("b"), id}));
        ENDS(result, ChangedSince);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(names(from()), List{"b"});
        QCOMPARE(content(at("a")), QByteArray("other"));
        QCOMPARE(names(desktop()), List{"a"});
    }

    void changeOfCaseInBetween_data()
    {
        QTest::addColumn<bool>("isTaken");
        QTest::newRow("it goes back") << false;
        QTest::newRow("the old name is taken") << true;
    }

    /// On a disk that ignores case, the entry has a hidden name for a moment.
    void changeOfCaseInBetween()
    {
        QFETCH(bool, isTaken);
        FileCalls::setIgnoresCase(true);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        FileCalls::setHook([isTaken, step = 0](const Call& call) mutable {
            if (call.function == "renameat2" && step == 0 && call.from == "a" && isHidden(call.to)) {
                step = 1;
                putAnother(at("a"), "other");
            } else if (call.function == "renameat2" && step == 1 && isTaken && isHidden(call.from) && call.to == "a") {
                step = 2;
                put(at("a"), "third");
            }
            return 0;
        });
        const FileActionResult result = m_actions->actions.wait((*m_actions)->rename("a", id, QStringLiteral("A")));
        ENDS(result, ChangedSince);
        QVERIFY(!(*m_actions)->canUndo());
        if (!isTaken) {
            QCOMPARE(names(desktop()), List{"a"});
            QCOMPARE(content(at("a")), QByteArray("other"));
            return;
        }
        QCOMPARE(names(desktop()).size(), 2);
        QCOMPARE(content(at("a")), QByteArray("third"));
        QVERIFY(!result.fileName.isEmpty());
        QCOMPARE(content(at(result.fileName)), QByteArray("other"));
        QVERIFY2(result.reason.contains(QString::fromUtf8(result.fileName)), qPrintable(result.reason));
    }

    void failedLookIsNoRefusal_data()
    {
        QTest::addColumn<Act>("act");
        QTest::addColumn<bool>("isReplaced");
        const std::pair<const char*, Act> acts[] = {{"rename", Act::Rename},
                                                    {"trash", Act::Trash},
                                                    {"move", Act::Move}};
        for (const auto& [name, act] : acts) {
            QTest::addRow("%s", name) << act << false;
            QTest::addRow("%s, replaced", name) << act << true;
        }
    }

    /// A known limit: the disk fails just after the action, so nothing tells which file has
    /// the new place. It stays there, and nothing is lost.
    void failedLookIsNoRefusal()
    {
        QFETCH(Act, act);
        QFETCH(bool, isReplaced);
        QVERIFY(put(at("a"), "old"));
        const QString id = idOf("a");
        FileCalls::setHook([act, isReplaced, isMoved = false](const Call& call) mutable {
            if (call.function == "renameat2" && call.from == "a" && !std::exchange(isMoved, true) && isReplaced) {
                ::rename(at("a").constData(), at("aside").constData());
                put(at("a"), "other");
            }
            const QByteArray place = newPath(act);
            return isMoved && call.function == "statx" && QByteArray(call.folder + '/' + call.from) == place ? EIO : 0;
        });
        ENDS(run(act, id), NoError);
        QCOMPARE(content(newPath(act)), QByteArray(isReplaced ? "other" : "old"));
        QCOMPARE(names(desktop()).contains("aside"), isReplaced);
        QVERIFY(!isReplaced || content(at("aside")) == "old");
    }

    // ── The view after a refusal ───────────────────────────────────────────

    /// Each view of the process, also one in another thread.
    void eachModelReadsTheFolderAgain()
    {
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel first;
        const DesktopFolderModel second;
        QThread thread;
        QObject context;
        context.moveToThread(&thread);
        thread.start();
        const auto inThread = [&context](auto call) {
            QMetaObject::invokeMethod(&context, call, Qt::BlockingQueuedConnection);
        };
        std::unique_ptr<DesktopFolderModel> third;
        inThread([&third] {
            third = std::make_unique<DesktopFolderModel>();
        });
        const auto thirdId = [&] {
            QString id;
            inThread([&] {
                id = third->rowOf("a") < 0 ? QString() : idIn(*third, "a");
            });
            return id;
        };
        const QString old = idOf("a");
        const bool isRead = waitForId(first, "a") && waitForId(second, "a") && QTest::qWaitFor([&] {
                                return thirdId() == old;
                            });
        putAnother(at("a"), "saved");
        const FileActionResult result = run(Act::Trash, old);
        const QString present = idOf("a");
        const bool isReadAgain = waitForId(first, "a") && waitForId(second, "a") && QTest::qWaitFor([&] {
                                     return thirdId() == present;
                                 });
        // Before a check can end the test.
        inThread([&] {
            third.reset();
            context.moveToThread(QCoreApplication::instance()->thread());
        });
        thread.quit();
        QVERIFY(thread.wait());
        QVERIFY(isRead);
        ENDS(result, ChangedSince);
        QVERIFY(present != old);
        QVERIFY(isReadAgain);
    }

    void missingFileLeavesTheView_data()
    {
        addActs();
    }

    void missingFileLeavesTheView()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        QCOMPARE(::unlink(at("a").constData()), 0);
        ENDS(run(act, idIn(model, "a")), SourceMissing);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowOf("a"), -1, 5000);
    }

    /// The file changed during its copy to another disk, and the old one stays.
    void keptSourceIsReadAgain()
    {
        setDisk(Act::MoveToOtherDisk);
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        const QString old = idIn(model, "a");
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (call.function == "fsync" && call.folder == from() && !std::exchange(isDone, true)) {
                putAnother(at("a"), "other");
            }
            return 0;
        });
        ENDS(run(Act::MoveToOtherDisk, old), SourceKept);
        FileCalls::setHook({});
        QTRY_VERIFY_WITH_TIMEOUT(idIn(model, "a") != old, 5000);
        QCOMPARE(idIn(model, "a"), idOf("a"));
    }

    /// The result comes first, and a slot of the model can end the actions.
    void slotOfTheModelCanEndTheActions()
    {
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet") && putFolder(root() + "/home/Other"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        const QString old = idIn(model, "a");
        QVERIFY(putAnother(at("a"), "saved"));
        s_guard->setDesktopValue("$HOME/Other");
        auto actions = std::make_unique<FileActions>();
        actions->setFolder(QFile::decodeName(desktop()));
        QStringList order;
        connect(actions.get(), &FileActions::finished, this, [&order](const FileActionResult& result) {
            order.append(QStringLiteral("finished %1").arg(int(result.error)));
        });
        connect(&model, &DesktopFolderModel::folderChanged, this, [&order, &actions] {
            order.append(QStringLiteral("model"));
            actions.reset();
        });
        actions->rename("a", old, QStringLiteral("b"));
        QTRY_VERIFY_WITH_TIMEOUT(!actions, kTimeoutMs);
        QCOMPARE(order,
                 (QStringList{QStringLiteral("finished %1").arg(int(FileActionError::ChangedSince)),
                              QStringLiteral("model")}));
        QCOMPARE(names(desktop()), List{"a"});
    }

    void slotOfTheResultCanEndTheActions()
    {
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        const DesktopFolderModel model;
        QVERIFY(waitForId(model, "a"));
        const QString old = idIn(model, "a");
        QVERIFY(putAnother(at("a"), "saved"));
        auto actions = std::make_unique<FileActions>();
        actions->setFolder(QFile::decodeName(desktop()));
        connect(actions.get(), &FileActions::finished, this, [&actions] {
            actions.reset();
        });
        actions->rename("a", old, QStringLiteral("b"));
        QTRY_VERIFY_WITH_TIMEOUT(!actions, kTimeoutMs);
        QVERIFY(waitForId(model, "a"));
    }

    // ── A change while the scan reads the entry ────────────────────────────

    void changeDuringTheScan_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::addColumn<bool>("isEachTime");
        for (const char* const change : {"replace", "write", "chmod"}) {
            QTest::addRow("%s", change) << QByteArray(change) << false;
            QTest::addRow("%s, at each look", change) << QByteArray(change) << true;
        }
    }

    /// The row has the data and the id of one file. A write is no other file.
    void changeDuringTheScan()
    {
        QFETCH(QByteArray, change);
        QFETCH(bool, isEachTime);
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        std::atomic<int> looks = 0;
        FileCalls::setHook([&, change, isEachTime](const Call& call) {
            if (call.function != "statx" || call.from != "a" || (call.flags & AT_NO_AUTOMOUNT) == 0
                || (++looks > 1 && !isEachTime)) {
                return 0;
            }
            const struct stat before = statOf(at("a"));
            // The clock of the disk can have long steps.
            for (struct stat now = before;
                 now.st_ctim.tv_sec == before.st_ctim.tv_sec && now.st_ctim.tv_nsec == before.st_ctim.tv_nsec;
                 now = statOf(at("a"))) {
                if (change == "chmod") {
                    ::chmod(at("a").constData(), (now.st_mode & 0777) ^ 0100);
                } else {
                    const QByteArray text(int(looks) + 10, 'x');
                    change == "write" ? put(at("a"), text) : putAnother(at("a"), text);
                }
            }
            return 0;
        });
        const DesktopFolderModel model;
        QTRY_VERIFY_WITH_TIMEOUT(model.rowOf("a") >= 0, kTimeoutMs);
        FileCalls::setHook({});
        const QString id = idIn(model, "a");
        if (change == "replace" && isEachTime) {
            QCOMPARE(id, QString()); // no look found one file, so each action refuses
            ENDS(run(Act::Rename, id), ChangedSince);
            QCOMPARE(looks.load(), 3);
            return;
        }
        QCOMPARE(id, idOf("a"));
        if (!isEachTime) {
            QCOMPARE(model.data(model.index(model.rowOf("a")), DesktopFolderModel::SizeRole).toLongLong(),
                     qint64(content(at("a")).size()));
        }
        ENDS(run(Act::Rename, id), NoError);
        QCOMPARE(looks.load(), 2);
    }

    /// At each look, another new file has the inode of the last one. So no look finds the
    /// data and the id of one file.
    void reusedInodeAtEachLook()
    {
        QVERIFY(put(at("a"), "old") && putFolder(root() + "/quiet"));
        const QByteArray quiet = root() + "/quiet";
        s_quietFolder = quiet.constData();
        FileCalls::setStat([looks = 0](const QByteArray& path, struct statx& info) mutable {
            if (path == at("a")) {
                info.stx_mask |= STATX_BTIME;
                info.stx_btime.tv_sec = ++looks;
                info.stx_ctime.tv_sec = looks;
            }
        });
        const DesktopFolderModel model;
        QTRY_VERIFY_WITH_TIMEOUT(model.rowOf("a") >= 0, kTimeoutMs);
        QCOMPARE(idIn(model, "a"), QString());
    }

    // ── Queue ──────────────────────────────────────────────────────────────

    void renamesWaitForEachOther()
    {
        QVERIFY(put(at("a"), "1") && put(at("c"), "2"));
        FileActions& actions = *m_actions->actions;
        const quint64 first = actions.rename("a", idOf("a"), QStringLiteral("b"));
        const quint64 second = actions.rename("c", idOf("c"), QStringLiteral("a")); // its name is free only now
        const quint64 undo = actions.undo();
        ENDS(m_actions->actions.wait(first), NoError);
        ENDS(m_actions->actions.wait(second), NoError);
        ENDS(m_actions->actions.wait(undo), NoError);
        QCOMPARE(names(desktop()), (List{"b", "c"}));
        QCOMPARE(content(at("b")), QByteArray("1"));
        QCOMPARE(content(at("c")), QByteArray("2"));
    }

    // ── What an id cannot tell ─────────────────────────────────────────────

    void timeOfBirthOnOneSide_data()
    {
        QTest::addColumn<Act>("act");
        QTest::addColumn<bool>("userHasTime");
        const std::pair<const char*, Act> acts[] = {{"rename", Act::Rename},
                                                    {"trash", Act::Trash},
                                                    {"move", Act::Move},
                                                    {"disk", Act::MoveToOtherDisk}};
        for (const auto& [name, act] : acts) {
            QTest::addRow("%s, the user has it", name) << act << true;
            QTest::addRow("%s, the disk has it", name) << act << false;
        }
    }

    /// Nothing tells that it is the same file, so it is another one.
    void timeOfBirthOnOneSide()
    {
        QFETCH(Act, act);
        QFETCH(bool, userHasTime);
        setDisk(act);
        QVERIFY(put(at("a"), "text"));
        const auto forget = [](const QByteArray&, struct statx& info) {
            info.stx_mask &= ~unsigned(STATX_BTIME);
            info.stx_btime = {};
        };
        if (!userHasTime) {
            FileCalls::setStat(forget);
        }
        const QString id = idOf("a");
        FileCalls::setStat(userHasTime ? FileCalls::Stat(forget) : FileCalls::Stat());
        if (idOf("a") == id) {
            QSKIP("this disk has no time of birth");
        }
        const Places before;
        ENDS(run(act, id), ChangedSince);
        QVERIFY(before == Places());
        ENDS(run(act, idOf("a")), NoError);
    }

    void diskWithNoTimeOfBirth_data()
    {
        addActs();
    }

    /// The device and the inode still tell another file.
    void diskWithNoTimeOfBirth()
    {
        QFETCH(Act, act);
        setDisk(act);
        FileCalls::setStat([](const QByteArray&, struct statx& info) {
            info.stx_mask &= ~unsigned(STATX_BTIME);
            info.stx_btime = {};
        });
        QVERIFY(put(at("a"), "old"));
        const QString old = idOf("a");
        QVERIFY(old.endsWith(QLatin1String(":0")));
        QVERIFY(putAnother(at("a"), "saved"));
        const Places before;
        ENDS(run(act, old), ChangedSince);
        QVERIFY(before == Places());
        ENDS(run(act, idOf("a")), NoError);
        QCOMPARE(content(newPath(act)), QByteArray("saved"));
    }

    void hardLinksHaveOneId_data()
    {
        addActs();
    }

    void hardLinksHaveOneId()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "text"));
        QCOMPARE(::link(at("a").constData(), at("z").constData()), 0);
        QCOMPARE(idOf("a"), idOf("z"));
        ENDS(run(act, idOf("z")), NoError);
        QCOMPARE(content(newPath(act)), QByteArray("text"));
        QCOMPARE(content(at("z")), QByteArray("text"));
        QVERIFY(!exists(at("a")));
    }

    void renameOnADiskThatNumbersNames_data()
    {
        QTest::addColumn<Kind>("kind");
        QTest::newRow("file") << Kind::File;
        QTest::newRow("folder") << Kind::Folder;
        QTest::newRow("link") << Kind::Link;
    }

    /// The file has another number after its rename, and it is still no other file.
    void renameOnADiskThatNumbersNames()
    {
        QFETCH(Kind, kind);
        QVERIFY(putKind(kind, at("a"), "text"));
        FileCalls::setStat(numberNames);
        const QString id = idOf("a");
        for (int i = 0; i < 2; ++i) {
            ENDS(run(Act::Rename, idOf("a")), NoError);
            QCOMPARE(names(desktop()), List{"b"});
            QCOMPARE(textOfKind(kind, at("b")), QByteArray("text"));
            QVERIFY(idOf("b") != id);
            ENDS(m_actions->actions.wait((*m_actions)->undo()), NoError);
            QCOMPARE(names(desktop()), List{"a"});
            QCOMPARE(idOf("a"), id);
        }
    }

    void otherFileOnADiskThatNumbersNames_data()
    {
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("isAside");
        QTest::newRow("rename, the old one is gone") << false << false;
        QTest::newRow("rename, the old one has another name") << false << true;
        QTest::newRow("undo, the old one is gone") << true << false;
        QTest::newRow("undo, the old one has another name") << true << true;
    }

    void otherFileOnADiskThatNumbersNames()
    {
        QFETCH(bool, isUndo);
        QFETCH(bool, isAside);
        QVERIFY(put(at("a"), "old"));
        FileCalls::setStat(numberNames);
        const QByteArray name = isUndo ? "b" : "a";
        if (isUndo) {
            ENDS(run(Act::Rename, idOf("a")), NoError);
        }
        beforeTheAction(
            [name, isAside] {
                if (isAside) {
                    ::rename(at(name).constData(), at("aside").constData());
                }
                putAnother(at(name), "other");
            },
            name);
        ENDS(isUndo ? m_actions->actions.wait((*m_actions)->undo()) : run(Act::Rename, idOf("a")), ChangedSince);
        List expected = isAside ? List{name, "aside"} : List{name};
        std::ranges::sort(expected);
        QCOMPARE(names(desktop()), expected);
        QCOMPARE(content(at(name)), QByteArray("other"));
        QVERIFY(!isAside || content(at("aside")) == "old");
    }

    void diskThatNamesTheFileByItsPath_data()
    {
        QTest::addColumn<bool>("isUndo");
        QTest::addColumn<bool>("isAlike");
        QTest::newRow("rename") << false << false;
        QTest::newRow("undo") << true << false;
        QTest::newRow("rename, the same size and time") << false << true;
        QTest::newRow("undo, the same size and time") << true << true;
    }

    /// Some FUSE disks tell about an open file what is at its path now. When its place gets
    /// another file on the server, the open file tells the data of that one.
    void diskThatNamesTheFileByItsPath()
    {
        QFETCH(bool, isUndo);
        QFETCH(bool, isAlike);
        QVERIFY(put(at("a"), "old") && setTime(at("a"), 1'000'000'000));
        const QString id = idOf("a");
        if (isAlike && id.endsWith(QLatin1String(":0"))) {
            QSKIP("this disk has no time of birth");
        }
        const QByteArray text = isAlike ? "new" : "other";
        const QByteArray name = isUndo ? "b" : "a";
        const QByteArray newName = isUndo ? "a" : "b";
        if (isUndo) {
            ENDS(run(Act::Rename, idOf("a")), NoError);
        }
        FileCalls::setStat([newName](const QByteArray& path, struct statx& info) {
            if (path.endsWith(" (deleted)") && exists(at(newName))) {
                ::statx(AT_FDCWD, at(newName).constData(), AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS | STATX_BTIME, &info);
            }
        });
        beforeTheAction(
            [name, text, isAlike] {
                const QByteArray born = bornText(at(name));
                // The clock of the disk can have long steps.
                do {
                    putAnother(at(name), text);
                } while (isAlike && bornText(at(name)) == born);
                if (isAlike) {
                    setTime(at(name), 1'000'000'000);
                }
            },
            name);
        ENDS(isUndo ? m_actions->actions.wait((*m_actions)->undo()) : run(Act::Rename, id), ChangedSince);
        QCOMPARE(names(desktop()), List{name});
        QCOMPARE(content(at(name)), text);
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void undoAfterASave_data()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("rename") << Act::Rename;
        QTest::newRow("move") << Act::Move;
        QTest::newRow("move to another disk") << Act::MoveToOtherDisk;
    }

    /// An editor saved the file at its new place. The undo leaves it there, and it is gone.
    void undoAfterASave()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old"));
        ENDS(run(act, idOf("a")), NoError);
        QVERIFY(putAnother(newPath(act), "saved"));
        ENDS(m_actions->actions.wait((*m_actions)->undo()), ChangedSince);
        QCOMPARE(content(newPath(act)), QByteArray("saved"));
        QVERIFY(!exists(at("a")));
        QVERIFY(!(*m_actions)->canUndo());
        // A write into the same file is no other file.
        QVERIFY(put(at("a"), "old"));
        QCOMPARE(::unlink(newPath(act).constData()), 0);
        ENDS(run(act, idOf("a")), NoError);
        QVERIFY(put(newPath(act), "written"));
        ENDS(m_actions->actions.wait((*m_actions)->undo()), NoError);
        QCOMPARE(content(at("a")), QByteArray("written"));
    }

    void undoReplacedInBetween_data()
    {
        addActs();
    }

    void undoReplacedInBetween()
    {
        QFETCH(Act, act);
        setDisk(act);
        QVERIFY(put(at("a"), "old"));
        ENDS(run(act, idOf("a")), NoError);
        beforeTheAction(
            [act] {
                putAnother(newPath(act), "other");
            },
            act == Act::Rename ? "b" : "a");
        const FileActionResult result = m_actions->actions.wait((*m_actions)->undo());
        // Between two disks, the undo takes a file that was saved during its wait. From the trash, the file can be a
        // save too, so it stays at the name.
        const bool takesNew = act == Act::MoveToOtherDisk || act == Act::Trash;
        QVERIFY2(result.error
                     == (act == Act::MoveToOtherDisk ? FileActionError::NoError : FileActionError::ChangedSince),
                 qPrintable(result.reason));
        QCOMPARE(content(takesNew ? at("a") : newPath(act)), QByteArray("other"));
        QVERIFY(!exists(takesNew ? newPath(act) : at("a")));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    FileIdTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileid.moc"
