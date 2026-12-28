// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The save of mimeapps.list on a disk that is really full: a small tmpfs in a
// user namespace of a child process. Only that child sees the mount, and it is
// in the folder of its guard. Where the kernel gives no such namespace, the
// test is skipped.

#include "filetestguard.h"
#include "mimeappsfile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTest>

#include <cerrno>
#include <cstdio>

#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

constexpr int kNoNamespace = 77;
const QByteArray kBefore = "[X]\nold=1\n";

bool writeFile(const QByteArray& path, const QByteArray& text, int flags = 0)
{
    const int file = ::open(path.constData(), O_WRONLY | O_CLOEXEC | flags, 0600);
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

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s, line %d: %s\n", what, __LINE__, #condition);                                     \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

/// `freePages` pages of 4096 bytes and `freeFiles` files fit on the disk.
int saveOnFullDisk(const FileTestGuard& guard, const char* what, int freePages, int freeFiles)
{
    const QString folder = guard.root() + QLatin1String("/disk-") + QLatin1String(what);
    guard.check(folder);
    const QByteArray path = QFile::encodeName(folder);
    CHECK(QDir().mkpath(folder));
    CHECK(::mount("test", path.constData(), "tmpfs", MS_NOSUID | MS_NODEV, "mode=0700,size=65536,nr_inodes=32") == 0);
    CHECK(writeFile(path + "/mimeapps.list", kBefore, O_CREAT));
    const QByteArray page(4096, 'x');
    int files = 0;
    while (writeFile(path + "/page" + QByteArray::number(files), page, O_CREAT)) {
        ++files;
    }
    ::unlink(QByteArray(path + "/page" + QByteArray::number(files)).constData());
    for (int i = 0; i < freePages; ++i) {
        CHECK(::truncate(QByteArray(path + "/page" + QByteArray::number(i)).constData(), 0) == 0);
    }
    int empty = 0;
    while (writeFile(path + "/empty" + QByteArray::number(empty), {}, O_CREAT)) {
        ++empty;
    }
    for (int i = 0; i < freeFiles; ++i) {
        CHECK(::unlink(QByteArray(path + "/empty" + QByteArray::number(i)).constData()) == 0);
    }

    const MimeAppsPlaces places{.userConfig = path, .systemConfig = {}, .desktops = {}};
    const auto save = [&places] {
        return changeUserMimeApps(places, [](const QByteArray& content) {
            return std::expected<QByteArray, QString>(content + "new=1\n");
        });
    };
    const auto contentNow = [&path] {
        QFile file(QFile::decodeName(path + "/mimeapps.list"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
    };
    const QStringList before = QDir(folder).entryList(QDir::Files | QDir::Hidden);
    const auto saved = save();
    CHECK(!saved);
    std::fprintf(stderr, "%s: %s\n", what, qPrintable(saved.error().reason));
    CHECK(saved.error().kind == SaveProblem::Kind::System);
    CHECK(saved.error().error == ENOSPC);
    CHECK(saved.error().reason.contains(QLatin1String("nothing changed")));
    CHECK(contentNow() == kBefore);
    CHECK(QDir(folder).entryList(QDir::Files | QDir::Hidden) == before);

    // With space, the save works.
    for (int i = 0; i < 4; ++i) {
        ::unlink(QByteArray(path + "/page" + QByteArray::number(i)).constData());
    }
    CHECK(save());
    CHECK(contentNow() == kBefore + "new=1\n");
    CHECK(::umount(path.constData()) == 0);
    return 0;
}

int runInNamespace(const FileTestGuard& guard)
{
    int failed = 0;
    failed += saveOnFullDisk(guard, "no-space", 0, 8);
    failed += saveOnFullDisk(guard, "space-for-the-lock", 1, 8);
    failed += saveOnFullDisk(guard, "no-file", 4, 0);
    failed += saveOnFullDisk(guard, "one-file", 4, 1);
    return failed;
}

} // namespace

class FullDiskTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void saveOnAFullDisk()
    {
        QProcess child;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("MOUNT_CHILD"), QStringLiteral("1"));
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
    QCoreApplication app(argc, argv);
    if (isChild) {
        const int code = runInNamespace(guard);
        // A mount that is left would stop the end of the guard. The namespace
        // ends with the process, and takes each mount with it.
        std::fflush(stderr);
        if (code != 0) {
            ::_exit(code);
        }
        return 0;
    }
    FullDiskTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fulldisk.moc"
