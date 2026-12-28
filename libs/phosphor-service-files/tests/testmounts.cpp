// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "testmounts.h"

#include "trashtest.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>

#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <unistd.h>

using namespace TrashTest;

namespace {

bool writeFile(const char* path, const QByteArray& text)
{
    const int file = ::open(path, O_WRONLY | O_CLOEXEC);
    const bool ok = file >= 0 && ::write(file, text.constData(), size_t(text.size())) == text.size();
    ::close(file);
    return ok;
}

} // namespace

bool TestMounts::isMountChild()
{
    return qEnvironmentVariableIsSet("MOUNT_CHILD");
}

bool TestMounts::enterNamespace()
{
    const QByteArray user = QByteArray::number(::getuid());
    const QByteArray group = QByteArray::number(::getgid());
    return ::unshare(CLONE_NEWUSER | CLONE_NEWNS) == 0 && writeFile("/proc/self/setgroups", "deny")
        && writeFile("/proc/self/uid_map", user + ' ' + user + " 1")
        && writeFile("/proc/self/gid_map", group + ' ' + group + " 1")
        && ::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) == 0;
}

bool TestMounts::mountAt(const QByteArray& path, const QByteArray& options)
{
    const QByteArray all = "mode=0700" + (options.isEmpty() ? QByteArray() : ',' + options);
    return putFolder(path) && ::mount("test", path.constData(), "tmpfs", MS_NOSUID | MS_NODEV, all.constData()) == 0;
}

bool TestMounts::listMounts()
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

TestMounts::ChildEnd TestMounts::runChild()
{
    QProcess child;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("MOUNT_CHILD"), QStringLiteral("1"));
    environment.insert(QStringLiteral("TMPDIR"), QFile::decodeName(root()));
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), QStringList());
    if (!child.waitForFinished(120000)) {
        return {.errors = "the child does not end"};
    }
    const bool isNormal = child.exitStatus() == QProcess::NormalExit;
    return {.isSkipped = isNormal && child.exitCode() == kNoNamespace,
            .isOk = isNormal && child.exitCode() == 0,
            .errors = child.readAllStandardError()};
}
