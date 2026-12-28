// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QObject>
#include <QString>

namespace PhosphorServiceFiles {
Q_NAMESPACE_EXPORT(PHOSPHORSERVICEFILES_EXPORT)

/// What an entry of a folder is for the user. A link has the kind of its
/// target.
enum class EntryKind : quint8 {
    Folder,
    /// A `.desktop` file with `Type=Application`.
    AppLink,
    /// A `.desktop` file with `Type=Link` and a URL.
    LocationLink,
    /// A file with an `image/` MIME type.
    Picture,
    /// Each other entry, also a dangling link, a FIFO and a socket.
    File,
};
Q_ENUM_NS(EntryKind)

/// What the model knows about the desktop folder. Only `Ready` has entries.
enum class FolderState : quint8 {
    /// The first scan has not ended.
    Loading,
    Ready,
    /// The desktop folder is the home folder. Its files are not shown.
    HomeFolder,
    /// There is no folder at the path.
    Missing,
    /// There is something else than a folder at the path.
    NotAFolder,
    /// The folder is there, but the system does not let the user read it.
    Unreadable,
};
Q_ENUM_NS(FolderState)

enum class SortKey : quint8 {
    /// The label, with the rules of the user's language and numbers by value.
    Name,
    /// The kind, then the MIME type.
    Type,
    Size,
    Modified,
    /// No sort key. The rows keep their order, and new entries come last.
    Manual,
};
Q_ENUM_NS(SortKey)

/// One entry of a folder, as plain data. All text comes from other programs.
struct FileEntry
{
    /// The exact bytes of the name on the disk. It is the key of the entry in
    /// its folder. Use it for each action on the file.
    QByteArray fileName;
    /// `fileName` as text. A name that is not valid UTF-8 has U+FFFD for each
    /// bad byte, and `nameIsUtf8` is false.
    QString name;
    /// The text for the view, always safe to show (`displayText()`). It is the
    /// name, or `appName` for a location link and for an app that may launch.
    /// An app that may not launch shows its file name, so that a downloaded
    /// file cannot take the name of another one.
    QString label;
    /// The absolute path. Empty when `nameIsUtf8` is false, because no text
    /// can name that file.
    QString path;
    QString mimeType;
    /// The text of the link, when `isSymlink` is true.
    QString linkTarget;
    /// From a `.desktop` file: `Name` in the user's language, `Icon` and
    /// `URL`. The values are not checked.
    QString appName;
    QString icon;
    QString url;
    /// The identity of the entry itself. For a link, it is that of the link.
    quint64 device = 0;
    quint64 inode = 0;
    /// The size in bytes and the modification time in nanoseconds since 1970.
    /// For a link, they are those of the target. The size of a folder is 0.
    qint64 size = 0;
    qint64 modified = 0;
    EntryKind kind = EntryKind::File;
    bool nameIsUtf8 = true;
    bool isSymlink = false;
    /// The target of the link is missing or cannot be reached, or the link
    /// leads back to itself.
    bool isDangling = false;
    /// The name starts with "." or ends with "~".
    bool isHidden = false;
    /// The entry is an app link, and its owner may execute it.
    bool mayLaunch = false;

    [[nodiscard]] bool operator==(const FileEntry&) const = default;
};

} // namespace PhosphorServiceFiles
