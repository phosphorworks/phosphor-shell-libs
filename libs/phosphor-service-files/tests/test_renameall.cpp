// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// renameAll(): several entries get one name and a number. No file is replaced or
// lost, no two files change their places, and the result is what the disk has.

#include "filecalls.h"
#include "transfertest.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include <QCoreApplication>
#include <QHash>
#include <QMap>
#include <QRandomGenerator>
#include <QSemaphore>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <optional>

#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;
using TransferTest::putAnother;
using List = QByteArrayList;
using Files = QMap<QByteArray, QByteArray>;

/// `text` can be the sum of several texts.
#define HOLDS(condition, text) QVERIFY2(condition, QByteArray(text).constData())

namespace {

const FileTestGuard* s_guard = nullptr;

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

/// Each file has its first name as its content.
bool putAll(const List& names)
{
    bool ok = true;
    for (const QByteArray& name : names) {
        ok = ok && put(at(name), name);
    }
    return ok;
}

/// What is on the desktop now: the name and the content.
Files filesNow()
{
    Files files;
    for (const QByteArray& name : names(desktop())) {
        files.insert(name, content(at(name)));
    }
    return files;
}

/// For `FileCalls::setStat()`: a disk that gives each name its own inode number.
void numberNames(const QByteArray& path, struct statx& info)
{
    if (path.startsWith(QByteArray(desktop() + '/'))) {
        info.stx_ino = qHashMulti(1, path, info.stx_ino) | 1U;
    }
}

/// A disk with no time of birth that makes the inode number only from the name. So the
/// file that takes a name has the id of the one that had it before.
void numberOnlyNames(const QByteArray& path, struct statx& info)
{
    if (path.startsWith(QByteArray(desktop() + '/'))) {
        info.stx_ino = qHash(path) | 1U;
        info.stx_mask &= ~uint(STATX_BTIME);
    }
}

/// The same for a disk that ignores case.
void numberOnlyNamesWithNoCase(const QByteArray& path, struct statx& info)
{
    if (path.startsWith(QByteArray(desktop() + '/'))) {
        numberOnlyNames(desktop() + path.sliced(desktop().size()).toLower(), info);
    }
}

enum Disk {
    AnyDisk,
    NameNumbers,
    HardLinks,
    NoCase,
    NoCaseNameNumbers,
    DiskCount
};

bool ignoresCase(int disk)
{
    return disk == NoCase || disk == NoCaseNameNumbers;
}

/// Puts the files on the desktop and starts the fakes of the disk. With `HardLinks`, they
/// are one file with one content.
bool putOn(int disk, const List& entries, const List& others)
{
    FileCalls::reset();
    FileCalls::setIgnoresCase(ignoresCase(disk));
    if (disk == NameNumbers || disk == NoCaseNameNumbers) {
        FileCalls::setStat(disk == NameNumbers ? numberOnlyNames : numberOnlyNamesWithNoCase);
    }
    if (disk != HardLinks) {
        return putAll(entries + others);
    }
    bool ok = put(at(entries.constFirst()), "text");
    for (const QByteArray& name : entries.sliced(1)) {
        ok = ok && ::link(at(entries.constFirst()).constData(), at(name).constData()) == 0;
    }
    return ok && putAll(others);
}

/// The name as the disk has it, also when it ignores case. Empty when nothing has it.
QByteArray stored(const QByteArray& name, int disk)
{
    for (const QByteArray& item : names(desktop())) {
        if (item == name || (ignoresCase(disk) && qstricmp(item.constData(), name.constData()) == 0)) {
            return item;
        }
    }
    return {};
}

/// Compares a result with the disk in both directions. `gone` are the names that files had when
/// another program took them away, and `foreign` those at which it put its own.
QByteArray differenceTo(const FileActionResult& result, const Files& before, const List& gone, const List& foreign)
{
    const Files after = filesNow();
    if (result.oldNames.size() != result.fileNames.size() || result.fileIds.size() != result.fileNames.size()) {
        return "the lists have not the same size";
    }
    if ((result.error == FileActionError::NoError) != result.failures.isEmpty()) {
        return "the error and the failures do not agree";
    }
    List failed;
    for (const FileActionFailure& failure : result.failures) {
        if (failed.contains(failure.fileName) || !before.contains(failure.fileName)) {
            return "a wrong failure of " + failure.fileName;
        }
        failed.append(failure.fileName);
    }
    // Each name in the result is there, with its id.
    List known;
    for (qsizetype i = 0; i < result.fileNames.size(); ++i) {
        const QByteArray& name = result.fileNames[i];
        const QByteArray& old = result.oldNames[i];
        if (known.contains(name) || !before.contains(old)) {
            return "a wrong name of the result: " + old + " -> " + name;
        }
        known.append(name);
        if (!after.contains(name)) {
            // Only a file that went away after its rename.
            if (gone.contains(name) && !failed.contains(old)) {
                continue;
            }
            return "nothing has the name of the result: " + old + " -> " + name;
        }
        if (result.fileIds[i] != FileCalls::idAt(at(name))) {
            return "another id: " + old + " -> " + name;
        }
        if (after[name] != before[old] && !after[name].startsWith("foreign")) {
            return "another file: " + old + " -> " + name;
        }
    }
    // Each file is in the result, or it has its old name.
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        const bool isOld = before.contains(it.key()) && !result.oldNames.contains(it.key());
        if (known.contains(it.key())) {
            continue;
        }
        if (!isOld && !foreign.contains(it.key())) {
            return "a file that is not in the result: " + it.key();
        }
        if (isOld && it.value() != before[it.key()] && !it.value().startsWith("foreign")) {
            return "another file at the old name " + it.key();
        }
    }
    // No file is away but those that the other program took, and each of these is a failure.
    if (after.size() != before.size() - gone.size() + foreign.size()) {
        return "a file is away";
    }
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        const qsizetype index = result.oldNames.indexOf(it.key());
        const QByteArray name = index < 0 ? it.key() : result.fileNames[index];
        if (!after.contains(name) && !failed.contains(it.key()) && !gone.contains(name)) {
            return "nothing tells that this file is away: " + it.key();
        }
    }
    return {};
}

bool isRename(const Call& call)
{
    return call.function == "renameat2" || call.function == "renameat";
}

/// Another program exchanges two files.
void exchange(const QByteArray& first, const QByteArray& second)
{
    ::renameat2(AT_FDCWD, at(first).constData(), AT_FDCWD, at(second).constData(), RENAME_EXCHANGE);
}

quint64 statInode(const QByteArray& name)
{
    struct stat info{};
    ::lstat(at(name).constData(), &info);
    return info.st_ino;
}

/// Another program takes the file with this name away.
void takeAway(const QByteArray& name)
{
    ::rename(at(name).constData(), QByteArray(root() + "/aside").constData());
}

} // namespace

/// The rule for each rename of a call: no file gets the name that another one had at the
/// start, no name is hidden, and no file gets a second name.
class NameRule
{
public:
    explicit NameRule(List names)
        : m_names(std::move(names))
    {
    }
    /// `isDone` is false when the call is going to fail.
    void check(const Call& call, bool isDone)
    {
        // Only the file of another program goes back.
        const bool isBack = m_last && call.from == m_last->to && call.to == m_last->from;
        if (!isBack) {
            const auto isOfAnother = [&call](const QByteArray& name) {
                return name != call.from && name.toLower() == call.to.toLower();
            };
            if (!m_names.contains(call.from) || m_renamed.contains(call.from)) {
                m_fault += "a second rename of " + call.from + ". ";
            }
            if (call.to.startsWith('.') || std::ranges::any_of(m_names, isOfAnother)) {
                m_fault += "a wrong new name: " + call.from + " -> " + call.to + ". ";
            }
            if (isDone) {
                m_renamed.append(call.from);
            }
        }
        m_last = call;
    }
    /// Another program can have put a file back at its old name.
    void forgetRenames()
    {
        m_renamed.clear();
    }
    [[nodiscard]] QByteArray fault() const
    {
        return m_fault;
    }

private:
    List m_names;
    List m_renamed;
    std::optional<Call> m_last;
    QByteArray m_fault;
};

class RenameAllTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    /// The files that are there now are the ones that the user saw.
    quint64 start(const List& names, const QString& name)
    {
        return (*m_actions)->renameAll(names, FileCalls::idsIn(desktop(), names), name);
    }
    FileActionResult renameAll(const List& names, const QString& name)
    {
        return m_actions->wait(start(names, name));
    }
    FileActionResult renameAll(const List& names, const QStringList& ids, const QString& name)
    {
        return m_actions->wait((*m_actions)->renameAll(names, ids, name));
    }
    static QStringList idsIn(const DesktopFolderModel& model, const List& names)
    {
        QStringList ids;
        for (const QByteArray& name : names) {
            ids.append(model.data(model.index(model.rowOf(name)), DesktopFolderModel::FileIdRole).toString());
        }
        return ids;
    }
    FileActionResult undo()
    {
        return m_actions->wait((*m_actions)->undo());
    }
    /// Lists that hold some of the new names themselves, for the name "Trip".
    static void shapes()
    {
        QTest::addColumn<QByteArrayList>("entries");
        QTest::addColumn<QByteArrayList>("others");
        QTest::addColumn<QByteArrayList>("expected");
        QTest::newRow("free names") << List{"a", "b", "c"} << List{} << List{"Trip 1", "Trip 2", "Trip 3"};
        QTest::newRow("they have the names already") << List{"Trip 1", "Trip 2"} << List{} << List{"Trip 1", "Trip 2"};
        QTest::newRow("one comes before them")
            << List{"a", "Trip 1", "Trip 2"} << List{} << List{"Trip 3", "Trip 4", "Trip 5"};
        QTest::newRow("two change places") << List{"Trip 2", "Trip 1"} << List{} << List{"Trip 2", "Trip 3"};
        QTest::newRow("three in a circle")
            << List{"Trip 3", "Trip 1", "Trip 2"} << List{} << List{"Trip 3", "Trip 4", "Trip 5"};
        QTest::newRow("two circles") << List{"Trip 2", "Trip 1", "Trip 4", "Trip 3"} << List{}
                                     << List{"Trip 2", "Trip 5", "Trip 6", "Trip 7"};
        QTest::newRow("a circle and others")
            << List{"Trip 2", "Trip 1", "a", "Trip 3"} << List{} << List{"Trip 2", "Trip 4", "Trip 5", "Trip 6"};
        QTest::newRow("another file has a name")
            << List{"a", "Trip 1", "b"} << List{"Trip 2"} << List{"Trip 3", "Trip 4", "Trip 5"};
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        s_guard->resetDesktop();
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
    }

    // ── The names ──────────────────────────────────────────────────────────

    void typedText_data()
    {
        QTest::addColumn<QByteArrayList>("entries");
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QByteArrayList>("expected");
        const List mixed{"photo.png", "note.txt", "folder.d"};
        QTest::newRow("ending of the first") << mixed << "Trip.png" << List{"Trip 1.png", "Trip 2.txt", "Trip 3"};
        QTest::newRow("the approved picture") << List{"Harbor.png", "Old town.png", "Recordings"} << "Trip.png"
                                              << List{"Trip 1.png", "Trip 2.png", "Trip 3"};
        QTest::newRow("no ending") << mixed << "Trip" << List{"Trip 1.png", "Trip 2.txt", "Trip 3"};
        QTest::newRow("a dot in the name") << mixed << "Trip.v2" << List{"Trip.v2 1.png", "Trip.v2 2.txt", "Trip.v2 3"};
        QTest::newRow("ending of another one")
            << mixed << "Trip.txt" << List{"Trip.txt 1.png", "Trip.txt 2.txt", "Trip.txt 3"};
        QTest::newRow("folder first") << List{"folder.d", "photo.png"} << "Trip.png"
                                      << List{"Trip.png 1", "Trip.png 2.png"};
        QTest::newRow("folder with a dot first") << List{"folder.d"} << "Trip.d" << List{"Trip.d 1"};
        QTest::newRow("two endings") << List{"old.tar.gz", "b"} << "Trip.tar.gz" << List{"Trip 1.tar.gz", "Trip 2"};
        QTest::newRow("name with a number") << List{"photo.png"} << "Trip 7.png" << List{"Trip 7 1.png"};
        QTest::newRow("one file twice") << List{"photo.png", "note.txt", "photo.png"} << "Trip"
                                        << List{"Trip 1.png", "Trip 2.txt"};
        QTest::newRow("no UTF-8") << List{"caf\xE9.png", "b.\xE9"} << "Trip" << List{"Trip 1.png", "Trip 2.\xE9"};
        QTest::newRow("control characters")
            << List{"a\n\x1b[1m.png", "b\t"} << "Trip\n\x01" << List{"Trip\n\x01 1.png", "Trip\n\x01 2"};
        QTest::newRow("ending with no UTF-8") << List{"b.\xE9"} << QStringLiteral("Trip.\uFFFD") << List{"Trip 1.\xE9"};
    }

    void typedText()
    {
        QFETCH(const QByteArrayList, entries);
        QFETCH(const QString, typed);
        QFETCH(const QByteArrayList, expected);
        for (const QByteArray& name : entries) {
            QVERIFY(name == "folder.d" || name == "Recordings" ? putFolder(at(name)) : put(at(name), name));
        }
        List unique;
        for (const QByteArray& name : entries) {
            if (!unique.contains(name)) {
                unique.append(name);
            }
        }
        const FileActionResult result = renameAll(entries, typed);
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.action, FileAction::Rename);
        QCOMPARE(result.oldNames, unique);
        QCOMPARE(result.fileNames, expected);
        List sorted = expected;
        std::ranges::sort(sorted);
        QCOMPARE(names(desktop()), sorted);

        QCOMPARE((*m_actions)->undoAction(), FileAction::Rename);
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QVERIFY(undone.isUndo);
        QCOMPARE(undone.oldNames, expected);
        QCOMPARE(undone.undoNames, expected);
        QCOMPARE(undone.fileNames, unique);
        std::ranges::sort(unique);
        QCOMPARE(names(desktop()), unique);
        QVERIFY(!(*m_actions)->canUndo());
    }

    void wrongText_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<FileNameError>("error");
        QTest::newRow("empty") << QString() << FileNameError::Empty;
        QTest::newRow("only the ending") << ".png" << FileNameError::Empty;
        QTest::newRow("a path") << "a/b" << FileNameError::HasSlash;
        QTest::newRow("a folder") << ".." << FileNameError::IsDotOrDotDot;
        QTest::newRow("a folder and the ending") << "..png" << FileNameError::IsDotOrDotDot;
        QTest::newRow("this folder") << "." << FileNameError::IsDotOrDotDot;
        QTest::newRow("NUL") << QString(QStringLiteral("a") + QChar(u'\0')) << FileNameError::HasNul;
        QTest::newRow("half of a character") << QString(QChar(0xD800)) << FileNameError::NotUnicode;
        QTest::newRow("too long") << QString(256, u'x') << FileNameError::TooLong;
    }

    void wrongText()
    {
        QFETCH(const QString, typed);
        QFETCH(const FileNameError, error);
        QVERIFY(put(at("a.png")) && put(at("b.png")));
        const FileActionResult result = renameAll({"a.png", "b.png"}, typed);
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.nameError, error);
        QVERIFY(result.fileNames.isEmpty() && result.oldNames.isEmpty() && !result.reason.isEmpty());
        QCOMPARE(names(desktop()), (List{"a.png", "b.png"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void longNameGetsShorter()
    {
        QVERIFY(put(at("a.png"), "a") && put(at("b.png"), "b"));
        const FileActionResult result = renameAll({"a.png", "b.png"}, QString(255, u'x'));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, (List{QByteArray(249, 'x') + " 1.png", QByteArray(249, 'x') + " 2.png"}));
    }

    void nothingToRename()
    {
        const FileActionResult result = renameAll({}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::NoError);
        QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
    }

    // ── Names that are taken ───────────────────────────────────────────────

    /// A name with another ending is another name.
    void takenNameIsSteppedOver()
    {
        QVERIFY(putAll({"a.png", "b.png", "Trip 1.png", "Trip 2.txt", "Trip 3.png"}));
        const FileActionResult result = renameAll({"a.png", "b.png"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.fileNames, (List{"Trip 2.png", "Trip 4.png"}));
        QCOMPARE(filesNow(),
                 (Files{{"Trip 1.png", "Trip 1.png"},
                        {"Trip 2.png", "a.png"},
                        {"Trip 2.txt", "Trip 2.txt"},
                        {"Trip 3.png", "Trip 3.png"},
                        {"Trip 4.png", "b.png"}}));
    }

    void linkWithNoTargetHasItsName()
    {
        QVERIFY(put(at("a"), "a") && putLink(at("Trip 1"), "nothing"));
        QCOMPARE(renameAll({"a"}, QStringLiteral("Trip")).fileNames, List{"Trip 2"});
        QCOMPARE(linkText(at("Trip 1")), QByteArray("nothing"));
    }

    void entryOfTheListHasANewName_data()
    {
        shapes();
    }

    void entryOfTheListHasANewName()
    {
        QFETCH(const QByteArrayList, entries);
        QFETCH(const QByteArrayList, others);
        QFETCH(const QByteArrayList, expected);
        QVERIFY(putAll(entries + others));
        const Files before = filesNow();
        const FileActionResult result = renameAll(entries, QStringLiteral("Trip"));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.oldNames, entries);
        QCOMPARE(result.fileNames, expected);
        Files after;
        for (const QByteArray& name : others) {
            after.insert(name, name);
        }
        for (qsizetype i = 0; i < entries.size(); ++i) {
            after.insert(expected[i], entries[i]);
        }
        QCOMPARE(filesNow(), after);
        QCOMPARE((*m_actions)->canUndo(), entries != expected);
        if ((*m_actions)->canUndo()) {
            const FileActionResult undone = undo();
            QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
            QCOMPARE(filesNow(), before);
            QVERIFY(!(*m_actions)->canUndo());
        }
    }

    /// Two hard links are two entries with one inode.
    void hardLinks()
    {
        QVERIFY(put(at("Trip 2"), "text") && ::link(at("Trip 2").constData(), at("Trip 1").constData()) == 0
                && ::link(at("Trip 2").constData(), at("Trip 3").constData()) == 0);
        const FileActionResult result = renameAll({"Trip 2", "Trip 1"}, QStringLiteral("Trip"));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        // "Trip 3" is no part of the list, so it is taken.
        QCOMPARE(result.fileNames, (List{"Trip 2", "Trip 4"}));
        QCOMPARE(names(desktop()), (List{"Trip 2", "Trip 3", "Trip 4"}));
        // Another hard link of the entry itself has the name.
        QCOMPARE(renameAll({"Trip 4"}, QStringLiteral("Trip")).fileNames, List{"Trip 1"});
        QCOMPARE(renameAll({"Trip 1", "Trip 2", "Trip 3"}, QStringLiteral("Trip")).fileNames,
                 (List{"Trip 1", "Trip 2", "Trip 3"}));
        QCOMPARE(names(desktop()), (List{"Trip 1", "Trip 2", "Trip 3"}));
    }

    void onlyTheCaseChanges_data()
    {
        QTest::addColumn<bool>("ignores");
        QTest::addColumn<QByteArrayList>("expected");
        // "Trip 2" is the name of another file of the list in another case.
        QTest::newRow("disk that knows case") << false << List{"Trip 1", "Trip 3", "Trip 4"};
        // The own name of the first one is taken too, because no rename uses a hidden name.
        QTest::newRow("disk that ignores case") << true << List{"Trip 4", "Trip 5", "Trip 6"};
    }

    void onlyTheCaseChanges()
    {
        QFETCH(const bool, ignores);
        QFETCH(const QByteArrayList, expected);
        const List entries{"trip 1", "b", "trip 2"};
        FileCalls::setIgnoresCase(ignores);
        QVERIFY(putAll(entries + List{"TRIP 3"}));
        const Files before = filesNow();
        NameRule rule(entries);
        FileCalls::setHook([&rule](const Call& call) {
            if (isRename(call)) {
                rule.check(call, true);
            }
            return 0;
        });
        const FileActionResult result = renameAll(entries, QStringLiteral("Trip"));
        FileCalls::setHook({});
        HOLDS(rule.fault().isEmpty(), rule.fault());
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, expected);
        QCOMPARE(filesNow(),
                 (Files{{"TRIP 3", "TRIP 3"}, {expected[0], "trip 1"}, {expected[1], "b"}, {expected[2], "trip 2"}}));
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QCOMPARE(filesNow(), before);
    }

    void namesThatADiskCanTakeForOne_data()
    {
        QTest::addColumn<QByteArray>("entry");
        QTest::addColumn<QString>("typed");
        QTest::newRow("composed and not") << QByteArray("e\xCC\x81 2") << QStringLiteral("\u00E9");
        QTest::newRow("character that nobody sees") << QByteArray("\u2600\uFE0F 2") << QStringLiteral("\u2600");
    }

    /// The number 2 is the one of the first file for some disks.
    void namesThatADiskCanTakeForOne()
    {
        QFETCH(const QByteArray, entry);
        QFETCH(const QString, typed);
        QVERIFY(putAll({entry, "b"}));
        const QByteArray name = typed.toUtf8();
        QCOMPARE(renameAll({entry, "b"}, typed).fileNames, (List{name + " 1", name + " 3"}));
    }

    // ── The same names again ───────────────────────────────────────────────

    /// The step before stays the next one to undo.
    void noNameChanges()
    {
        const List entries{"Trip 1.png", "Trip 2.txt", "Trip 3"};
        QVERIFY(putAll(entries));
        SUCCEEDS((*m_actions)->makeFolder(QStringLiteral("New folder")));
        const QStringList ids = FileCalls::idsIn(desktop(), entries);
        const FileActionResult result = renameAll(entries, QStringLiteral("Trip.png"));
        QCOMPARE(result.error, FileActionError::NoError);
        QVERIFY(result.failures.isEmpty());
        QCOMPARE(result.oldNames, entries);
        QCOMPARE(result.fileNames, entries);
        QCOMPARE(result.fileIds, ids);
        QCOMPARE((*m_actions)->undoAction(), FileAction::NewFolder);
    }

    void undoHasOnlyChangedNames()
    {
        QVERIFY(putAll({"Trip 1", "a", "Trip 3"}));
        const FileActionResult result = renameAll({"Trip 1", "a", "Trip 3"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.fileNames, (List{"Trip 1", "Trip 2", "Trip 3"}));
        const FileActionResult undone = undo();
        QCOMPARE(undone.error, FileActionError::NoError);
        QCOMPARE(undone.oldNames, List{"Trip 2"});
        QCOMPARE(undone.fileNames, List{"a"});
        QCOMPARE(names(desktop()), (List{"Trip 1", "Trip 3", "a"}));
    }

    /// The names of the first call have a gap, because the files had two of them. The second
    /// call finds these names free.
    void secondCallFillsAGap()
    {
        QVERIFY(putAll({"Trip 2", "Trip 1"}));
        QCOMPARE(renameAll({"Trip 2", "Trip 1"}, QStringLiteral("Trip")).fileNames, (List{"Trip 2", "Trip 3"}));
        QCOMPARE(renameAll({"Trip 2", "Trip 3"}, QStringLiteral("Trip")).fileNames, (List{"Trip 1", "Trip 3"}));
        QCOMPARE(filesNow(), (Files{{"Trip 1", "Trip 2"}, {"Trip 3", "Trip 1"}}));
    }

    // ── The files that the user saw ────────────────────────────────────────

    void otherFileChangesNothing_data()
    {
        QTest::addColumn<QByteArray>("change");
        for (const char* const change :
             {"replaced", "empty", "no id", "id of another one", "too few", "too many", "none"}) {
            QTest::newRow(change) << QByteArray(change);
        }
    }

    /// The check comes before the first rename.
    void otherFileChangesNothing()
    {
        QFETCH(const QByteArray, change);
        const List entries{"a", "b", "c"};
        QVERIFY(putAll(entries));
        const QStringList seen = FileCalls::idsIn(desktop(), entries);
        QStringList ids = seen;
        QByteArray text = "b";
        if (change == "replaced") {
            text = "saved";
            QVERIFY(putAnother(at("b"), text));
        } else if (change == "empty") {
            ids[1].clear();
        } else if (change == "no id") {
            ids[1] = QStringLiteral("b");
        } else if (change == "id of another one") {
            ids[1] = ids[0];
        } else if (change == "too few") {
            ids.removeLast();
        } else if (change == "too many") {
            ids.append(ids[0]);
        } else {
            ids.clear();
        }
        const FileActionResult result = renameAll(entries, ids, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        const bool isEach = ids.size() != entries.size();
        QCOMPARE(result.failures.size(), isEach ? 3 : 1);
        QCOMPARE(result.failures[0].fileName, QByteArray(isEach ? "a" : "b"));
        QVERIFY(result.fileNames.isEmpty() && result.oldNames.isEmpty() && result.fileIds.isEmpty());
        QCOMPARE(filesNow(), (Files{{"a", "a"}, {"b", text}, {"c", "c"}}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// With two ids for one name, nothing tells which one the user saw.
    void nameWithTwoIds()
    {
        QVERIFY(putAll({"a", "b"}));
        const QStringList ids = FileCalls::idsIn(desktop(), {"a", "b"});
        const FileActionResult wrong = renameAll({"a", "b", "a"}, {ids[0], ids[1], ids[1]}, QStringLiteral("Trip"));
        QCOMPARE(wrong.error, FileActionError::ChangedSince);
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        const FileActionResult right = renameAll({"a", "b", "a"}, {ids[0], ids[1], ids[0]}, QStringLiteral("Trip"));
        QCOMPARE(right.error, FileActionError::NoError);
        QCOMPARE(right.fileIds, ids);
    }

    void idsFollowTheFiles_data()
    {
        shapes();
    }

    void idsFollowTheFiles()
    {
        QFETCH(const QByteArrayList, entries);
        QFETCH(const QByteArrayList, others);
        QFETCH(const QByteArrayList, expected);
        for (const bool isNumbering : {false, true}) {
            s_guard->resetDesktop();
            FileCalls::setStat(isNumbering ? numberNames : FileCalls::Stat());
            QVERIFY(putAll(entries + others));
            const Files original = filesNow();
            const QStringList before = FileCalls::idsIn(desktop(), entries);
            const FileActionResult result = renameAll(entries, before, QStringLiteral("Trip"));
            QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
            QCOMPARE(result.fileNames, expected);
            QCOMPARE(result.fileIds, FileCalls::idsIn(desktop(), expected));
            QVERIFY(isNumbering || result.fileIds == before);

            if (entries != expected) {
                const FileActionResult undone = undo();
                QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
                QCOMPARE(undone.fileIds, FileCalls::idsIn(desktop(), undone.fileNames));
            }
            QCOMPARE(filesNow(), original);
        }
    }

    void secondTryAfterARefusal_data()
    {
        shapes();
    }

    /// Another program saves a file at each rename. The model reads the folder again, and
    /// a second try with its ids works.
    void secondTryAfterARefusal()
    {
        QFETCH(const QByteArrayList, entries);
        QFETCH(const QByteArrayList, others);
        for (int wanted = -1;; ++wanted) {
            FileCalls::reset();
            s_guard->resetDesktop();
            m_actions = std::make_unique<Actions>();
            QVERIFY(putAll(entries + others));
            // The threads of the model call the hook too, so it is there before them.
            QByteArray saved;
            std::atomic<bool> isOn = false;
            FileCalls::setHook([&, calls = 0](const Call& call) mutable {
                if (isOn && isRename(call) && calls++ == wanted) {
                    saved = call.from;
                    putAnother(at(saved), "saved");
                }
                return 0;
            });
            const DesktopFolderModel model;
            const auto isRead = [&model](const List& list) {
                return std::ranges::all_of(list, [&model](const QByteArray& name) {
                    return model.rowOf(name) >= 0 && idsIn(model, {name}) == FileCalls::idsIn(desktop(), {name});
                });
            };
            QTRY_VERIFY_WITH_TIMEOUT(isRead(entries), 30000);
            const QStringList seen = idsIn(model, entries);
            if (wanted < 0) {
                saved = entries.constLast();
                QVERIFY(putAnother(at(saved), "saved"));
            }
            isOn = true;
            const FileActionResult result = renameAll(entries, seen, QStringLiteral("Trip"));
            isOn = false;
            if (saved.isEmpty()) {
                break;
            }
            QCOMPARE(result.error, FileActionError::ChangedSince);
            const List present = names(desktop());
            QCOMPARE(present.size(), (entries + others).size());
            QVERIFY(filesNow().values().contains("saved"));
            const Files before = filesNow();
            QTRY_VERIFY_WITH_TIMEOUT(isRead(present), 30000);
            const FileActionResult second = renameAll(present, idsIn(model, present), QStringLiteral("Next"));
            QVERIFY2(second.error == FileActionError::NoError, qPrintable(second.reason));
            QCOMPARE(filesNow().values(), before.values());
            SUCCEEDS((*m_actions)->undo());
            QCOMPARE(filesNow(), before);
        }
    }

    void undoLeavesAnotherFile()
    {
        QVERIFY(putAll({"a", "b", "c"}));
        SUCCEEDS(start({"a", "b", "c"}, QStringLiteral("Trip")));
        QVERIFY(putAnother(at("Trip 2"), "saved"));
        const FileActionResult result = undo();
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("Trip 2"));
        QCOMPARE(result.fileNames, (List{"a", "c"}));
        QCOMPARE(filesNow(), (Files{{"Trip 2", "saved"}, {"a", "a"}, {"c", "c"}}));
    }

    void oneRenameTellsTheIdToo_data()
    {
        QTest::addColumn<bool>("isNumbering");
        QTest::newRow("disk with a number for each file") << false;
        QTest::newRow("disk with a number for each name") << true;
    }

    void oneRenameTellsTheIdToo()
    {
        QFETCH(const bool, isNumbering);
        FileCalls::setStat(isNumbering ? numberNames : FileCalls::Stat());
        QVERIFY(put(at("a"), "a"));
        const QString old = FileCalls::idAt(at("a"));
        const auto rename = [this, &old](const QString& name) {
            return m_actions->wait((*m_actions)->rename("a", old, name));
        };
        QCOMPARE(rename(QStringLiteral("a")).fileIds, QStringList{old});
        const QStringList renamed = rename(QStringLiteral("b")).fileIds;
        QCOMPARE(renamed, QStringList{FileCalls::idAt(at("b"))});
        QCOMPARE(undo().fileIds, QStringList{old});
        const FileActionResult wrong = rename(QStringLiteral("a/b"));
        QCOMPARE(wrong.error, FileActionError::InvalidName);
        QCOMPARE(wrong.fileIds, QStringList());
    }

    // ── Faults ─────────────────────────────────────────────────────────────

    /// The check comes before the first rename.
    void missingEntryChangesNothing_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<FileActionError>("error");
        QTest::addColumn<FileNameError>("nameError");
        QTest::newRow("gone") << QByteArray("gone") << FileActionError::SourceMissing << FileNameError::Empty;
        const auto wrong = [](const char* tag, const QByteArray& name, FileNameError error) {
            QTest::newRow(tag) << name << FileActionError::InvalidName << error;
        };
        wrong("a path", "../b", FileNameError::HasSlash);
        wrong("the folder above", "..", FileNameError::IsDotOrDotDot);
        wrong("a full path", at("b"), FileNameError::HasSlash);
        wrong("too long", QByteArray(300, 'x'), FileNameError::TooLong);
        wrong("empty", {}, FileNameError::Empty);
    }

    void missingEntryChangesNothing()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const FileActionError, error);
        QVERIFY(putAll({"a", "b"}));
        const FileActionResult result = renameAll({"a", name, "b"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, error);
        QFETCH(const FileNameError, nameError);
        QCOMPARE(result.nameError, nameError);
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, name);
        QVERIFY(result.fileNames.isEmpty() && result.oldNames.isEmpty());
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void nameThatCannotBeRead()
    {
        QVERIFY(putAll({"a", "b", "c"}));
        FileCalls::setHook([](const Call& call) {
            return call.function == "statx" && call.from == "Trip 2" ? EIO : 0;
        });
        const FileActionResult result = renameAll({"a", "b", "c"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY(result.reason.contains(QLatin1String("Trip 2")));
        QCOMPARE(result.fileNames, (List{"Trip 1", "Trip 3"}));
        QCOMPARE(names(desktop()), (List{"Trip 1", "Trip 3", "b"}));
    }

    /// The limit of this disk is less than 255 bytes.
    void diskWithShorterNames()
    {
        QVERIFY(putAll({"a", "b"}));
        FileCalls::setHook([](const Call& call) {
            return call.from.size() > 100 || call.to.size() > 100 ? ENAMETOOLONG : 0;
        });
        const FileActionResult result = renameAll({"a", "b"}, QString(200, u'x'));
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.nameError, FileNameError::TooLong);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(names(desktop()), (List{"a", "b"}));
    }

    /// Another program takes each name just before the rename.
    void eachNumberIsTaken()
    {
        QVERIFY(putAll({"a", "b"}));
        int renames = 0;
        FileCalls::setHook([&renames](const Call& call) {
            renames += isRename(call) ? 1 : 0;
            return isRename(call) ? EEXIST : 0;
        });
        const FileActionResult result = renameAll({"a", "b"}, QStringLiteral("Trip"));
        QCOMPARE(renames, 10000 + 2); // one more number for each file
        QCOMPARE(result.error, FileActionError::Exists);
        QCOMPARE(result.failures.size(), 2);
        QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
        QCOMPARE(names(desktop()), (List{"a", "b"}));
    }

    void diskWithNoSafeRename()
    {
        QVERIFY(putAll({"a", "b"}));
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" ? EINVAL : 0;
        });
        const FileActionResult result = renameAll({"a", "b"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::NotSupported);
        QCOMPARE(result.failures.size(), 2);
        QVERIFY(result.fileNames.isEmpty());
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void oneThatFailsStopsNoOther()
    {
        QVERIFY(putAll({"a", "b", "c"}));
        FileCalls::setHook([](const Call& call) {
            return isRename(call) && call.from == "b" ? EACCES : 0;
        });
        const FileActionResult result = renameAll({"a", "b", "c"}, QStringLiteral("Trip"));
        FileCalls::reset();
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("b"));
        QCOMPARE(result.oldNames, (List{"a", "c"}));
        QCOMPARE(result.fileNames, (List{"Trip 1", "Trip 3"}));
        QCOMPARE(filesNow(), (Files{{"Trip 1", "a"}, {"Trip 3", "c"}, {"b", "b"}}));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(desktop()), (List{"a", "b", "c"}));
    }

    /// The disk did the rename, but it tells neither that nor what has the new name.
    void placeThatNobodyKnows()
    {
        QVERIFY(putAll({"a", "b"}));
        FileCalls::setHook([isAway = false](const Call& call) mutable {
            if (isRename(call) && call.from == "a") {
                isAway = true;
                ::rename(at("a").constData(), at("Trip 1").constData());
                return EIO;
            }
            return isAway && call.function == "statx" && call.from == "Trip 1" ? EIO : 0;
        });
        const FileActionResult result = renameAll({"a", "b"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.reason.contains(QLatin1String("It can have the name \"Trip 1\" now")),
                 qPrintable(result.reason));
        QCOMPARE(result.oldNames, (List{"a", "b"}));
        QCOMPARE(result.fileNames, (List{"Trip 1", "Trip 2"}));
        QCOMPARE(result.fileIds, FileCalls::idsIn(desktop(), result.fileNames));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(filesNow(), (Files{{"a", "a"}, {"b", "b"}}));
    }

    /// Another program exchanges two files of the call, before a rename or before the look after
    /// it. The file at the new name stays there, because the way back could give it the old name of
    /// the other one. The undo gives back what the other program made.
    void exchangeByAnotherProgram_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<QByteArray>("name"); // which the call to the disk has
        QTest::addColumn<QByteArrayList>("pair");
        QTest::addColumn<QByteArrayList>("after"); // the files a, b and c have these names
        QTest::addColumn<QByteArrayList>("undone");
        QTest::addColumn<QByteArrayList>("renamed"); // the old names in the result
        QTest::newRow("before the first rename")
            << QByteArray("renameat2") << QByteArray("a") << List{"a", "b"} << List{"b", "Trip 1", "Trip 3"}
            << List{"b", "a", "c"} << List{"a", "c"};
        QTest::newRow("before the second rename")
            << QByteArray("renameat2") << QByteArray("b") << List{"b", "c"} << List{"Trip 1", "c", "Trip 2"}
            << List{"a", "c", "b"} << List{"a", "b"};
        QTest::newRow("after the first rename")
            << QByteArray("statx") << QByteArray("Trip 1") << List{"Trip 1", "b"} << List{"b", "Trip 1", "Trip 3"}
            << List{"b", "a", "c"} << List{"a", "c"};
    }

    void exchangeByAnotherProgram()
    {
        QFETCH(const QByteArray, function);
        QFETCH(const QByteArray, name);
        QFETCH(const QByteArrayList, pair);
        QFETCH(const QByteArrayList, after);
        QFETCH(const QByteArrayList, undone);
        QFETCH(const QByteArrayList, renamed);
        QVERIFY(putAll({"a", "b", "c"}));
        FileCalls::setHook([&, hasRenamed = false, isDone = false](const Call& call) mutable {
            const bool isIt = call.function == function && call.from == name && (hasRenamed || function != "statx");
            hasRenamed = hasRenamed || isRename(call);
            if (isIt && !isDone) {
                isDone = true;
                exchange(pair[0], pair[1]);
            }
            return 0;
        });
        const FileActionResult result = renameAll({"a", "b", "c"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        QCOMPARE(filesNow(), (Files{{after[0], "a"}, {after[1], "b"}, {after[2], "c"}}));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(result.oldNames, renamed);
        QCOMPARE(result.fileIds, FileCalls::idsIn(desktop(), result.fileNames));
        QVERIFY2(result.reason.contains(QLatin1String("It has the name \"Trip ")), qPrintable(result.reason));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(filesNow(), (Files{{undone[0], "a"}, {undone[1], "b"}, {undone[2], "c"}}));
    }

    void exchangeDuringTheUndo_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<QByteArrayList>("pair");
        QTest::newRow("before the rename") << QByteArray("renameat2") << List{"Trip 1", "Trip 2"};
        QTest::newRow("after the rename") << QByteArray("statx") << List{"a", "Trip 2"};
    }

    void exchangeDuringTheUndo()
    {
        QFETCH(const QByteArray, function);
        QFETCH(const QByteArrayList, pair);
        // "Trip 2" keeps its name, so the undo step does not have it, but it is a file of the call.
        QVERIFY(putAll({"a", "Trip 2"}));
        SUCCEEDS(start({"a", "Trip 2"}, QStringLiteral("Trip")));
        FileCalls::setHook([&, hasRenamed = false, isDone = false](const Call& call) mutable {
            const bool isIt =
                function == "statx" ? hasRenamed && call.function == function && call.from == "a" : isRename(call);
            hasRenamed = hasRenamed || isRename(call);
            if (isIt && !isDone) {
                isDone = true;
                exchange(pair[0], pair[1]);
            }
            return 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        QCOMPARE(filesNow(), (Files{{"a", "Trip 2"}, {"Trip 2", "a"}}));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.oldNames, List{"Trip 1"});
        QCOMPARE(result.fileNames, List{"a"});
        QCOMPARE(result.fileIds, QStringList{FileCalls::idAt(at("a"))});
    }

    void savedAndLostAnswer_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("isUndo");
        for (const bool isUndo : {false, true}) {
            const QByteArray where = isUndo ? ", undo" : ", rename";
            QTest::newRow(QByteArray("fault" + where).constData()) << EIO << isUndo;
            // Another program can really have the name then, so no undo step has the file.
            QTest::newRow(QByteArray("name is taken" + where).constData()) << EEXIST << isUndo;
            QTest::newRow(QByteArray("source is missing" + where).constData()) << ENOENT << isUndo;
        }
    }

    /// Another program saves the file just before the rename. The disk renames the new file and
    /// reports an error.
    void savedAndLostAnswer()
    {
        QFETCH(const int, error);
        QFETCH(const bool, isUndo);
        QVERIFY(putAll({"a", "b"}));
        if (isUndo) {
            SUCCEEDS(start({"a", "b"}, QStringLiteral("Trip")));
        }
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (isDone || !isRename(call)) {
                return 0;
            }
            isDone = true;
            putAnother(at(call.from), "saved");
            ::rename(at(call.from).constData(), at(call.to).constData());
            return error;
        });
        const FileActionResult result = isUndo ? undo() : renameAll({"a", "b"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        const QByteArray old = isUndo ? "Trip 1" : "a";
        const QByteArray now = isUndo ? "a" : "Trip 1";
        const List second = isUndo ? List{"Trip 2", "b"} : List{"b", "Trip 2"};
        QCOMPARE(filesNow(), (Files{{now, "saved"}, {second[1], "b"}}));
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, old);
        const QString text =
            QLatin1String("It can have the name \"") + QString::fromUtf8(now) + QLatin1String("\" now");
        QVERIFY2(result.reason.contains(text), qPrintable(result.reason));
        const bool isTold = error == EIO;
        QCOMPARE(result.oldNames, isTold ? (List{old, second[0]}) : List{second[0]});
        QCOMPARE(result.fileNames, isTold ? (List{now, second[1]}) : List{second[1]});
        QCOMPARE(result.fileIds, FileCalls::idsIn(desktop(), result.fileNames));
        if (!isUndo) {
            SUCCEEDS((*m_actions)->undo());
            QCOMPARE(filesNow(), (Files{{isTold ? "a" : "Trip 1", "saved"}, {"b", "b"}}));
        }
    }

    /// Each name has its own number, and an open file tells the old one.
    void lostAnswerWithAnOldNumber()
    {
        QVERIFY(putAll({"a"}));
        std::atomic<bool> hasRenamed = false;
        const quint64 old = statInode("a");
        FileCalls::setStat([&hasRenamed, old](const QByteArray& path, struct statx& info) {
            if (hasRenamed && path.endsWith("/Trip 1")) {
                info.stx_ino = old + 1;
            }
        });
        FileCalls::setHook([&hasRenamed](const Call& call) {
            if (!isRename(call) || hasRenamed) {
                return 0;
            }
            ::rename(at("a").constData(), at("Trip 1").constData());
            hasRenamed = true;
            return EIO;
        });
        FileCalls::setStatError([&hasRenamed](const QByteArray&, int) {
            return hasRenamed ? EIO : 0;
        });
        const FileActionResult result = renameAll({"a"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        FileCalls::setStatError({});
        QCOMPARE(names(desktop()), List{"Trip 1"});
        QCOMPARE(result.fileNames, List{"Trip 1"});
        QVERIFY2(result.reason.contains(QLatin1String("It can have the name \"Trip 1\" now")),
                 qPrintable(result.reason));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(filesNow(), (Files{{"a", "a"}}));
    }

    /// The disk makes the number only from the name, so a new file at the old name has the number
    /// of the renamed one.
    void newFileAtTheOldName()
    {
        for (const int error : {EIO, EEXIST}) {
            s_guard->resetDesktop();
            m_actions = std::make_unique<Actions>();
            QVERIFY(putOn(NameNumbers, {"a"}, {}));
            FileCalls::setHook([error, isDone = false](const Call& call) mutable {
                if (isDone || !isRename(call)) {
                    return 0;
                }
                isDone = true;
                ::rename(at("a").constData(), at("Trip 1").constData());
                put(at("a"), "foreign");
                return error;
            });
            const FileActionResult result = renameAll({"a"}, QStringLiteral("Trip"));
            FileCalls::setHook({});
            QCOMPARE(filesNow(), (Files{{"Trip 1", "a"}, {"a", "foreign"}}));
            QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
            QCOMPARE(result.fileNames, List{"Trip 1"});
        }
    }

    void oldNameThatCannotBeRead_data()
    {
        QTest::addColumn<bool>("isDone");
        QTest::addColumn<bool>("isEach");
        QTest::addColumn<bool>("isOther");
        QTest::newRow("not done") << false << false << false;
        QTest::newRow("not done, no look") << false << true << false;
        QTest::newRow("done, no look") << true << true << false;
        QTest::newRow("another file has the name") << false << false << true;
    }

    /// The disk reports an error, and then it cannot read the old name. With `isEach`, it cannot
    /// read the new one too.
    void oldNameThatCannotBeRead()
    {
        QFETCH(const bool, isDone);
        QFETCH(const bool, isEach);
        QFETCH(const bool, isOther);
        for (const bool isUndo : {false, true}) {
            s_guard->resetDesktop();
            m_actions = std::make_unique<Actions>();
            QVERIFY(putAll({"a"}));
            if (isUndo) {
                SUCCEEDS(start({"a"}, QStringLiteral("Trip")));
            }
            const QByteArray from = isUndo ? "Trip 1" : "a";
            const QByteArray to = isUndo ? "a" : "Trip 1";
            FileCalls::setHook([&, hasFailed = false](const Call& call) mutable {
                if (isRename(call)) {
                    hasFailed = true;
                    if (isDone) {
                        ::rename(at(from).constData(), at(to).constData());
                    }
                    return isOther && !put(at(to), "other") ? ENOSPC : EIO;
                }
                const bool isRefused = call.from == from || (isEach && call.from == to);
                return hasFailed && call.function == "statx" && isRefused ? EIO : 0;
            });
            const FileActionResult result = isUndo ? undo() : renameAll({"a"}, QStringLiteral("Trip"));
            FileCalls::setHook({});
            QCOMPARE(result.error, FileActionError::OtherError);
            QCOMPARE(result.failures.size(), 1);
            QVERIFY(result.fileNames.isEmpty());
            QVERIFY(isUndo || !(*m_actions)->canUndo());
            const QString place = QStringLiteral(". It can have the name \"%1\" now").arg(QLatin1String(to));
            QVERIFY2(result.failures[0].reason.endsWith(place) == isEach, qPrintable(result.failures[0].reason));
            QCOMPARE(content(at(isDone ? to : from)), QByteArray("a"));
        }
    }

    void fileThatIsGoneIsMissing()
    {
        QVERIFY(putAll({"a", "b"}));
        FileCalls::setHook([](const Call& call) {
            if (isRename(call) && call.from == "a") {
                takeAway("a");
            }
            return 0;
        });
        const FileActionResult result = renameAll({"a", "b"}, QStringLiteral("Trip"));
        clear(root() + "/aside");
        QCOMPARE(result.error, FileActionError::SourceMissing);
        QVERIFY2(!result.reason.contains(QLatin1String("the name")), qPrintable(result.reason));
        QCOMPARE(result.fileNames, List{"Trip 2"});
    }

    /// Another program saves the file at its new name before the last look. The result has the id of
    /// the new file, but the undo does not touch it.
    void savedBeforeTheLastLook()
    {
        QVERIFY(putAll({"a"}));
        bool isFresh = true;
        FileCalls::setHook([&isFresh, hasRenamed = false, looks = 0](const Call& call) mutable {
            hasRenamed = hasRenamed || isRename(call);
            if (hasRenamed && call.function == "statx" && call.from == "Trip 1") {
                isFresh = isFresh && (call.flags & AT_STATX_FORCE_SYNC) != 0;
                if (++looks == 2) {
                    putAnother(at("Trip 1"), "saved");
                }
            }
            return 0;
        });
        const FileActionResult result = renameAll({"a"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        QVERIFY(isFresh);
        QCOMPARE(filesNow(), (Files{{"Trip 1", "saved"}}));
        QCOMPARE(result.fileIds, QStringList{FileCalls::idAt(at("Trip 1"))});
        QCOMPARE(undo().error, FileActionError::ChangedSince);
        QCOMPARE(filesNow(), (Files{{"Trip 1", "saved"}}));
    }

    /// Another program saves the file before the rename, and its file cannot go back.
    void foreignFileThatCannotGoBack_data()
    {
        QTest::addColumn<bool>("isAway");
        QTest::newRow("the old name is taken") << false;
        QTest::newRow("the file is away") << true;
    }

    void foreignFileThatCannotGoBack()
    {
        QFETCH(const bool, isAway);
        QVERIFY(putAll({"a"}));
        FileCalls::setHook([isAway, calls = 0](const Call& call) mutable {
            if (isRename(call) && ++calls == 1) {
                putAnother(at("a"), "saved");
            } else if (isRename(call) && isAway) {
                takeAway("Trip 1");
            } else if (isRename(call)) {
                put(at("a"), "new");
            }
            return 0;
        });
        const FileActionResult result = renameAll({"a"}, QStringLiteral("Trip"));
        FileCalls::setHook({});
        clear(root() + "/aside");
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.reason.contains(QLatin1String("It has the name \"Trip 1\" now")), !isAway);
        QCOMPARE(result.fileNames, isAway ? List{} : List{"Trip 1"});
        QCOMPARE((*m_actions)->canUndo(), !isAway);
        if (!isAway) {
            QCOMPARE(filesNow(), (Files{{"Trip 1", "saved"}, {"a", "new"}}));
            clear(at("a"));
            SUCCEEDS((*m_actions)->undo());
            QCOMPARE(filesNow(), (Files{{"a", "saved"}}));
        }
    }

    /// An event at each rename, one time or from there on. No file is lost, the result
    /// has the name of each one, and one undo brings each one back.
    void resultIsWhatIsOnTheDisk_data()
    {
        shapes();
    }

    void resultIsWhatIsOnTheDisk()
    {
        QFETCH(QByteArrayList, entries);
        QFETCH(const QByteArrayList, others);
        enum Event {
            Fault,
            Faults,
            LostAnswer, // the disk does it and reports an error
            LostAnswers,
            LostAsTaken, // the same, but the disk says that the name is taken
            Taken,
            Changed,
            ChangedAndTaken, // the old name is taken before the file of the other program goes back
            Gone,
            EventCount
        };
        const List typed = entries;
        int runs = 0;
        for (int disk = AnyDisk; disk < DiskCount; ++disk) {
            entries = typed;
            for (QByteArray& name : entries) {
                name = ignoresCase(disk) ? name.toLower() : name;
            }
            for (int event = Fault; event < 2 * EventCount; ++event) {
                const bool isUndo = event >= EventCount;
                const int kind = event % EventCount;
                for (int wanted = 0;; ++wanted) {
                    s_guard->resetDesktop();
                    m_actions = std::make_unique<Actions>();
                    QVERIFY(putOn(disk, entries, others));
                    const Files original = filesNow();
                    if (isUndo) {
                        QCOMPARE(renameAll(entries, QStringLiteral("Trip")).error, FileActionError::NoError);
                    }
                    const Files before = filesNow();
                    NameRule rule(isUndo ? List{} : entries);
                    int calls = 0;
                    List gone;
                    List foreign;
                    const auto put = [&](const QByteArray& name) {
                        TrashTest::put(at(name), "foreign");
                        foreign.append(name);
                    };
                    FileCalls::setHook([&](const Call& call) {
                        if (!isRename(call)) {
                            return 0;
                        }
                        const int now = calls++;
                        const bool isLost = kind == LostAnswer || kind == LostAnswers || kind == LostAsTaken;
                        if (!isUndo) {
                            rule.check(call, false);
                        }
                        if (kind == ChangedAndTaken && now == wanted + 1 && call.to == foreign.value(0)) {
                            put(call.to);
                            return 0;
                        }
                        if (now < wanted || (now > wanted && kind != Faults && kind != LostAnswers)) {
                            return 0;
                        }
                        const QByteArray from = stored(call.from, disk);
                        if (kind == Fault || kind == Faults) {
                            return EIO;
                        }
                        const bool isFree = stored(call.to, disk).isEmpty();
                        if (isLost) {
                            if (isFree) {
                                ::rename(at(from).constData(), at(call.to).constData());
                            }
                            return isFree && kind != LostAsTaken ? EIO : EEXIST;
                        }
                        if (kind == Taken) {
                            if (isFree) {
                                put(call.to);
                            }
                            return 0;
                        }
                        takeAway(from);
                        gone.append(from);
                        if (kind != Gone) {
                            put(from);
                        }
                        return 0;
                    });
                    const quint64 id = isUndo ? (*m_actions)->undo() : start(entries, QStringLiteral("Trip"));
                    const FileActionResult result = m_actions->wait(id);
                    FileCalls::setHook({});
                    clear(root() + "/aside");
                    if (calls <= wanted) {
                        break;
                    }
                    ++runs;
                    const QByteArray where = "disk " + QByteArray::number(disk) + (isUndo ? ", undo" : ", rename")
                        + ", event " + QByteArray::number(kind) + " at " + QByteArray::number(wanted) + ": "
                        + result.reason.toUtf8() + ". ";
                    const QByteArray difference = differenceTo(result, before, gone, foreign);
                    HOLDS(difference.isEmpty(), where + difference);
                    HOLDS(rule.fault().isEmpty(), where + rule.fault());
                    // A rename goes on to the next number, but an undo has only one name.
                    const bool isAllDone =
                        kind == LostAnswer || kind == LostAnswers || kind == LostAsTaken || (kind == Taken && !isUndo);
                    if (isAllDone) {
                        HOLDS(result.error == FileActionError::NoError, where);
                    } else {
                        HOLDS(result.error != FileActionError::NoError, where);
                    }
                    if (!isUndo && (isAllDone || kind == Fault || kind == Faults) && (*m_actions)->canUndo()) {
                        const FileActionResult undone = undo();
                        HOLDS(undone.error == FileActionError::NoError, where + "undo: " + undone.reason.toUtf8());
                        Files expected = original;
                        for (const QByteArray& name : foreign) {
                            expected.insert(name, "foreign");
                        }
                        HOLDS(filesNow() == expected, where);
                    }
                }
            }
        }
        QVERIFY(runs > 0);
    }

    void fileThatGoesAwayAtAnyTime_data()
    {
        shapes();
    }

    /// Another program takes one file away before any call to the disk.
    void fileThatGoesAwayAtAnyTime()
    {
        QFETCH(QByteArrayList, entries);
        QFETCH(const QByteArrayList, others);
        const List typed = entries;
        int runs = 0;
        for (int disk = AnyDisk; disk < DiskCount; ++disk) {
            entries = typed;
            for (QByteArray& name : entries) {
                name = ignoresCase(disk) ? name.toLower() : name;
            }
            for (int victim = 0; victim < entries.size(); ++victim) {
                for (int wanted = 0;; ++wanted) {
                    s_guard->resetDesktop();
                    m_actions = std::make_unique<Actions>();
                    QVERIFY(putOn(disk, entries, others));
                    const Files before = filesNow();
                    const QStringList ids = FileCalls::idsIn(desktop(), entries);
                    int calls = 0;
                    List gone;
                    FileCalls::setHook([&](const Call& call) {
                        if (!isRename(call) && call.function != "statx" && call.function != "openat") {
                            return 0;
                        }
                        if (call.folder == desktop() && calls++ == wanted) {
                            const List present = names(desktop());
                            gone.append(present[victim]);
                            takeAway(gone[0]);
                        }
                        return 0;
                    });
                    const FileActionResult result = renameAll(entries, ids, QStringLiteral("Trip"));
                    FileCalls::setHook({});
                    clear(root() + "/aside");
                    if (calls <= wanted) {
                        break;
                    }
                    ++runs;
                    const QByteArray difference = differenceTo(result, before, gone, {});
                    HOLDS(difference.isEmpty(),
                          "disk " + QByteArray::number(disk) + ", call " + QByteArray::number(wanted) + ", gone "
                              + gone[0] + ": " + result.reason.toUtf8() + ". " + difference);
                }
            }
        }
        QVERIFY(runs > 0);
    }

    /// Random names, and other programs that change the files before random calls. The rule for
    /// the names holds for each rename, no file is lost, and the result is what the disk has.
    void anyNamesAndEvents()
    {
        enum Event {
            NewFile,
            Saved,
            Gone,
            Exchanged,
            Moved, // to a name that a file of the call had, or to a new name
            EventCount
        };
        const List pool{"a",      "b.png",  "c.txt",      "Trip 1",     "Trip 2",     "Trip 3",    "Trip 4",
                        "trip 1", "trip 3", "Trip 1.png", "Trip 2.png", "TRIP 2.png", "Trip 5.txt"};
        int renames = 0;
        int events = 0;
        int lost = 0;
        for (quint32 seed = 0; seed < 3000; ++seed) {
            QRandomGenerator random(seed);
            const QByteArray where = "seed " + QByteArray::number(seed) + ": ";
            const int disk = random.bounded(int(DiskCount));
            // One entry for each name, also on a disk that ignores case.
            List all;
            for (qsizetype count = random.bounded(1, 9); count > 0; --count) {
                const QByteArray& name = pool[random.bounded(pool.size())];
                const auto isSame = [&](const QByteArray& other) {
                    return ignoresCase(disk) ? other.toLower() == name.toLower() : other == name;
                };
                if (std::ranges::none_of(all, isSame)) {
                    all.append(name);
                }
            }
            const List entries = all.first(random.bounded(1, int(all.size()) + 1));
            s_guard->resetDesktop();
            m_actions = std::make_unique<Actions>();
            QVERIFY(putOn(disk, entries, all.sliced(entries.size())));
            const Files before = filesNow();

            QMap<int, int> plan; // the call to the disk, and what happens before it
            for (int count = random.bounded(4); count > 0; --count) {
                plan.insert(random.bounded(14 * int(entries.size())), random.bounded(int(EventCount)));
            }
            List texts = before.values(); // of all files that must be there
            List touched;
            int fresh = 0;
            QMap<QByteArray, QByteArray> given; // the name that a rename gave to a file
            const auto anyFile = [&] {
                const List present = names(desktop());
                return present.isEmpty() ? QByteArray() : present[random.bounded(present.size())];
            };
            const auto isFree = [&](const QByteArray& name) {
                return stored(name, disk).isEmpty();
            };
            const auto change = [&](int event) {
                ++events;
                const QByteArray file = anyFile();
                const QByteArray other = random.bounded(2) == 0 ? entries[random.bounded(entries.size())]
                                                                : "Trip " + QByteArray::number(random.bounded(1, 9));
                const QByteArray text = "foreign " + QByteArray::number(++fresh);
                if (event == NewFile) {
                    if (isFree(other)) {
                        put(at(other), text);
                        texts.append(text);
                        touched.append(text);
                    }
                    return;
                }
                if (file.isEmpty()) {
                    return;
                }
                touched.append(content(at(file)));
                given.remove(content(at(file)));
                if (event == Saved || event == Gone) {
                    texts.removeOne(content(at(file)));
                    takeAway(file);
                    clear(root() + "/aside");
                }
                if (event == Saved) {
                    put(at(file), text);
                    texts.append(text);
                    touched.append(text);
                } else if (event == Exchanged) {
                    const QByteArray second = anyFile();
                    touched.append(content(at(second)));
                    given.remove(content(at(second)));
                    exchange(file, second);
                } else if (event == Moved && isFree(other)) {
                    ::rename(at(file).constData(), at(other).constData());
                }
            };
            NameRule rule(entries);
            QByteArray sourceBefore; // the last rename, for the way back
            QByteArray targetBefore;
            int calls = 0;
            int lastEvent = -1;
            int lastRename = -1;
            bool isUndo = false;
            const auto hook = [&](const Call& call) {
                if (call.folder != desktop()
                    || (!isRename(call) && call.function != "statx" && call.function != "openat")) {
                    return 0;
                }
                const int now = calls++;
                if (plan.contains(now)) {
                    lastEvent = now;
                    change(plan[now]);
                    rule.forgetRenames();
                }
                if (!isRename(call)) {
                    return 0;
                }
                ++renames;
                lastRename = now;
                const QByteArray from = stored(call.from, disk);
                const bool works = !from.isEmpty() && isFree(call.to);
                if (!isUndo) {
                    rule.check(call, works);
                }
                const bool isBack = call.from == targetBefore && call.to == sourceBefore;
                sourceBefore = call.from;
                targetBefore = call.to;
                if (!works) {
                    return 0;
                }
                if (isBack) {
                    given.remove(content(at(from)));
                } else {
                    given[content(at(from))] = call.to;
                }
                // The disk does the rename and reports an error.
                const int kind = random.bounded(20);
                if (kind < 3) {
                    ++lost;
                    ::rename(at(from).constData(), at(call.to).constData());
                    return kind == 0 ? EEXIST : kind == 1 ? ENOENT : EIO;
                }
                return 0;
            };
            // Each file that a rename of the library put somewhere is there with a word about it.
            const auto untold = [&](const FileActionResult& result) -> QByteArray {
                const Files files = filesNow();
                for (auto it = files.cbegin(); disk != HardLinks && it != files.cend(); ++it) {
                    const auto isInText = [&it](const FileActionFailure& failure) {
                        return failure.reason.contains(QLatin1Char('"') + QString::fromUtf8(it.key())
                                                       + QLatin1String("\" now"));
                    };
                    if (given.value(it.value()) == it.key() && !result.fileNames.contains(it.key())
                        && std::ranges::none_of(result.failures, isInText)) {
                        return it.value() + " is at " + it.key()
                            + ", and nothing tells that: " + result.reason.toUtf8();
                    }
                }
                return {};
            };
            FileCalls::setHook(hook);
            const FileActionResult result = renameAll(entries, QStringLiteral("Trip"));
            FileCalls::setHook({});
            HOLDS(rule.fault().isEmpty(), where + rule.fault());
            const auto sorted = [](List list) {
                std::ranges::sort(list);
                return list;
            };
            const Files after = filesNow();
            HOLDS(sorted(after.values()) == sorted(texts), where + "a file is lost");
            // A file that no other program touched has its old name, or the one of the result.
            for (auto it = after.cbegin(); disk != HardLinks && it != after.cend(); ++it) {
                if (!touched.contains(it.value())) {
                    const qsizetype index = result.oldNames.indexOf(it.value());
                    const QByteArray name = index < 0 ? it.value() : result.fileNames[index];
                    HOLDS(it.key() == name, where + it.value() + " has the name " + it.key() + " and not " + name);
                    HOLDS(it.key() == it.value() || !entries.contains(it.key()),
                          where + it.key() + " changed its file");
                }
            }
            // The last look comes after the last rename.
            for (qsizetype i = 0; lastEvent < lastRename && i < result.fileNames.size(); ++i) {
                HOLDS(after.contains(result.fileNames[i]), where + "nothing has the name " + result.fileNames[i]);
                HOLDS(result.fileIds[i] == FileCalls::idAt(at(result.fileNames[i])), where + "another id");
            }
            if (lastEvent < 0) {
                HOLDS(result.error == FileActionError::NoError, where + result.reason.toUtf8());
                HOLDS(result.oldNames == entries, where + "not each file is in the result");
            }
            HOLDS(untold(result).isEmpty(), where + untold(result));
            if ((*m_actions)->canUndo()) {
                const bool isCalm = lastEvent < 0 && random.bounded(2) == 0;
                plan.clear();
                for (int count = isCalm ? 0 : random.bounded(4); count > 0; --count) {
                    plan.insert(random.bounded(10 * int(entries.size())), random.bounded(int(EventCount)));
                }
                calls = 0;
                isUndo = true;
                given.clear();
                sourceBefore.clear();
                targetBefore.clear();
                FileCalls::setHook(hook);
                const FileActionResult undone = undo();
                FileCalls::setHook({});
                HOLDS(sorted(filesNow().values()) == sorted(texts), where + "the undo lost a file");
                HOLDS(untold(undone).isEmpty(), where + "undo: " + untold(undone));
                if (isCalm) {
                    HOLDS(undone.error == FileActionError::NoError, where + undone.reason.toUtf8());
                    HOLDS(filesNow() == before, where + "the undo did not bring each name back");
                }
            }
        }
        QVERIFY(renames > 1000 && events > 500 && lost > 300);
    }

    // ── Two names of one file ──────────────────────────────────────────────

    /// A hard link that is not in the list has the name, only with another case.
    void hardLinkWithAnotherCaseIsTaken()
    {
        QVERIFY(put(at("x"), "text") && ::link(at("x").constData(), at("trip 1").constData()) == 0);
        FileCalls::setIgnoresCase(true);
        const FileActionResult result = renameAll({"x"}, QStringLiteral("Trip"));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, List{"Trip 2"});
        QCOMPARE(names(desktop()), (List{"Trip 2", "trip 1"}));
    }

    void oneFileWithTwoSpellings_data()
    {
        QTest::addColumn<QByteArrayList>("entries");
        QTest::addColumn<QByteArray>("wrong");
        QTest::newRow("the wrong one last") << List{"trip 1", "TRIP 1"} << QByteArray("TRIP 1");
        QTest::newRow("the wrong one first") << List{"TRIP 1", "trip 1"} << QByteArray("TRIP 1");
    }

    /// The disk ignores case, and only one of the names is in its list.
    void oneFileWithTwoSpellings()
    {
        QFETCH(const QByteArrayList, entries);
        QFETCH(const QByteArray, wrong);
        QVERIFY(put(at("trip 1"), "text"));
        FileCalls::setIgnoresCase(true);
        const QString id = FileCalls::idAt(at("trip 1"));
        const FileActionResult result = renameAll(entries, {id, id}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::SourceMissing);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, wrong);
        QVERIFY(result.fileNames.isEmpty());
        QCOMPARE(names(desktop()), List{"trip 1"});
    }

    void folderThatCannotBeListed()
    {
        QVERIFY(putAll({"trip 1", "TRIP 1"}));
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.from == "." ? EIO : 0;
        });
        const FileActionResult result = renameAll({"trip 1", "TRIP 1"}, QStringLiteral("Trip"));
        QCOMPARE(result.error, FileActionError::OtherError);
        QCOMPARE(result.failures.size(), 2);
        QCOMPARE(names(desktop()), (List{"TRIP 1", "trip 1"}));
    }

    /// The name of the file changes. The text in it, and so its name in the list of the
    /// desktop, stays.
    void appLinkKeepsItsContent()
    {
        const QByteArray text = "[Desktop Entry]\nType=Application\nName=Editor\nExec=true %k\n";
        QVERIFY(put(at("editor.desktop"), text) && put(at("a.png"), "a")
                && ::chmod(at("editor.desktop").constData(), 0755) == 0);
        const FileActionResult result = renameAll({"editor.desktop", "a.png"}, QStringLiteral("Trip.desktop"));
        QVERIFY2(result.error == FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileNames, (List{"Trip 1.desktop", "Trip 2.png"}));
        QCOMPARE(content(at("Trip 1.desktop")), text);
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(filesNow(), (Files{{"a.png", "a"}, {"editor.desktop", text}}));
    }

    /// `cancel()` is not for a rename, so no selection stays half renamed.
    void cancelDoesNotStopIt()
    {
        QVERIFY(putAll({"a", "b", "c"}));
        QSemaphore reached;
        QSemaphore goOn;
        FileCalls::setHook([&, isDone = false](const Call& call) mutable {
            if (!isDone && isRename(call) && call.from == "b") {
                isDone = true;
                reached.release();
                goOn.acquire();
            }
            return 0;
        });
        const quint64 id = start({"a", "b", "c"}, QStringLiteral("Trip"));
        const bool isReached = reached.tryAcquire(1, 60000);
        (*m_actions)->cancel(id);
        goOn.release();
        QVERIFY(isReached);
        const FileActionResult result = m_actions->wait(id);
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.fileNames, (List{"Trip 1", "Trip 2", "Trip 3"}));
    }

    void endOfTheObjectLosesNoFile_data()
    {
        QTest::addColumn<QByteArrayList>("entries");
        QTest::newRow("two that change places, and one more") << List{"Trip 2", "Trip 1", "a"};
    }

    /// The object ends at each rename. Each file is there, and none has a hidden name.
    void endOfTheObjectLosesNoFile()
    {
        QFETCH(const QByteArrayList, entries);
        for (int wanted = 0;; ++wanted) {
            FileCalls::reset();
            s_guard->resetDesktop();
            m_actions = std::make_unique<Actions>();
            QVERIFY(putAll(entries));
            QSemaphore reached;
            QSemaphore goOn;
            FileCalls::setHook([&, calls = 0](const Call& call) mutable {
                if (isRename(call) && calls++ == wanted) {
                    reached.release();
                    goOn.acquire();
                }
                return 0;
            });
            const quint64 id = start(entries, QStringLiteral("Trip"));
            const bool isReached = QTest::qWaitFor(
                [&] {
                    return reached.available() > 0 || m_actions->hasEnded(id);
                },
                60000);
            QVERIFY(isReached);
            if (reached.available() == 0) {
                QVERIFY(wanted > 0);
                break;
            }
            // As after an end of the process at this moment.
            QByteArrayList texts = filesNow().values();
            for (const QByteArray& name : names(desktop())) {
                QVERIFY2(!name.startsWith('.'), name.constData());
            }
            m_actions->end(); // it does not wait for a call that hangs
            goOn.release();
            QVERIFY(FileCalls::waitForThreads());
            QByteArrayList after = filesNow().values();
            QByteArrayList all = entries;
            for (QByteArrayList* const list : {&texts, &after, &all}) {
                std::ranges::sort(*list);
            }
            QCOMPARE(texts, all);
            QCOMPARE(after, all);
        }
    }

    void undoLeavesATakenName()
    {
        QVERIFY(putAll({"a", "b", "c"}));
        SUCCEEDS(start({"a", "b", "c"}, QStringLiteral("Trip")));
        QVERIFY(put(at("b"), "new"));
        const FileActionResult result = undo();
        QCOMPARE(result.error, FileActionError::Exists);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("Trip 2"));
        QCOMPARE(result.oldNames, (List{"Trip 1", "Trip 3"}));
        QCOMPARE(result.fileNames, (List{"a", "c"}));
        QCOMPARE(filesNow(), (Files{{"Trip 2", "b"}, {"a", "a"}, {"b", "new"}, {"c", "c"}}));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    RenameAllTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_renameall.moc"
