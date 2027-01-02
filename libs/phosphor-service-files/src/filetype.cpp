// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filetype.h"

#include "desktopfile.h"
#include "filecontent.h"
#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/FileType.h>

#include <QMimeDatabase>
#include <QMimeType>

#include <algorithm>
#include <array>

namespace PhosphorServiceFiles {

QString typeOfSpecialFile(mode_t mode)
{
    if (S_ISDIR(mode)) {
        return QStringLiteral("inode/directory");
    }
    if (S_ISFIFO(mode)) {
        return QStringLiteral("inode/fifo");
    }
    if (S_ISSOCK(mode)) {
        return QStringLiteral("inode/socket");
    }
    if (S_ISCHR(mode)) {
        return QStringLiteral("inode/chardevice");
    }
    return QStringLiteral("inode/blockdevice");
}

bool isProgramType(const QMimeType& type)
{
    // Those that do not inherit application/x-executable in each version of the
    // MIME database. A name that the database does not know changes nothing.
    constexpr std::array names{
        "application/x-executable",  "application/x-ms-dos-executable",
        "application/x-msdownload",  "application/vnd.microsoft.portable-executable",
        "application/x-msi",         "application/x-bat",
        "application/x-ms-shortcut", "application/x-shellscript",
        "application/x-sharedlib",   "application/x-java-archive",
        "text/x-ms-regedit",
    };
    return std::ranges::any_of(names, [&type](const char* name) {
        return type.inherits(QLatin1String(name));
    });
}

std::span<const QLatin1StringView> archiveTypes()
{
    // A package for an app, such as .rpm, .deb or .jar, and a disk image are not here.
    static constexpr std::array names{
        QLatin1StringView("application/zip"),
        QLatin1StringView("application/x-7z-compressed"),
        QLatin1StringView("application/vnd.rar"),
        QLatin1StringView("application/x-tar"),
        QLatin1StringView("application/x-ustar"),
        QLatin1StringView("application/x-compressed-tar"),
        QLatin1StringView("application/x-brotli-compressed-tar"),
        QLatin1StringView("application/x-bzip1-compressed-tar"),
        QLatin1StringView("application/x-bzip2-compressed-tar"),
        QLatin1StringView("application/x-bzip3-compressed-tar"),
        QLatin1StringView("application/x-lrzip-compressed-tar"),
        QLatin1StringView("application/x-lz4-compressed-tar"),
        QLatin1StringView("application/x-lzip-compressed-tar"),
        QLatin1StringView("application/x-lzma-compressed-tar"),
        QLatin1StringView("application/x-rzip-compressed-tar"),
        QLatin1StringView("application/x-tarz"),
        QLatin1StringView("application/x-tzo"),
        QLatin1StringView("application/x-xz-compressed-tar"),
        QLatin1StringView("application/x-zstd-compressed-tar"),
        QLatin1StringView("application/vnd.ms-cab-compressed"),
        QLatin1StringView("application/x-ace"),
        QLatin1StringView("application/x-alz"),
        QLatin1StringView("application/x-arj"),
        QLatin1StringView("application/x-cpio"),
        QLatin1StringView("application/x-cpio-compressed"),
        QLatin1StringView("application/x-lha"),
        QLatin1StringView("application/x-stuffit"),
        QLatin1StringView("application/x-xar"),
        QLatin1StringView("application/x-zoo"),
    };
    return names;
}

bool isArchiveType(QStringView mimeType)
{
    return std::ranges::any_of(archiveTypes(), [mimeType](QLatin1StringView name) {
        return mimeType == name;
    });
}

namespace {

/// False when the head has a control character that no text has, such as NUL. A
/// script can have a bell or the start of a color.
bool isText(QByteArrayView head)
{
    constexpr char escape = 0x1B;
    return std::ranges::none_of(head, [](char c) {
        return c >= 0 && c < ' ' && !(c >= '\a' && c <= '\r') && c != escape;
    });
}

/// True when the content fits the type that the name tells. The content can be
/// of the type, of a parent, such as a plain text, or of a child.
bool fits(const QMimeType& byName, const QMimeType& byContent)
{
    const bool isUnknown = byContent.isDefault() || byContent.name() == QLatin1String("application/x-zerosize");
    const QString text = QStringLiteral("text/plain");
    if (byName.inherits(text)) {
        // A script has the type of a program as a parent, but it is no binary.
        return isUnknown || byContent.inherits(text);
    }
    return isUnknown || byContent.inherits(byName.name()) || byName.inherits(byContent.name());
}

} // namespace

QString typeText(const QMimeType& type)
{
    // Qt gives the identifier when the type has no comment.
    const QString text = type.comment();
    return text == type.name() ? QString() : displayText(text);
}

QString typeOfContent(const QMimeDatabase& types, const QByteArray& fileName, QByteArrayView head)
{
    const QString name = decodeUtf8(fileName);
    const QByteArray content = head.toByteArray();
    const QList<QMimeType> byName = types.mimeTypesForFileName(name);
    QMimeType type = byName.size() == 1 ? byName.constFirst() : types.mimeTypeForFileNameAndData(name, content);
    if (isProgramType(type)) {
        // An app can execute the file, so the name and the content must agree.
        if (!byName.isEmpty() && std::ranges::none_of(byName, isProgramType)) {
            type = byName.constFirst();
        } else if (!byName.isEmpty() && type.inherits(QStringLiteral("text/plain")) && isText(head)) {
            // The type stays. The database only guesses the language of a text.
        } else if (const QMimeType byContent = types.mimeTypeForData(content); !fits(type, byContent)) {
            type = byContent;
        }
    }
    const QString desktop = QStringLiteral("application/x-desktop");
    const auto isDesktop = [&desktop](const QMimeType& one) {
        return one.inherits(desktop);
    };
    // The database also takes some settings for it, such as a file that starts
    // with "# Config File". It is right when a group for it follows.
    if (isDesktop(type) && std::ranges::none_of(byName, isDesktop) && !hasEntryGroup(head)) {
        return byName.isEmpty() ? QStringLiteral("text/plain") : byName.constFirst().name();
    }
    return type.name();
}

QString typeOfRegularFile(const QMimeDatabase& types, int folder, const QByteArray& fileName, int flags)
{
    const QList<QMimeType> byName = types.mimeTypesForFileName(decodeUtf8(fileName));
    if (byName.size() == 1 && !isProgramType(byName.constFirst())) {
        return byName.constFirst().name();
    }
    const auto file = openToRead(folder, fileName, flags);
    if (const auto head = file ? readContent(*file, kMimeBytes, Limit::Truncate) : std::unexpected(file.error())) {
        return typeOfContent(types, fileName, *head);
    }
    return byName.isEmpty() ? QStringLiteral("application/octet-stream") : byName.constFirst().name();
}

} // namespace PhosphorServiceFiles
