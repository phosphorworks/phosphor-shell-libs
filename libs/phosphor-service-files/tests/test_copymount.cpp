// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A copy with real mounts: a second disk, a disk that is full, a bind mount in a
// folder, and a disk that goes away. See TestMounts.

#include "testmounts.h"
#include "trashtest.h"

#include <QCoreApplication>
#include <QFile>
#include <QTest>

#include <sys/mount.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TestMounts;

namespace {

int runInNamespace()
{
    const QByteArray disk = root() + "/disk";
    const QByteArray small = root() + "/small";
    const QByteArray large(700 * 1024, 'x');
    CHECK(mountAt(disk) && mountAt(small, "size=1m") && listMounts());
    Actions actions;

    // From another disk, and to another disk.
    CHECK(putFolder(disk + "/top/inner") && put(disk + "/top/inner/x", "text") && putLink(disk + "/top/l", "inner"));
    CHECK(actions.wait(actions->copyHere({disk + "/top"})).error == FileActionError::NoError);
    CHECK(content(desktop() + "/top/inner/x") == "text" && linkText(desktop() + "/top/l") == "inner");
    CHECK(putFolder(disk + "/to") && put(desktop() + "/a", large));
    CHECK(actions.wait(actions->copyTo({"a", "top"}, disk + "/to")).error == FileActionError::NoError);
    CHECK(names(disk + "/to") == (QByteArrayList{"a", "top"}));
    // The undo uses the trash of that disk.
    CHECK(actions.wait(actions->undo()).error == FileActionError::NoError);
    CHECK(names(disk + "/to").isEmpty());
    CHECK(names(disk + "/.Trash-" + QByteArray::number(::getuid()) + "/files") == (QByteArrayList{"a", "top"}));

    // The top of a disk is a folder as each other one.
    CHECK(mountAt(root() + "/stick") && put(root() + "/stick/x", "x"));
    CHECK(actions.wait(actions->copyHere({root() + "/stick"})).error == FileActionError::NoError);
    CHECK(content(desktop() + "/stick/x") == "x");

    // The second file does not fit any more, and the first one stays.
    CHECK(put(desktop() + "/b", large) && put(desktop() + "/c", "small"));
    const FileActionResult full = actions.wait(actions->copyTo({"a", "b", "c"}, small));
    CHECK(full.error == FileActionError::DiskFull && full.failures.size() == 2);
    CHECK(full.fileNames == QByteArrayList{"a"});
    CHECK(names(small) == QByteArrayList{"a"});
    // The same in the middle of a folder.
    CHECK(putFolder(desktop() + "/both/in") && put(desktop() + "/both/in/1", "1") && put(desktop() + "/both/2", large));
    CHECK(actions.wait(actions->copyTo({"both"}, small)).error == FileActionError::DiskFull);
    CHECK(names(small) == QByteArrayList{"a"});

    // A mount in the folder: another disk, and a second path of the target.
    CHECK(putFolder(root() + "/source/top/in") && put(root() + "/source/top/x", "x"));
    CHECK(mountAt(root() + "/source/top/usb") && put(root() + "/source/top/usb/y", "y"));
    clear(desktop() + "/top");
    CHECK(actions.wait(actions->copyHere({root() + "/source/top"})).error == FileActionError::OtherMount);
    CHECK(!exists(desktop() + "/top"));
    CHECK(::umount(QByteArray(root() + "/source/top/usb").constData()) == 0);
    // No path upwards from the bind mount leads to "top".
    const QByteArray bind = root() + "/bind";
    CHECK(putFolder(bind)
          && ::mount(QByteArray(root() + "/source/top/in").constData(), bind.constData(), nullptr, MS_BIND, nullptr)
              == 0);
    actions->setFolder(QFile::decodeName(root() + "/source"));
    CHECK(actions.wait(actions->copyTo({"top"}, bind)).error == FileActionError::IntoItself);
    CHECK(names(bind).isEmpty());

    // The disk is not in use after the copy, also not by the undo list.
    CHECK(QTest::qWaitFor(
        [&small] {
            return ::umount(small.constData()) == 0;
        },
        20000));
    // The path is there and its disk is not. The undo finds other entries.
    CHECK(actions.wait(actions->undo()).error != FileActionError::NoError);
    return 0;
}

} // namespace

class CopyMountTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void realDisks()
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
        std::fflush(stderr);
        // The namespace ends with the process, and takes each mount with it.
        ::_exit(code);
    }
    CopyMountTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_copymount.moc"
