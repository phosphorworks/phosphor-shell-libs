// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/TemplateEngine.h>
#include <PhosphorTheme/TemplateFanout.h>

#include "phosphortheme_logging.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1String>
#include <QSaveFile>
#include <QStandardPaths>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <type_traits>
#include <unistd.h>

namespace PhosphorTheme {

namespace {

template<typename T>
QString formatStrerrorResult(T res, const char* buf, int err)
{
    if constexpr (std::is_pointer_v<T>) {
        return res != nullptr ? QString::fromLocal8Bit(res) : QStringLiteral("errno %1").arg(err);
    } else {
        return res == 0 ? QString::fromLocal8Bit(buf) : QStringLiteral("errno %1").arg(err);
    }
}

QString errnoString(int err)
{
    char buf[256]{};
    return formatStrerrorResult(::strerror_r(err, buf, sizeof(buf)), buf, err);
}

bool hasUnsafePathCharsOrTraversal(const QString& rawPath) noexcept
{
    if (rawPath.isEmpty() || rawPath.contains(u'\0')) {
        return true;
    }
    const QStringList parts = rawPath.split(u'/');
    for (const QString& part : parts) {
        if (part == QLatin1String("..") || part.contains(u'\\')) {
            return true;
        }
    }
    return false;
}

QString expandHomePrefix(const QString& path)
{
    if (path == QLatin1String("~")) {
        return QDir::homePath();
    }
    if (path.startsWith(QLatin1String("~/"))) {
        return QDir::homePath() + path.sliced(1);
    }
    return path;
}

// Reads a regular, non-symlink file up to `maxBytes` safely without following
// symlinks or blocking on FIFOs/devices.
enum class ReadStatus {
    Ok,
    Missing,
    Error,
};

ReadStatus readRegularFileNoFollow(const QString& path, qint64 maxBytes, QByteArray& outBytes, QString& outError)
{
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        const int err = errno;
        if (err == ENOENT) {
            return ReadStatus::Missing;
        }
        if (err == ELOOP) {
            outError = QStringLiteral("refusing symlink file: %1").arg(path);
            return ReadStatus::Error;
        }
        outError = QStringLiteral("cannot open %1: %2").arg(path, errnoString(err));
        return ReadStatus::Error;
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        const int err = errno;
        ::close(fd);
        outError = QStringLiteral("cannot stat %1: %2").arg(path, errnoString(err));
        return ReadStatus::Error;
    }

    if (!S_ISREG(st.st_mode)) {
        ::close(fd);
        outError = QStringLiteral("not a regular file: %1").arg(path);
        return ReadStatus::Error;
    }

    if (st.st_size > maxBytes) {
        ::close(fd);
        outError = QStringLiteral("file exceeds %1 byte limit: %2").arg(maxBytes).arg(path);
        return ReadStatus::Error;
    }

    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        outError = QStringLiteral("cannot wrap file descriptor for %1").arg(path);
        return ReadStatus::Error;
    }

    outBytes = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        outError = QStringLiteral("read error on %1: %2").arg(path, file.errorString());
        return ReadStatus::Error;
    }
    if (outBytes.size() > maxBytes) {
        outBytes.clear();
        outError = QStringLiteral("file exceeds %1 byte limit: %2").arg(maxBytes).arg(path);
        return ReadStatus::Error;
    }
    return ReadStatus::Ok;
}

bool isSymlinkPath(const QString& path) noexcept
{
    struct stat st{};
    const QByteArray native = QFile::encodeName(path);
    return ::lstat(native.constData(), &st) == 0 && S_ISLNK(st.st_mode);
}

bool isNonRegularExistingTarget(const QString& path) noexcept
{
    struct stat st{};
    const QByteArray native = QFile::encodeName(path);
    if (::lstat(native.constData(), &st) != 0) {
        return false;
    }
    return !S_ISREG(st.st_mode);
}

// Rejects symlinks at the target path itself or in any user-controlled
// ancestor below home/temp (or the immediate parent directory).
bool hasUnsafeOutputSymlink(const QString& cleanOutPath, QString& outError)
{
    if (isSymlinkPath(cleanOutPath)) {
        outError = QStringLiteral("refusing symlink output path: %1").arg(cleanOutPath);
        return true;
    }
    if (isNonRegularExistingTarget(cleanOutPath)) {
        outError = QStringLiteral("output path exists and is not a regular file: %1").arg(cleanOutPath);
        return true;
    }

    const QString parentDir = QFileInfo(cleanOutPath).path();
    if (isSymlinkPath(parentDir)) {
        outError = QStringLiteral("refusing symlink parent directory for output: %1").arg(cleanOutPath);
        return true;
    }

    // Walk components strictly inside the user's home, temp, or XDG roots so a
    // symlinked subdirectory cannot redirect writes elsewhere, while allowing
    // system-level mount symlinks like /home -> /var/home.
    QString stopAt;
    const QString home = QDir::cleanPath(QDir::homePath());
    const QString temp = QDir::cleanPath(QDir::tempPath());
    if (!home.isEmpty() && cleanOutPath.startsWith(home + u'/')) {
        stopAt = home;
    } else if (!temp.isEmpty() && cleanOutPath.startsWith(temp + u'/')) {
        stopAt = temp;
    } else {
        const QStandardPaths::StandardLocation xdgRoots[] = {
            QStandardPaths::GenericConfigLocation,
            QStandardPaths::GenericCacheLocation,
            QStandardPaths::GenericDataLocation,
            QStandardPaths::RuntimeLocation,
        };
        for (const auto location : xdgRoots) {
            const QString root = QDir::cleanPath(QStandardPaths::writableLocation(location));
            if (!root.isEmpty() && cleanOutPath.startsWith(root + u'/') && root.size() > stopAt.size()) {
                stopAt = root;
            }
        }
    }

    if (!stopAt.isEmpty()) {
        QString cur = parentDir;
        while (cur.size() > stopAt.size() && cur.startsWith(stopAt + u'/')) {
            if (isSymlinkPath(cur)) {
                outError =
                    QStringLiteral("refusing symlink directory component %1 for output %2").arg(cur, cleanOutPath);
                return true;
            }
            const QString next = QFileInfo(cur).path();
            if (next == cur) {
                break;
            }
            cur = next;
        }
    }
    return false;
}

bool writeRenderedAtomic(const QString& cleanOutPath, const QByteArray& payload, QString& outError)
{
    if (hasUnsafeOutputSymlink(cleanOutPath, outError)) {
        return false;
    }

    const QString parentDir = QFileInfo(cleanOutPath).path();
    if (!QDir().mkpath(parentDir)) {
        outError = QStringLiteral("cannot create output directory %1").arg(parentDir);
        return false;
    }

    if (hasUnsafeOutputSymlink(cleanOutPath, outError)) {
        return false;
    }

    QSaveFile out(cleanOutPath);
    // Never fall back to direct-in-place writing so atomic temp+rename is
    // strictly preserved.
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outError = QStringLiteral("cannot open %1 for writing: %2").arg(cleanOutPath, out.errorString());
        return false;
    }
    const qint64 written = out.write(payload);
    if (written != payload.size()) {
        out.cancelWriting();
        outError = QStringLiteral("short write on %1: %2").arg(cleanOutPath, out.errorString());
        return false;
    }
    if (hasUnsafeOutputSymlink(cleanOutPath, outError)) {
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        outError = QStringLiteral("atomic commit failed on %1: %2").arg(cleanOutPath, out.errorString());
        return false;
    }
    return true;
}

} // namespace

QString TemplateFanout::defaultManifestPath()
{
    const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (configRoot.isEmpty()) {
        return {};
    }
    return QDir(configRoot).filePath(QStringLiteral("phosphor-works/templates.json"));
}

FanoutResult TemplateFanout::run(const QVariantMap& tokens, const QString& manifestPath)
{
    FanoutResult result;
    if (manifestPath.isEmpty()) {
        return result;
    }

    QByteArray manifestBytes;
    QString readErr;
    const ReadStatus status = readRegularFileNoFollow(manifestPath, MaxManifestBytes, manifestBytes, readErr);
    if (status == ReadStatus::Missing) {
        return result;
    }
    if (status == ReadStatus::Error) {
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme: template fan-out manifest error:" << readErr;
        ++result.failed;
        result.errors.append(readErr);
        return result;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(manifestBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString msg =
            QStringLiteral("malformed template manifest %1: %2").arg(manifestPath, parseError.errorString());
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
        ++result.failed;
        result.errors.append(msg);
        return result;
    }

    const QJsonObject root = doc.object();
    const QJsonValue templatesVal = root.value(QLatin1String("templates"));
    if (!templatesVal.isArray()) {
        const QString msg = QStringLiteral("template manifest %1 is missing a 'templates' array").arg(manifestPath);
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
        ++result.failed;
        result.errors.append(msg);
        return result;
    }

    const QJsonArray entries = templatesVal.toArray();
    if (entries.size() > MaxEntries) {
        const QString msg = QStringLiteral("template manifest %1 has %2 entries (max %3)")
                                .arg(manifestPath)
                                .arg(entries.size())
                                .arg(MaxEntries);
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
        ++result.failed;
        result.errors.append(msg);
        return result;
    }

    const QDir manifestDir(QFileInfo(manifestPath).absolutePath());

    for (qsizetype i = 0; i < entries.size(); ++i) {
        const QJsonValue& val = entries.at(i);
        if (!val.isObject()) {
            const QString msg = QStringLiteral("template entry %1 is not an object").arg(i);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QJsonValue enabledVal = obj.value(QLatin1String("enabled"));
        if (!enabledVal.isUndefined()) {
            if (!enabledVal.isBool()) {
                const QString msg = QStringLiteral("template entry %1 has non-boolean 'enabled'").arg(i);
                qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
                ++result.failed;
                result.errors.append(msg);
                continue;
            }
            if (!enabledVal.toBool()) {
                ++result.skipped;
                continue;
            }
        }

        const QJsonValue inputVal = obj.value(QLatin1String("input"));
        const QJsonValue outputVal = obj.value(QLatin1String("output"));
        if (!inputVal.isString() || !outputVal.isString()) {
            const QString msg = QStringLiteral("template entry %1 requires string 'input' and 'output'").arg(i);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }

        const QString rawInput = inputVal.toString();
        const QString rawOutput = outputVal.toString();
        if (hasUnsafePathCharsOrTraversal(rawInput)) {
            const QString msg = QStringLiteral("template entry %1 has unsafe input path: %2").arg(i).arg(rawInput);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }
        if (hasUnsafePathCharsOrTraversal(rawOutput)) {
            const QString msg = QStringLiteral("template entry %1 has unsafe output path: %2").arg(i).arg(rawOutput);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }

        const QString expandedInput = expandHomePrefix(rawInput);
        const QString resolvedInput = QDir::cleanPath(
            QFileInfo(expandedInput).isAbsolute() ? expandedInput : manifestDir.filePath(expandedInput));

        const QString expandedOutput = expandHomePrefix(rawOutput);
        if (!QFileInfo(expandedOutput).isAbsolute()) {
            const QString msg =
                QStringLiteral("template entry %1 output path must be absolute: %2").arg(i).arg(rawOutput);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }
        const QString resolvedOutput = QDir::cleanPath(expandedOutput);

        QByteArray templateBytes;
        QString templateErr;
        const ReadStatus tplStatus =
            readRegularFileNoFollow(resolvedInput, MaxTemplateBytes, templateBytes, templateErr);
        if (tplStatus != ReadStatus::Ok) {
            const QString msg = tplStatus == ReadStatus::Missing
                ? QStringLiteral("template entry %1 input does not exist: %2").arg(i).arg(resolvedInput)
                : QStringLiteral("template entry %1: %2").arg(i).arg(templateErr);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }

        const QString rendered = TemplateEngine::render(QString::fromUtf8(templateBytes), tokens);
        QString writeErr;
        if (!writeRenderedAtomic(resolvedOutput, rendered.toUtf8(), writeErr)) {
            const QString msg = QStringLiteral("template entry %1: %2").arg(i).arg(writeErr);
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme:" << msg;
            ++result.failed;
            result.errors.append(msg);
            continue;
        }

        ++result.rendered;
    }

    return result;
}

} // namespace PhosphorTheme
