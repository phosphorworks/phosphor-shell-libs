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
            outError = TemplateFanout::tr("the file must not be a symbolic link");
            return ReadStatus::Error;
        }
        outError = TemplateFanout::tr("the file cannot be read: %1").arg(errnoString(err));
        return ReadStatus::Error;
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        const int err = errno;
        ::close(fd);
        outError = TemplateFanout::tr("the file cannot be read: %1").arg(errnoString(err));
        return ReadStatus::Error;
    }

    if (!S_ISREG(st.st_mode)) {
        ::close(fd);
        outError = TemplateFanout::tr("the file must be a regular file");
        return ReadStatus::Error;
    }

    if (st.st_size > maxBytes) {
        ::close(fd);
        outError = TemplateFanout::tr("the file has more than %1 KiB").arg(maxBytes / 1024);
        return ReadStatus::Error;
    }

    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        outError = TemplateFanout::tr("the file cannot be read: %1").arg(file.errorString());
        return ReadStatus::Error;
    }

    outBytes = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        outError = TemplateFanout::tr("the file cannot be read: %1").arg(file.errorString());
        return ReadStatus::Error;
    }
    if (outBytes.size() > maxBytes) {
        outBytes.clear();
        outError = TemplateFanout::tr("the file has more than %1 KiB").arg(maxBytes / 1024);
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
        outError = TemplateFanout::tr("the output %1 must not be a symbolic link").arg(cleanOutPath);
        return true;
    }
    if (isNonRegularExistingTarget(cleanOutPath)) {
        outError = TemplateFanout::tr("the output %1 is no regular file").arg(cleanOutPath);
        return true;
    }

    const QString parentDir = QFileInfo(cleanOutPath).path();
    if (isSymlinkPath(parentDir)) {
        outError = TemplateFanout::tr("the folder of the output %1 must not be a symbolic link").arg(cleanOutPath);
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
                outError = TemplateFanout::tr("the folder %1 of the output %2 must not be a symbolic link")
                               .arg(cur, cleanOutPath);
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
        outError = TemplateFanout::tr("the folder %1 cannot be made").arg(parentDir);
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
        outError = TemplateFanout::tr("%1 cannot be written: %2").arg(cleanOutPath, out.errorString());
        return false;
    }
    const qint64 written = out.write(payload);
    if (written != payload.size()) {
        out.cancelWriting();
        outError = TemplateFanout::tr("%1 cannot be written: %2").arg(cleanOutPath, out.errorString());
        return false;
    }
    if (hasUnsafeOutputSymlink(cleanOutPath, outError)) {
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        outError = TemplateFanout::tr("%1 cannot be written: %2").arg(cleanOutPath, out.errorString());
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

QString TemplateFanout::manifestMistake(const QJsonObject& manifest)
{
    const QJsonValue templates = manifest.value(QLatin1String("templates"));
    if (!templates.isArray()) {
        return tr("templates must be a list");
    }
    return templates.toArray().size() > MaxEntries ? tr("templates must have at most %1 entries").arg(MaxEntries)
                                                   : QString();
}

FanoutResult TemplateFanout::run(const QVariantMap& tokens, const QString& manifestPath)
{
    if (manifestPath.isEmpty()) {
        return {};
    }

    const auto refuse = [&manifestPath](const QString& reason) {
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme: template manifest" << manifestPath << ":" << reason;
        return FanoutResult{.failed = 1, .errors = {reason}};
    };

    QByteArray manifestBytes;
    QString readErr;
    const ReadStatus status = readRegularFileNoFollow(manifestPath, MaxManifestBytes, manifestBytes, readErr);
    if (status == ReadStatus::Missing) {
        return {};
    }
    if (status == ReadStatus::Error) {
        return refuse(readErr);
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(manifestBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return refuse(tr("the file is no valid JSON: %1").arg(parseError.errorString()));
    }
    if (!doc.isObject()) {
        return refuse(tr("the file must hold an object"));
    }
    return run(tokens, doc.object(), QDir(QFileInfo(manifestPath).absolutePath()));
}

FanoutResult TemplateFanout::run(const QVariantMap& tokens, const QJsonObject& manifest, const QDir& folder)
{
    FanoutResult result;
    const auto fail = [&result](const QString& reason) {
        qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme: template manifest:" << reason;
        ++result.failed;
        result.errors.append(reason);
    };
    if (const QString mistake = manifestMistake(manifest); !mistake.isEmpty()) {
        fail(mistake);
        return result;
    }

    const QJsonArray entries = manifest.value(QLatin1String("templates")).toArray();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const auto failEntry = [&fail, i](const QString& reason) {
            fail(tr("in template %1, %2").arg(i + 1).arg(reason));
        };
        const QJsonValue& val = entries.at(i);
        if (!val.isObject()) {
            fail(tr("template %1 must be an object").arg(i + 1));
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QJsonValue enabledVal = obj.value(QLatin1String("enabled"));
        if (!enabledVal.isUndefined()) {
            if (!enabledVal.isBool()) {
                failEntry(tr("enabled must be true or false"));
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
            failEntry(
                tr("%1 must be text").arg(inputVal.isString() ? QStringLiteral("output") : QStringLiteral("input")));
            continue;
        }

        const QString rawInput = inputVal.toString();
        const QString rawOutput = outputVal.toString();
        if (hasUnsafePathCharsOrTraversal(rawInput)) {
            failEntry(tr("input must be a path without \"..\" and without a backslash"));
            continue;
        }
        if (hasUnsafePathCharsOrTraversal(rawOutput)) {
            failEntry(tr("output must be a path without \"..\" and without a backslash"));
            continue;
        }

        const QString expandedInput = expandHomePrefix(rawInput);
        const QString resolvedInput =
            QDir::cleanPath(QFileInfo(expandedInput).isAbsolute() ? expandedInput : folder.filePath(expandedInput));

        const QString expandedOutput = expandHomePrefix(rawOutput);
        if (!QFileInfo(expandedOutput).isAbsolute()) {
            failEntry(tr("output must be an absolute path, or start with \"~/\""));
            continue;
        }
        const QString resolvedOutput = QDir::cleanPath(expandedOutput);

        QByteArray templateBytes;
        QString templateErr;
        const ReadStatus tplStatus =
            readRegularFileNoFollow(resolvedInput, MaxTemplateBytes, templateBytes, templateErr);
        if (tplStatus != ReadStatus::Ok) {
            failEntry(tplStatus == ReadStatus::Missing ? tr("there is no file %1").arg(resolvedInput)
                                                       : tr("%1: %2").arg(resolvedInput, templateErr));
            continue;
        }

        const QString rendered = TemplateEngine::render(QString::fromUtf8(templateBytes), tokens);
        QString writeErr;
        if (!writeRenderedAtomic(resolvedOutput, rendered.toUtf8(), writeErr)) {
            failEntry(writeErr);
            continue;
        }

        ++result.rendered;
    }

    return result;
}

} // namespace PhosphorTheme
