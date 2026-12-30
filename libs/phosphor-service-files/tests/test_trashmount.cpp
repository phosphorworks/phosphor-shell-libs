// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The trash on a real second disk: a tmpfs in a user namespace of a child
// process. Only that child sees the mounts, and they are in the folder of its
// guard. Where the kernel gives no such namespace, the test is skipped.

#include "fileids.h"
#include "testmounts.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/TrashState.h>

#include <QCoreApplication>
#include <QFile>
#include <QTest>

#include <cstdio>

#include <sys/mount.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TestMounts;

namespace {

/// The ids of entries of the folder of the actions, as the model gives them.
QStringList idsOf(const Actions& actions, const QByteArrayList& names)
{
    return FileIds::idsIn(QFile::encodeName(actions->folder()), names);
}

int runInNamespace()
{
    const QByteArray disk = root() + "/disk one";
    const QByteArray own = disk + "/.Trash-" + QByteArray::number(::getuid());
    const QByteArray files = own + "/files";
    TrashState state;
    CHECK(mountAt(disk) && listMounts());
    CHECK(putFolder(disk + "/Desk") && put(disk + "/Desk/a", "text") && putFolder(disk + "/Desk/b/inner"));
    Actions actions;
    actions->setFolder(QFile::decodeName(disk + "/Desk"));

    CHECK(actions.wait(actions->moveToTrash({"a", "b"}, idsOf(actions, {"a", "b"}))).error == FileActionError::NoError);
    CHECK(names(files) == (QByteArrayList{"a", "b"}));
    CHECK(content(own + "/info/a.trashinfo").contains("\nPath=Desk/a\n"));
    CHECK(!exists(trash()));
    CHECK(QTest::qWaitFor(
        [&state] {
            return state.count() == 2;
        },
        20000));
    CHECK(actions.wait(actions->undo()).error == FileActionError::NoError);
    CHECK(names(disk + "/Desk") == (QByteArrayList{"a", "b"}));

    // Another disk is mounted in an entry of the trash.
    CHECK(actions.wait(actions->moveToTrash({"a", "b"}, idsOf(actions, {"a", "b"}))).error == FileActionError::NoError);
    const auto list = [&actions] {
        return actions.wait(actions->listTrash());
    };
    FileActionResult listed = list();
    CHECK(listed.count == 2 && listed.isSizeKnown && listed.size == 4);
    CHECK(mountAt(files + "/b/inner/mounted") && put(files + "/b/inner/mounted/precious", "text"));
    listed = list();
    CHECK(listed.count == 2 && !listed.isSizeKnown && listed.size == 0);
    const FileActionResult emptied = actions.empty();
    CHECK(emptied.error == FileActionError::OtherError && emptied.failures.size() == 1);
    CHECK(names(files) == QByteArrayList{"b"});
    CHECK(content(files + "/b/inner/mounted/precious") == "text");
    CHECK(entriesWithNoInfo(own).isEmpty());
    // The entry itself is a mount.
    CHECK(mountAt(files + "/top") && put(files + "/top/precious", "text"));
    CHECK(actions.empty().failures.size() == 2);
    CHECK(content(files + "/top/precious") == "text");
    CHECK(::umount(QByteArray(files + "/top").constData()) == 0);
    CHECK(::umount(QByteArray(files + "/b/inner/mounted").constData()) == 0);
    // A folder of the same disk is mounted in it, so only the mount is another one.
    CHECK(::mount(QByteArray(disk + "/Desk").constData(), QByteArray(files + "/b/inner/mounted").constData(), nullptr,
                  MS_BIND, nullptr)
          == 0);
    listed = list();
    CHECK(listed.count == 2 && !listed.isSizeKnown && listed.size == 0);
    CHECK(::umount(QByteArray(files + "/b/inner/mounted").constData()) == 0);
    CHECK(list().isSizeKnown);
    CHECK(actions.empty().error == FileActionError::NoError);
    CHECK(names(files).isEmpty());

    // A mount on the desktop does not move, and the disk under it stays.
    CHECK(mountAt(disk + "/Desk/usb") && put(disk + "/Desk/usb/precious", "text"));
    CHECK(actions.wait(actions->moveToTrash({"usb"}, idsOf(actions, {"usb"}))).error != FileActionError::NoError);
    CHECK(content(disk + "/Desk/usb/precious") == "text");
    CHECK(names(own + "/info").isEmpty());

    // The disk goes away with an entry in its trash, and nothing keeps it busy.
    CHECK(put(disk + "/Desk/c", "text"));
    CHECK(actions.wait(actions->moveToTrash({"c"}, idsOf(actions, {"c"}))).error == FileActionError::NoError);
    CHECK(QTest::qWaitFor(
        [&state] {
            return state.count() == 1;
        },
        20000));
    CHECK(::umount(QByteArray(disk + "/Desk/usb").constData()) == 0);
    CHECK(QTest::qWaitFor(
        [&disk] {
            return ::umount(disk.constData()) == 0;
        },
        20000));
    CHECK(actions.wait(actions->undo()).error == FileActionError::FolderUnusable);
    CHECK(listMounts());
    CHECK(QTest::qWaitFor(
        [&state] {
            return state.count() == 0;
        },
        20000));
    return 0;
}

} // namespace

class TrashMountTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void realDisk()
    {
        const ChildEnd end = runChild();
        if (end.isSkipped) {
            QSKIP("no user namespace here");
        }
        QVERIFY2(end.isOk, end.errors.constData());
    }
};

int main(int argc, char** argv)
{
    const bool isChild = isMountChild();
    if (isChild && !enterNamespace()) {
        return kNoNamespace;
    }
    const FileTestGuard guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    if (isChild) {
        const int code = runInNamespace();
        // A mount that is left would stop the end of the guard. The namespace
        // ends with the process, and takes each mount with it.
        std::fflush(stderr);
        if (code != 0) {
            ::_exit(code);
        }
        return 0;
    }
    TrashMountTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashmount.moc"
