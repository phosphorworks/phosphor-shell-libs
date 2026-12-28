// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The trash on a real second disk: a tmpfs in a user namespace of a child
// process. Only that child sees the mounts, and they are in the folder of its
// guard. Where the kernel gives no such namespace, the test is skipped.

#include "trashtest.h"

#include <PhosphorServiceFiles/TrashState.h>

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTest>

#include <cstdio>

#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;

namespace {

constexpr int kNoNamespace = 77;

bool writeFile(const char* path, const QByteArray& text)
{
    const int file = ::open(path, O_WRONLY | O_CLOEXEC);
    const bool ok = file >= 0 && ::write(file, text.constData(), size_t(text.size())) == text.size();
    ::close(file);
    return ok;
}

/// The process must have one thread, so it comes before each object of Qt.
bool enterNamespace()
{
    const QByteArray user = QByteArray::number(::getuid());
    const QByteArray group = QByteArray::number(::getgid());
    return ::unshare(CLONE_NEWUSER | CLONE_NEWNS) == 0 && writeFile("/proc/self/setgroups", "deny")
        && writeFile("/proc/self/uid_map", user + ' ' + user + " 1")
        && writeFile("/proc/self/gid_map", group + ' ' + group + " 1")
        && ::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) == 0;
}

bool mountAt(const QByteArray& path)
{
    return putFolder(path) && ::mount("test", path.constData(), "tmpfs", MS_NOSUID | MS_NODEV, "mode=0700") == 0;
}

/// The library gets the real lines of the mounts in the test folder. It counts
/// no tmpfs as a disk, so the lines get another type.
bool listMounts()
{
    QFile file(QStringLiteral("/proc/self/mountinfo"));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QByteArray list;
    const QByteArrayList lines = file.readAll().split('\n');
    for (const QByteArray& line : lines) {
        if (line.contains(QByteArray(" " + root() + "/"))) {
            list += QByteArray(line).replace(" - tmpfs ", " - ext4 ") + '\n';
        }
    }
    return put(root() + "/mountinfo", list);
}

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                               \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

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

    CHECK(actions.wait(actions->moveToTrash({"a", "b"})).error == FileActionError::NoError);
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
    CHECK(actions.wait(actions->moveToTrash({"a", "b"})).error == FileActionError::NoError);
    CHECK(mountAt(files + "/b/inner/mounted") && put(files + "/b/inner/mounted/precious", "text"));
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
    CHECK(actions.empty().error == FileActionError::NoError);
    CHECK(names(files).isEmpty());

    // A mount on the desktop does not move, and the disk under it stays.
    CHECK(mountAt(disk + "/Desk/usb") && put(disk + "/Desk/usb/precious", "text"));
    CHECK(actions.wait(actions->moveToTrash({"usb"})).error != FileActionError::NoError);
    CHECK(content(disk + "/Desk/usb/precious") == "text");
    CHECK(names(own + "/info").isEmpty());

    // The disk goes away with an entry in its trash, and nothing keeps it busy.
    CHECK(put(disk + "/Desk/c", "text"));
    CHECK(actions.wait(actions->moveToTrash({"c"})).error == FileActionError::NoError);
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
        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("MOUNT_CHILD"), QStringLiteral("1"));
        environment.insert(QStringLiteral("TMPDIR"), QFile::decodeName(root()));
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(child.waitForFinished(120000));
        const QByteArray errors = child.readAllStandardError();
        if (child.exitCode() == kNoNamespace) {
            QSKIP("no user namespace here");
        }
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, errors.constData());
    }
};

int main(int argc, char** argv)
{
    const bool isChild = qEnvironmentVariableIsSet("MOUNT_CHILD");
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
