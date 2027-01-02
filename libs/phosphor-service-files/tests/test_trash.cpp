// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The move into the trash and its undo, in the temporary folder of
// FileTestGuard. FileCalls plays the other program, the bad disk and a second
// disk. test_trashmount.cpp has a real second disk.

#include "filecalls.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QTest>

#include <atomic>

#include <cerrno>

#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

using List = QByteArrayList;

constexpr quint64 kDisk = 901;

/// The top of the second disk. A space in it needs an escape in the list of the
/// disks.
QByteArray diskTop()
{
    return root() + "/usb disk";
}

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

QByteArray user()
{
    return QByteArray::number(::getuid());
}

QByteArray infoOf(const QByteArray& trash, const QByteArray& name)
{
    return content(trash + "/info/" + name + ".trashinfo");
}

/// The line `Path` of an info file.
QByteArray pathIn(const QByteArray& trash, const QByteArray& name)
{
    const QByteArrayList lines = infoOf(trash, name).split('\n');
    return lines.size() == 4 && lines[0] == "[Trash Info]" && lines[1].startsWith("Path=") && lines[3].isEmpty()
        ? lines[1].sliced(5)
        : QByteArray("(no path)");
}

template<typename Act>
FileCalls::Hook once(const QByteArray& function, const QByteArray& name, Act act)
{
    return [=, done = false](const Call& call) mutable {
        if (!done && call.function == function && (call.from == name || call.to == name)) {
            done = true;
            act();
        }
        return 0;
    };
}

} // namespace

class TrashTestCase : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;

    /// The desktop is a folder on the second disk now.
    static bool useDisk(const QByteArray& type = "ext4")
    {
        FileCalls::setDisks({{diskTop(), kDisk}});
        s_guard->setDisks({{QFile::decodeName(diskTop()), kDisk, type}});
        return putFolder(diskTop() + "/Desk");
    }

    FileActionResult move(const QByteArrayList& names)
    {
        const QByteArray folder = QFile::encodeName((*m_actions)->folder());
        return m_actions->wait((*m_actions)->moveToTrash(names, FileCalls::idsIn(folder, names)));
    }

    FileActionResult undo()
    {
        return m_actions->wait((*m_actions)->undo());
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(diskTop());
        s_guard->resetDesktop();
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        s_guard->setDisks({});
    }

    // ── The trash of the home ──────────────────────────────────────────────

    void fileGoesAndComesBack()
    {
        QVERIFY(put(at("Notes.txt"), "text"));
        const QDateTime before = QDateTime::currentDateTime().addSecs(-1);
        const FileActionResult moved = move({"Notes.txt"});
        QVERIFY2(moved.error == FileActionError::NoError, qPrintable(moved.reason));
        QCOMPARE(moved.action, FileAction::MoveToTrash);
        QVERIFY(!moved.isUndo);
        QCOMPARE(moved.fileNames, List{"Notes.txt"});
        QVERIFY(moved.failures.isEmpty());
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(trash() + "/files/Notes.txt"), QByteArray("text"));
        QCOMPARE(names(trash()), (List{"files", "info"}));
        for (const QByteArray& folder : {trash(), QByteArray(trash() + "/files"), QByteArray(trash() + "/info")}) {
            QCOMPARE(modeOf(folder), mode_t(S_IFDIR | 0700));
        }
        QCOMPARE(modeOf(trash() + "/info/Notes.txt.trashinfo"), mode_t(S_IFREG | 0600));
        QCOMPARE(pathIn(trash(), "Notes.txt"), at("Notes.txt"));
        const QByteArray line = infoOf(trash(), "Notes.txt").split('\n').value(2);
        QVERIFY(line.startsWith("DeletionDate="));
        const QDateTime date =
            QDateTime::fromString(QString::fromLatin1(line.sliced(13)), QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
        QVERIFY2(date >= before && date <= QDateTime::currentDateTime(), line.constData());

        QCOMPARE((*m_actions)->undoAction(), FileAction::MoveToTrash);
        const FileActionResult undone = undo();
        QVERIFY2(undone.error == FileActionError::NoError, qPrintable(undone.reason));
        QVERIFY(undone.isUndo);
        QCOMPARE(undone.fileNames, List{"Notes.txt"});
        QCOMPARE(names(desktop()), List{"Notes.txt"});
        QCOMPARE(content(at("Notes.txt")), QByteArray("text"));
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
    }

    void eachNameIsExact_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("encoded");
        QTest::newRow("not UTF-8") << QByteArray("caf\xE9 \xFF") << QByteArray("caf%E9%20%FF");
        QTest::newRow("UTF-8") << QByteArray("\xC3\xBC.txt") << QByteArray("%C3%BC.txt");
        QTest::newRow("percent") << QByteArray("100%25.txt") << QByteArray("100%2525.txt");
        QTest::newRow("line break") << QByteArray("a\nPath=b\r") << QByteArray("a%0APath%3Db%0D");
        QTest::newRow("spaces") << QByteArray(" a b ") << QByteArray("%20a%20b%20");
        QTest::newRow("other signs") << QByteArray("a#?&;+\"\\") << QByteArray("a%23%3F%26%3B%2B%22%5C");
        QTest::newRow("plain") << QByteArray("a-b_c.d~e") << QByteArray("a-b_c.d~e");
        QTest::newRow("hidden") << QByteArray(".profile") << QByteArray(".profile");
        QTest::newRow("info") << QByteArray("a.trashinfo") << QByteArray("a.trashinfo");
        QTest::newRow("dash") << QByteArray("-rf *") << QByteArray("-rf%20%2A");
    }

    void eachNameIsExact()
    {
        QFETCH(QByteArray, name);
        QFETCH(QByteArray, encoded);
        QVERIFY(put(at(name), "text"));
        const FileActionResult moved = move({name});
        QVERIFY2(moved.error == FileActionError::NoError, qPrintable(moved.reason));
        QCOMPARE(moved.fileNames, List{name});
        QCOMPARE(names(trash() + "/files"), List{name});
        QCOMPARE(pathIn(trash(), name), QByteArray(desktop() + '/' + encoded));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(desktop()), List{name});
    }

    /// The name of the info file is longer than that of its entry.
    void longNameGetsShorterInTheTrash()
    {
        const QByteArray name = QByteArray(251, 'a') + ".txt";
        QVERIFY(put(at(name), "text"));
        QCOMPARE(move({name}).error, FileActionError::NoError);
        const QByteArray shorter = QByteArray(241, 'a') + ".txt";
        QCOMPARE(names(trash() + "/files"), List{shorter});
        QCOMPARE(pathIn(trash(), shorter), at(name));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(desktop()), List{name});
    }

    void takenNameInTheTrashGetsANumber()
    {
        QVERIFY(putTrashed(trash(), "a.txt", "first"));
        QVERIFY(put(trash() + "/files/a 2.txt", "no info"));
        QVERIFY(put(trash() + "/info/a 3.txt.trashinfo", "no entry"));
        QVERIFY(put(at("a.txt"), "mine"));
        QCOMPARE(move({"a.txt"}).error, FileActionError::NoError);
        QCOMPARE(content(trash() + "/files/a.txt"), QByteArray("first"));
        QCOMPARE(content(trash() + "/files/a 2.txt"), QByteArray("no info"));
        QCOMPARE(content(trash() + "/files/a 4.txt"), QByteArray("mine"));
        QCOMPARE(infoOf(trash(), "a 3.txt"), QByteArray("no entry"));
        QCOMPARE(names(trash() + "/info"), (List{"a 3.txt.trashinfo", "a 4.txt.trashinfo", "a.txt.trashinfo"}));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(content(at("a.txt")), QByteArray("mine"));
        QCOMPARE(names(trash() + "/files"), (List{"a 2.txt", "a.txt"}));
    }

    /// Another program puts a file there between the info file and the move.
    void nameThatIsTakenInARaceIsNotReplaced()
    {
        QVERIFY(put(at("a.txt"), "mine"));
        bool ok = false;
        FileCalls::setHook(once("renameat2", "a.txt", [&] {
            ok = put(trash() + "/files/a.txt", "theirs");
        }));
        QCOMPARE(move({"a.txt"}).error, FileActionError::NoError);
        QVERIFY(ok);
        QCOMPARE(content(trash() + "/files/a.txt"), QByteArray("theirs"));
        QCOMPARE(content(trash() + "/files/a 2.txt"), QByteArray("mine"));
        // Nobody can tell if the disk put the other one there, so its info file stays.
        QCOMPARE(names(trash() + "/info"), (List{"a 2.txt.trashinfo", "a.txt.trashinfo"}));
        QCOMPARE(m_actions->empty().failures.size(), 1);
        QCOMPARE(names(trash() + "/files"), List{"a.txt"});
    }

    void manyTakenNamesEnd()
    {
        for (int i = 0; i < 120; ++i) {
            QVERIFY(put(at("a.txt"), QByteArray::number(i)));
            QCOMPARE(move({"a.txt"}).error, FileActionError::NoError);
        }
        QCOMPARE(names(trash() + "/files").size(), 120);
        QCOMPARE(entriesWithNoInfo(trash()), List());
    }

    void linksGoAndTheirTargetsStay()
    {
        const QByteArray target = root() + "/target";
        clear(target);
        QVERIFY(putFolder(target) && put(target + "/precious", "text"));
        QVERIFY(putLink(at("to folder"), target) && putLink(at("dangling"), "gone") && putLink(at("loop"), "loop"));
        QCOMPARE(move({"to folder", "dangling", "loop"}).error, FileActionError::NoError);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(linkText(trash() + "/files/to folder"), target);
        QCOMPARE(linkText(trash() + "/files/dangling"), QByteArray("gone"));
        QCOMPARE(content(target + "/precious"), QByteArray("text"));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(linkText(at("to folder")), target);
        QCOMPARE(linkText(at("dangling")), QByteArray("gone"));
        QCOMPARE(names(target), List{"precious"});
    }

    void folderGoesWithItsContent()
    {
        QVERIFY(putFolder(at("v1.2/inner")) && put(at("v1.2/inner/letter"), "text") && putFolder(at("empty"), 0750));
        QCOMPARE(move({"v1.2", "empty"}).error, FileActionError::NoError);
        QCOMPARE(content(trash() + "/files/v1.2/inner/letter"), QByteArray("text"));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(content(at("v1.2/inner/letter")), QByteArray("text"));
        QCOMPARE(modeOf(at("empty")), mode_t(S_IFDIR | 0750));
    }

    /// The kernel wants the write right on a folder that gets another parent.
    /// The action does not change the rights of the user's folder.
    void readOnlyFolderStays()
    {
        if (::geteuid() == 0) {
            QSKIP("root has each right");
        }
        QVERIFY(putFolder(at("folder")) && put(at("folder/letter"), "text"));
        QVERIFY(::chmod(at("folder").constData(), 0555) == 0);
        const FileActionResult result = move({"folder"});
        QCOMPARE(result.error, FileActionError::NoPermission);
        QCOMPARE(modeOf(at("folder")), mode_t(S_IFDIR | 0555));
        QCOMPARE(content(at("folder/letter")), QByteArray("text"));
        QCOMPARE(names(trash() + "/info"), List());
        clear(at("folder"));
    }

    // ── Several entries ────────────────────────────────────────────────────

    void wrongNameTellsWhy()
    {
        QVERIFY(put(at("c"), "c"));
        const FileActionResult result = move({"../Desktop/c", "gone"});
        QCOMPARE(result.error, FileActionError::InvalidName);
        QCOMPARE(result.nameError, FileNameError::HasSlash);
        QCOMPARE(names(desktop()), List{"c"});
    }

    void oneFailureDoesNotStopTheOthers()
    {
        QVERIFY(put(at("a"), "a") && put(at("b\xFF"), "b") && put(at("c"), "c"));
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && call.from == "b\xFF" ? EIO : 0;
        });
        const FileActionResult result = move({"a", "gone\n", "b\xFF", "../Desktop/c", "", "c", "a"});
        QCOMPARE(result.error, FileActionError::SourceMissing);
        QCOMPARE(result.fileNames, (List{"a", "c"}));
        QCOMPARE(result.failures.size(), 4);
        QCOMPARE(result.failures[0].fileName, QByteArray("gone\n"));
        QCOMPARE(result.failures[0].error, FileActionError::SourceMissing);
        QCOMPARE(result.failures[1].fileName, QByteArray("b\xFF"));
        QCOMPARE(result.failures[1].error, FileActionError::OtherError);
        QCOMPARE(result.failures[2].error, FileActionError::InvalidName);
        QCOMPARE(result.failures[3].error, FileActionError::InvalidName);
        for (const FileActionFailure& failure : result.failures) {
            QVERIFY(!failure.reason.isEmpty() && !failure.reason.contains(u'\n'));
        }
        QCOMPARE(names(desktop()), List{"b\xFF"});
        QCOMPARE(names(trash() + "/files"), (List{"a", "c"}));
        QCOMPARE(names(trash() + "/info"), (List{"a.trashinfo", "c.trashinfo"}));
        QCOMPARE(undo().fileNames, (List{"a", "c"}));
        QCOMPARE(names(desktop()), (List{"a", "b\xFF", "c"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void appLinkAndFileAreOneStep()
    {
        QVERIFY(put(at("editor.desktop"), "[Desktop Entry]\nType=Application\nName=Editor\nExec=true\n")
                && ::chmod(at("editor.desktop").constData(), 0755) == 0 && put(at("Notes.txt"), "text"));
        QCOMPARE(move({"editor.desktop", "Notes.txt"}).error, FileActionError::NoError);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(desktop()), (List{"Notes.txt", "editor.desktop"}));
        QCOMPARE(modeOf(at("editor.desktop")), mode_t(S_IFREG | 0755));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void noEntryIsNoStep()
    {
        QCOMPARE(move({}).error, FileActionError::NoError);
        QCOMPARE(move({"gone"}).error, FileActionError::SourceMissing);
        QVERIFY(!(*m_actions)->canUndo());
        QVERIFY(!exists(trash()));
    }

    // ── No trash ───────────────────────────────────────────────────────────

    void withoutATrashTheFileStays_data()
    {
        QTest::addColumn<QByteArray>("fault");
        for (const char* const fault :
             {"trash is a link", "trash is a file", "files is a link", "info is a link", "trash of another user",
              "info of another user", "no right", "no safe rename", "no rename", "unknown disk", "network disk",
              "disk of the kernel", "each name taken", "info folder goes"}) {
            QTest::newRow(fault) << QByteArray(fault);
        }
    }

    void withoutATrashTheFileStays()
    {
        QFETCH(QByteArray, fault);
        const QByteArray outside = root() + "/outside";
        clear(outside);
        QVERIFY(putFolder(outside + "/files") && putFolder(outside + "/info"));
        QByteArray folder = desktop();
        const auto stealsFrom = [](const QByteArray& path) {
            FileCalls::setStat([path](const QByteArray& at, struct statx& info) {
                info.stx_uid += at == path ? 1 : 0;
            });
        };
        if (fault == "trash is a link") {
            QVERIFY(putLink(trash(), outside));
        } else if (fault == "trash is a file") {
            QVERIFY(put(trash()));
        } else if (fault == "files is a link") {
            QVERIFY(putFolder(trash()) && putLink(trash() + "/files", outside + "/files"));
        } else if (fault == "info is a link") {
            QVERIFY(putFolder(trash()) && putLink(trash() + "/info", outside + "/info"));
        } else if (fault == "trash of another user") {
            stealsFrom(trash());
        } else if (fault == "info of another user") {
            stealsFrom(trash() + "/info");
        } else if (fault == "no right") {
            FileCalls::setHook([](const Call& call) {
                return call.function == "mkdirat" ? EACCES : 0;
            });
        } else if (fault == "no safe rename" || fault == "no rename") {
            const int error = fault == "no rename" ? ENOSYS : EINVAL;
            FileCalls::setHook([error](const Call& call) {
                return call.function == "renameat2" ? error : 0;
            });
        } else if (fault == "each name taken") {
            FileCalls::setHook([](const Call& call) {
                return call.function == "openat" && call.to.endsWith(".trashinfo") ? EEXIST : 0;
            });
        } else if (fault == "info folder goes") {
            FileCalls::setHook(once("openat", "a.txt.trashinfo", [] {
                ::rmdir(QByteArray(trash() + "/info").constData());
            }));
        } else {
            QVERIFY(useDisk(fault == "network disk" ? "nfs4" : "tmpfs"));
            if (fault == "unknown disk") {
                s_guard->setDisks({});
            }
            folder = diskTop() + "/Desk";
            (*m_actions)->setFolder(QFile::decodeName(folder));
        }
        QVERIFY(put(folder + "/a.txt", "text"));
        const FileActionResult result = move({"a.txt"});
        QCOMPARE(result.failures.size(), 1);
        QVERIFY2(result.failures[0].error == FileActionError::NoTrash, qPrintable(result.reason));
        QCOMPARE(result.error, FileActionError::NoTrash);
        QVERIFY(!result.reason.isEmpty());
        QCOMPARE(names(folder), List{"a.txt"});
        QCOMPARE(content(folder + "/a.txt"), QByteArray("text"));
        QVERIFY(!(*m_actions)->canUndo());
        // No copy and no info file is left.
        QCOMPARE(names(outside + "/files"), List());
        QCOMPARE(names(outside + "/info"), List());
        if (S_ISDIR(modeOf(trash() + "/files"))) {
            QCOMPARE(names(trash() + "/files"), List());
        }
        if (S_ISDIR(modeOf(trash() + "/info"))) {
            QCOMPARE(names(trash() + "/info"), List());
        }
    }

    // ── Another disk ───────────────────────────────────────────────────────

    void otherDiskHasItsOwnTrash()
    {
        QVERIFY(useDisk() && put(diskTop() + "/Desk/a b.txt", "text"));
        (*m_actions)->setFolder(QFile::decodeName(diskTop() + "/Desk"));
        const FileActionResult moved = move({"a b.txt"});
        QVERIFY2(moved.error == FileActionError::NoError, qPrintable(moved.reason));
        const QByteArray own = diskTop() + "/.Trash-" + user();
        QCOMPARE(modeOf(own), mode_t(S_IFDIR | 0700));
        QCOMPARE(content(own + "/files/a b.txt"), QByteArray("text"));
        // The path starts at the top of the disk.
        QCOMPARE(pathIn(own, "a b.txt"), QByteArray("Desk/a%20b.txt"));
        QVERIFY(!exists(trash()));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(diskTop() + "/Desk"), List{"a b.txt"});
        QCOMPARE(names(own + "/info"), List());
    }

    void sharedTrashOfADisk_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<bool>("isUsed");
        QTest::newRow("good") << QByteArray("good") << true;
        QTest::newRow("folder of the user is there") << QByteArray("there") << true;
        QTest::newRow("link") << QByteArray("link") << false;
        QTest::newRow("no sticky bit") << QByteArray("no sticky") << false;
        QTest::newRow("file") << QByteArray("file") << false;
        QTest::newRow("folder of the user is a link") << QByteArray("user link") << false;
        QTest::newRow("folder of the user has another owner") << QByteArray("owner") << false;
        QTest::newRow("others can write") << QByteArray("open") << false;
    }

    void sharedTrashOfADisk()
    {
        QFETCH(QByteArray, kind);
        QFETCH(bool, isUsed);
        QVERIFY(useDisk() && put(diskTop() + "/Desk/a", "text"));
        const QByteArray shared = diskTop() + "/.Trash";
        const QByteArray mine = shared + '/' + user();
        const QByteArray other = diskTop() + "/other";
        QVERIFY(putFolder(other, 01777));
        if (kind == "link") {
            QVERIFY(putLink(shared, other));
        } else if (kind == "file") {
            QVERIFY(put(shared));
        } else {
            QVERIFY(putFolder(shared, kind == "no sticky" ? 0777 : 01777));
        }
        if (kind == "there" || kind == "owner") {
            QVERIFY(putFolder(mine));
        } else if (kind == "open") {
            QVERIFY(putFolder(mine, 0777));
        } else if (kind == "user link") {
            QVERIFY(putLink(mine, other));
        }
        if (kind == "owner") {
            FileCalls::setStat([mine](const QByteArray& path, struct statx& info) {
                info.stx_uid += path == mine ? 1 : 0;
            });
        }
        (*m_actions)->setFolder(QFile::decodeName(diskTop() + "/Desk"));
        const FileActionResult moved = move({"a"});
        QVERIFY2(moved.error == FileActionError::NoError, qPrintable(moved.reason));
        const QByteArray used = isUsed ? mine : diskTop() + "/.Trash-" + user();
        QCOMPARE(content(used + "/files/a"), QByteArray("text"));
        QCOMPARE(pathIn(used, "a"), QByteArray("Desk/a"));
        QCOMPARE(names(other), List());
        QCOMPARE(exists(diskTop() + "/.Trash-" + user()), !isUsed);
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(diskTop() + "/Desk"), List{"a"});
    }

    void ownTrashOfADiskIsRefused_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::newRow("link") << QByteArray("link");
        QTest::newRow("another owner") << QByteArray("owner");
        QTest::newRow("others can write") << QByteArray("open");
    }

    void ownTrashOfADiskIsRefused()
    {
        QFETCH(QByteArray, kind);
        QVERIFY(useDisk() && put(diskTop() + "/Desk/a", "text"));
        const QByteArray own = diskTop() + "/.Trash-" + user();
        const QByteArray other = diskTop() + "/other";
        QVERIFY(putFolder(other));
        QVERIFY(kind == "link" ? putLink(own, other) : putFolder(own, kind == "open" ? 0777 : 0700));
        if (kind == "owner") {
            FileCalls::setStat([own](const QByteArray& path, struct statx& info) {
                info.stx_uid += path == own ? 1 : 0;
            });
        }
        (*m_actions)->setFolder(QFile::decodeName(diskTop() + "/Desk"));
        const FileActionResult result = move({"a"});
        QCOMPARE(result.error, FileActionError::NoTrash);
        QCOMPARE(content(diskTop() + "/Desk/a"), QByteArray("text"));
        QCOMPARE(names(other), List());
        QVERIFY(!exists(trash())); // no copy to the disk of the home
    }

    /// One disk with two mounts has one number, and no file can move between
    /// the mounts.
    void homeTrashOnAnotherMount()
    {
        QVERIFY(useDisk() && put(diskTop() + "/Desk/a", "text"));
        FileCalls::setStat([](const QByteArray&, struct statx& info) {
            info.stx_dev_major = 0;
            info.stx_dev_minor = 1;
        });
        (*m_actions)->setFolder(QFile::decodeName(diskTop() + "/Desk"));
        const FileActionResult moved = move({"a"});
        QVERIFY2(moved.error == FileActionError::NoError, qPrintable(moved.reason));
        QCOMPARE(content(diskTop() + "/.Trash-" + user() + "/files/a"), QByteArray("text"));
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
    }

    // ── The disk refuses ───────────────────────────────────────────────────

    void noInfoFileStaysAfterAnError_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        for (const char* const function : {"openat", "write", "renameat2", "mkdirat"}) {
            QTest::addRow("%s, full", function) << QByteArray(function) << ENOSPC << FileActionError::DiskFull;
            QTest::addRow("%s, quota", function) << QByteArray(function) << EDQUOT << FileActionError::DiskFull;
            QTest::addRow("%s, read-only", function) << QByteArray(function) << EROFS << FileActionError::ReadOnlyDisk;
        }
        QTest::newRow("renameat2, no right") << QByteArray("renameat2") << EACCES << FileActionError::NoPermission;
        QTest::newRow("renameat2, other") << QByteArray("renameat2") << EIO << FileActionError::OtherError;
        QTest::newRow("renameat2, busy") << QByteArray("renameat2") << EBUSY << FileActionError::OtherError;
    }

    void noInfoFileStaysAfterAnError()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook([=](const Call& call) {
            return call.function == function && (function != "openat" || !call.to.isEmpty()) ? error : 0;
        });
        const FileActionResult result = move({"a"});
        QCOMPARE(result.error, expected);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    // ── Another program at the same time ───────────────────────────────────

    void foreignInfoFileStaysAfterAnError_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("no space for its text") << QByteArray("write") << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("the entry cannot move") << QByteArray("renameat2") << EIO << FileActionError::OtherError;
        QTest::newRow("another entry moved") << QByteArray("renameat2") << 0 << FileActionError::ChangedSince;
    }

    /// Another program replaces the info file before its removal.
    void foreignInfoFileStaysAfterAnError()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, errorNumber);
        QFETCH(FileActionError, expected);
        QVERIFY(put(at("a"), "text"));
        const QByteArray name = trash() + "/info/a.trashinfo";
        FileCalls::setHook([=, isDone = false](const Call& call) mutable {
            if (isDone || call.function != function || (function == "write" ? call.folder != name : call.from != "a")) {
                return 0;
            }
            isDone = true;
            put(trash() + "/info/new", "foreign");
            ::rename(QByteArray(trash() + "/info/new").constData(), name.constData());
            if (errorNumber == 0) {
                put(at("new"), "saved");
                ::rename(at("new").constData(), at("a").constData());
            }
            return errorNumber;
        });
        const FileActionResult result = move({"a"});
        QCOMPARE(result.error, expected);
        QCOMPARE(content(name), QByteArray("foreign"));
        QCOMPARE(names(desktop()), List{"a"});
        QVERIFY2(result.failures[0].reason.contains(QLatin1String("a.trashinfo")), qPrintable(result.reason));
    }

    /// No descriptor is left for a second look at the new info file.
    void noHalfInfoFileStaysWithNoDescriptorLeft()
    {
        QVERIFY(put(at("a"), "text"));
        int count = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "fcntl") {
                ++count;
                return EMFILE;
            }
            return call.function == "write" && call.folder.endsWith("/info/a.trashinfo") ? ENOSPC : 0;
        });
        const FileActionResult result = move({"a"});
        FileCalls::reset();
        QCOMPARE(count, 1);
        QCOMPARE(result.error, FileActionError::DiskFull);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(names(trash() + "/info"), List());
    }

    void diskThatForgetsNumbersKeepsNoInfoFile_data()
    {
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("the entry cannot move") << EIO << FileActionError::OtherError;
        QTest::newRow("another entry moved") << 0 << FileActionError::ChangedSince;
    }

    /// The disk forgets the number of the new info file during the move.
    void diskThatForgetsNumbersKeepsNoInfoFile()
    {
        QFETCH(const int, errorNumber);
        QFETCH(const FileActionError, expected);
        QVERIFY(put(at("a"), "text"));
        std::atomic<bool> isForgotten = false;
        FileCalls::setForgets(".trashinfo", isForgotten);
        FileCalls::setHook([&](const Call& call) {
            if (isForgotten || call.function != "renameat2") {
                return 0;
            }
            isForgotten = true;
            if (errorNumber == 0) {
                put(at("new"), "saved");
                ::rename(at("new").constData(), at("a").constData());
            }
            return errorNumber;
        });
        const FileActionResult result = move({"a"});
        FileCalls::reset();
        QVERIFY(isForgotten);
        QCOMPARE(result.error, expected);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(names(trash() + "/info"), List());
    }

    void fileThatGoesAwayDuringTheMove()
    {
        QVERIFY(put(at("a"), "text"));
        FileCalls::setHook(once("renameat2", "a", [] {
            ::unlink(at("a").constData());
        }));
        QCOMPARE(move({"a"}).error, FileActionError::SourceMissing);
        // No look proves that it did not move. An info file with no entry counts as nothing.
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
        QVERIFY(!(*m_actions)->canUndo());
    }

    void fileThatIsReplacedDuringTheMoveGoesBack()
    {
        QVERIFY(put(at("a"), "old"));
        bool ok = false;
        FileCalls::setHook(once("renameat2", "a", [&] {
            ok = put(at("new"), "saved") && ::rename(at("new").constData(), at("a").constData()) == 0;
        }));
        QCOMPARE(move({"a"}).error, FileActionError::ChangedSince);
        QVERIFY(ok);
        QCOMPARE(names(desktop()), List{"a"});
        QCOMPARE(content(at("a")), QByteArray("saved"));
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
    }

    /// The name is taken again before the replaced file can go back. It stays in
    /// the trash with its origin, and nothing is lost.
    void replacedFileThatCannotGoBackStaysInTheTrash()
    {
        QVERIFY(put(at("a"), "old"));
        int moves = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "renameat2" && ++moves == 1) {
                put(at("new"), "second");
                ::rename(at("new").constData(), at("a").constData());
            } else if (call.function == "renameat2") {
                put(at("a"), "third");
            }
            return 0;
        });
        const FileActionResult result = move({"a"});
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QVERIFY2(result.reason.contains(QLatin1String("in the trash")), qPrintable(result.reason));
        QCOMPARE(content(at("a")), QByteArray("third"));
        QCOMPARE(content(trash() + "/files/a"), QByteArray("second"));
        const QByteArray origin = infoOf(trash(), "a");
        QVERIFY2(origin.split('\n').contains(QByteArray("Path=" + at("a"))), origin.constData());
    }

    // ── Undo ───────────────────────────────────────────────────────────────

    void undoReplacesNothing()
    {
        QVERIFY(put(at("a"), "mine") && put(at("b"), "b"));
        QCOMPARE(move({"a", "b"}).error, FileActionError::NoError);
        QVERIFY(put(at("a"), "theirs"));
        const FileActionResult result = undo();
        QCOMPARE(result.error, FileActionError::Exists);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].fileName, QByteArray("a"));
        QVERIFY2(result.reason.contains(QLatin1String("stays in the trash")), qPrintable(result.reason));
        QCOMPARE(content(at("a")), QByteArray("theirs"));
        QCOMPARE(content(trash() + "/files/a"), QByteArray("mine"));
        QCOMPARE(pathIn(trash(), "a"), at("a"));
        QCOMPARE(undo().error, FileActionError::NothingToUndo);
    }

    void undoReplacesNothingInARace()
    {
        QVERIFY(put(at("a"), "mine"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        bool ok = false;
        FileCalls::setHook(once("renameat2", "a", [&] {
            ok = put(at("a"), "theirs");
        }));
        QCOMPARE(undo().error, FileActionError::Exists);
        QVERIFY(ok);
        QCOMPARE(content(at("a")), QByteArray("theirs"));
        QCOMPARE(content(trash() + "/files/a"), QByteArray("mine"));
    }

    void undoAfterAnotherProgramEmptiedTheTrash_data()
    {
        QTest::addColumn<bool>("isWhole");
        QTest::newRow("entry") << false;
        QTest::newRow("whole trash") << true;
    }

    void undoAfterAnotherProgramEmptiedTheTrash()
    {
        QFETCH(bool, isWhole);
        QVERIFY(put(at("a"), "text"));
        QVERIFY(put(at("b"), "text"));
        QCOMPARE(move({"b", "a"}).error, FileActionError::NoError);
        clear(isWhole ? trash() : trash() + "/files/a");
        const FileActionResult undone = undo();
        QCOMPARE(undone.error, FileActionError::NotInTrash);
        QCOMPARE(undone.undoNames, (List{"b", "a"}));
        QCOMPARE(names(desktop()), isWhole ? List() : List{"b"});
        QCOMPARE(exists(trash()), !isWhole);
    }

    /// The entry can still be there, so the error must not say that it is gone.
    void undoWhenTheTrashCannotBeOpened()
    {
        QVERIFY(put(at("a"), "text"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.from == "files" ? EMFILE : 0;
        });
        QCOMPARE(undo().error, FileActionError::OtherError);
        QCOMPARE(content(trash() + "/files/a"), QByteArray("text"));
    }

    void undoWithNoInfoFolder()
    {
        QVERIFY(put(at("a"), "text"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        clear(trash() + "/info");
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    void undoOfAnotherEntryWithTheSameName_data()
    {
        QTest::addColumn<QByteArray>("how");
        for (const char* const how : {"replaced before", "replaced", "exchanged", "exchanged and deleted"}) {
            QTest::newRow(how) << QByteArray(how);
        }
    }

    /// Another program puts its own entry at the name in the trash. After the check, the library
    /// brings that one to the desktop. It stays there, because it is not sure whose it is.
    void undoOfAnotherEntryWithTheSameName()
    {
        QFETCH(QByteArray, how);
        const bool isRace = how != "replaced before";
        const QByteArray files = trash() + "/files";
        QVERIFY(put(at("a"), "mine"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        const auto replace = [&] {
            if (how.startsWith("exchanged")) {
                ::rename(QByteArray(files + "/a").constData(), QByteArray(files + "/mine").constData());
            }
            put(trash() + "/new", "theirs");
            ::rename(QByteArray(trash() + "/new").constData(), QByteArray(files + "/a").constData());
            if (how == "exchanged and deleted") {
                clear(files + "/mine");
            }
        };
        std::atomic<int> moves = 0;
        if (isRace) {
            FileCalls::setHook(once("renameat2", "a", replace));
        } else {
            replace();
            FileCalls::setHook([&moves](const Call& call) {
                moves += call.function == "renameat2" ? 1 : 0;
                return 0;
            });
        }
        const FileActionResult result = undo();
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.fileNames, List());
        QCOMPARE(moves.load(), 0); // it does not even show on the desktop
        QCOMPARE(content(isRace ? at("a") : files + "/a"), QByteArray("theirs"));
        QCOMPARE(names(desktop()), isRace ? List{"a"} : List());
        QCOMPARE(names(files), how == "exchanged" ? List{"mine"} : isRace ? List() : List{"a"});
        QCOMPARE(names(trash() + "/info"), isRace ? List() : List{"a.trashinfo"});
        QCOMPARE(result.reason.contains(QLatin1String("Another file has the name now")), isRace);
    }

    /// Another program puts an entry at the free name in the trash. The info file tells where it
    /// can go then.
    void infoOfANewEntryStaysAfterAnUndo()
    {
        QVERIFY(put(at("a"), "text"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        FileCalls::setHook([isBack = false](const Call& call) mutable {
            if (isBack) {
                put(trash() + "/files/a", "theirs");
            }
            isBack = call.function == "renameat2" && call.to == "a";
            return 0;
        });
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(content(trash() + "/files/a"), QByteArray("theirs"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
    }

    void saveDuringAnUndo_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<bool>("isDone");
        QTest::newRow("in place") << QByteArray("in place") << true;
        QTest::newRow("new file") << QByteArray("new file") << true;
        QTest::newRow("backup name") << QByteArray("a~") << true;
        QTest::newRow("backup name, deleted") << QByteArray("deleted") << true;
        // Nothing tells that this one was at its name.
        QTest::newRow("backup in another folder") << QByteArray("old/a") << false;
    }

    /// A program saves the file directly after the library brought it back. That is the same as a
    /// save one second later.
    void saveDuringAnUndo()
    {
        QFETCH(QByteArray, how);
        QFETCH(bool, isDone);
        QVERIFY(put(at("b"), "text") && putFolder(at("old")));
        QCOMPARE(m_actions->wait((*m_actions)->rename("b", FileCalls::idAt(at("b")), QStringLiteral("a"))).error,
                 FileActionError::NoError);
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        bool isBack = false;
        bool isSaved = false;
        FileCalls::setHook([&](const Call& call) {
            if (isBack && !isSaved) {
                isSaved = true;
                if (how == "in place") {
                    put(at("a"), "saved");
                    return 0;
                }
                put(at("new"), "saved");
                if (how != "new file") {
                    ::rename(at("a").constData(), at(how).constData());
                }
                ::rename(at("new").constData(), at("a").constData());
                if (how == "deleted") {
                    clear(at(how));
                }
            }
            isBack = isBack || (call.function == "renameat2" && call.to == "a");
            return 0;
        });
        const FileActionResult result = undo();
        FileCalls::setHook({});
        QVERIFY(isSaved);
        QCOMPARE(content(at("a")), QByteArray("saved"));
        QVERIFY2(result.error == (isDone ? FileActionError::NoError : FileActionError::ChangedSince),
                 qPrintable(result.reason));
        QCOMPARE(result.fileNames, isDone ? List{"a"} : List());
        QCOMPARE(result.failures.size(), isDone ? 0 : 1);
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
        // The next step is the rename. It takes only its own file.
        QCOMPARE((*m_actions)->undoAction(), FileAction::Rename);
        const bool isOwn = how == "in place";
        QCOMPARE(undo().error, isOwn ? FileActionError::NoError : FileActionError::ChangedSince);
        QCOMPARE(content(at(isOwn ? "b" : "a")), QByteArray("saved"));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The second entry went into the trash with its info file. The step of the
    /// first one must not touch that file.
    void infoWithNoEntryBlocksNoMove()
    {
        QVERIFY(putFolder(trash() + "/info") && put(trash() + "/info/a.trashinfo", "orphan") && put(at("a"), "text"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        QCOMPARE(names(trash() + "/files"), List{"a 2"});
        QCOMPARE(content(trash() + "/info/a.trashinfo"), QByteArray("orphan"));
        QCOMPARE(undo().error, FileActionError::NoError);
        QCOMPARE(names(desktop()), List{"a"});
    }

    void undoLeavesTheInfoOfAnotherEntry()
    {
        QVERIFY(put(at("a"), "text"));
        QCOMPARE(move({"a"}).error, FileActionError::NoError);
        bool ok = false;
        FileCalls::setHook([&](const Call& call) {
            if (!ok && call.function == "statx" && call.from == "a.trashinfo") {
                clear(trash() + "/info/a.trashinfo");
                ok = putTrashed(trash(), "a", "theirs");
            }
            return 0;
        });
        QCOMPARE(undo().error, FileActionError::NoError);
        QVERIFY(ok);
        QCOMPARE(content(at("a")), QByteArray("text"));
        QCOMPARE(names(trash() + "/info"), List{"a.trashinfo"});
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashTestCase test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trash.moc"
