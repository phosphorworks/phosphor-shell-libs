// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filetestguard.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QStringList>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include <pwd.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

[[noreturn]] void stop(const char* what, const QString& path)
{
    std::fprintf(stderr, "FileTestGuard: %s: %s\n", what, qPrintable(path));
    std::fflush(stderr);
    ::prctl(PR_SET_DUMPABLE, 0); // an intended end needs no core file
    std::abort();
}

/// The path with each symlink resolved, or nothing for a loop. A part that
/// does not exist stays as it is. QFileInfo::canonicalFilePath() gives nothing
/// for a link with no target, which is just the link to be careful about.
std::optional<QString> resolved(const QString& path)
{
    constexpr int maxLinks = 40;
    QStringList parts = path.split(u'/', Qt::SkipEmptyParts);
    QString current;
    int links = 0;
    while (!parts.isEmpty()) {
        const QString part = parts.takeFirst();
        if (part == QLatin1String(".")) {
            continue;
        }
        if (part == QLatin1String("..")) {
            current.truncate(qMax(qsizetype(0), current.lastIndexOf(u'/')));
            continue;
        }
        const QString next = current + u'/' + part;
        const QByteArray name = QFile::encodeName(next);
        struct stat info{};
        if (::lstat(name.constData(), &info) != 0 || !S_ISLNK(info.st_mode)) {
            current = next;
            continue;
        }
        QByteArray text(PATH_MAX, Qt::Uninitialized);
        const ssize_t length = ::readlink(name.constData(), text.data(), size_t(text.size()));
        if (length < 0 || ++links > maxLinks) {
            return std::nullopt;
        }
        text.truncate(length);
        const QString target = QFile::decodeName(text);
        if (target.startsWith(u'/')) {
            current.clear();
        }
        parts = target.split(u'/', Qt::SkipEmptyParts) + parts;
    }
    return current.isEmpty() ? QStringLiteral("/") : current;
}

/// Removes a file or a folder, and follows no symlink. QDir cannot remove a
/// file whose name is not valid UTF-8.
void removeAll(const QString& path)
{
    std::error_code error;
    std::filesystem::remove_all(QFile::encodeName(path).toStdString(), error);
    if (error) {
        stop("cannot remove", path);
    }
}

bool isIn(const QString& folder, const QString& path)
{
    return path == folder || path.startsWith(folder + u'/');
}

} // namespace

FileTestGuard::FileTestGuard()
{
    if (!m_folder.isValid()) {
        stop("no temporary folder", m_folder.errorString());
    }
    m_folder.setAutoRemove(false); // the destructor does it
    m_root = resolved(m_folder.path()).value_or(QString());
    const passwd* const user = ::getpwuid(::getuid());
    if (m_root.size() < 2 || (user && isIn(m_root, resolved(QFile::decodeName(user->pw_dir)).value_or(m_root)))) {
        stop("the temporary folder holds the real home", m_root);
    }

    const auto use = [this](const char* variable, const QString& path) {
        check(path);
        if (!QDir().mkpath(path) || !qputenv(variable, QFile::encodeName(path))) {
            stop("cannot make a folder", path);
        }
    };
    use("HOME", home());
    use("XDG_DATA_HOME", home() + QLatin1String("/.local/share"));
    use("XDG_CONFIG_HOME", home() + QLatin1String("/.config"));
    use("XDG_CACHE_HOME", home() + QLatin1String("/.cache"));
    use("XDG_STATE_HOME", home() + QLatin1String("/.local/state"));
    const QString runtime = m_root + QLatin1String("/run");
    use("XDG_RUNTIME_DIR", runtime);
    QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // No test can reach the session of the user, also one that a developer
    // starts by hand.
    qputenv("DBUS_SESSION_BUS_ADDRESS", QByteArray("unix:path=" + QFile::encodeName(runtime) + "/no-bus"));
    qputenv("QT_QPA_PLATFORM", "offscreen");
    for (const char* variable : {"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY"}) {
        qunsetenv(variable);
    }
    qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", QFile::encodeName(m_root));
    resetDesktop();
    setDisks({});
    checkEnvironment();
}

FileTestGuard::~FileTestGuard()
{
    removeAll(m_root);
}

QString FileTestGuard::root() const
{
    return m_root;
}

QString FileTestGuard::home() const
{
    return m_root + QLatin1String("/home");
}

QString FileTestGuard::desktop() const
{
    return home() + QLatin1String("/Desktop");
}

QString FileTestGuard::trash() const
{
    return home() + QLatin1String("/.local/share/Trash");
}

void FileTestGuard::setDisks(const QList<Disk>& disks) const
{
    QByteArray list;
    for (const Disk& disk : disks) {
        check(disk.top);
        const QByteArray number = QByteArray::number(disk.mount);
        const QByteArray top = QFile::encodeName(disk.top).replace('\\', "\\134").replace(' ', "\\040");
        list += number + " 1 8:1 / " + top + " rw,relatime shared:1 - " + disk.type + " /dev/test rw\n";
    }
    const QString path = m_root + QLatin1String("/mountinfo");
    check(path);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(list) != list.size()) {
        stop("cannot write", path);
    }
}

void FileTestGuard::removeTrash() const
{
    check(trash());
    removeAll(trash());
}

void FileTestGuard::setDesktopValue(const std::optional<QByteArray>& value) const
{
    const QString path = home() + QLatin1String("/.config/user-dirs.dirs");
    check(path);
    if (!value) {
        QFile::remove(path);
        return;
    }
    QFile file(path);
    const QByteArray line = "XDG_DESKTOP_DIR=\"" + *value + "\"\n";
    if (!file.open(QIODevice::WriteOnly) || file.write(line) != line.size()) {
        stop("cannot write", path);
    }
}

void FileTestGuard::resetDesktop() const
{
    const QString path = desktop();
    check(path);
    const QByteArray name = QFile::encodeName(path);
    struct stat info{};
    if (::lstat(name.constData(), &info) == 0) {
        if (S_ISDIR(info.st_mode)) {
            ::chmod(name.constData(), 0700);
        }
        removeAll(path);
    }
    if (!QDir().mkpath(path)) {
        stop("cannot make a folder", path);
    }
    setDesktopValue("$HOME/Desktop");
}

bool FileTestGuard::contains(const QString& path) const
{
    if (!QDir::isAbsolutePath(path)) {
        return false;
    }
    const std::optional<QString> real = resolved(path);
    return real && isIn(m_root, *real);
}

void FileTestGuard::check(const QString& path) const
{
    if (!contains(path)) {
        stop("the path is outside of the test folder", path);
    }
}

void FileTestGuard::checkEnvironment() const
{
    for (const char* variable :
         {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_RUNTIME_DIR"}) {
        check(QFile::decodeName(qgetenv(variable)));
    }
    // Without it, the library sees the real disks.
    if (qgetenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT") != QFile::encodeName(m_root)) {
        stop("the library does not know the test folder", m_root);
    }
    const QByteArray bus = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    const QByteArray scheme = "unix:path=";
    check(bus.startsWith(scheme) ? QFile::decodeName(bus.sliced(scheme.size())) : QString());
    // What Qt makes of them, which is what a library uses.
    check(QDir::homePath());
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    check(data);
    check(data + QLatin1String("/Trash/files"));
    check(data + QLatin1String("/Trash/info"));
    check(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
    check(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
}
