// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <expected>

namespace PhosphorServiceFiles {

// The files on a clipboard, in the formats of the file managers. These functions
// read no file and no clipboard.

/// The most files of one list, and the most bytes of one format.
inline constexpr qsizetype kMaxClipboardFiles = 10000;
inline constexpr qsizetype kMaxClipboardBytes = 4 * 1024 * 1024;

/// The bytes of each format, by the name of the format.
using ClipboardContents = QMap<QString, QByteArray>;

struct ClipboardFiles
{
    /// The exact bytes of absolute paths, each one once.
    QByteArrayList paths;
    /// A paste moves the files. Else it copies them.
    bool isCut = false;

    [[nodiscard]] bool operator==(const ClipboardFiles&) const = default;
};

/// The formats that `readClipboardFiles()` needs.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT QStringList clipboardFileFormats();

/// Reads the files of another program. The contents are data of that program, so
/// one bad entry refuses the list: one that is not on this computer, or whose path
/// is relative, has "." or "..", or has a NUL. It is a cut only when a format says
/// so, and none says that it is a copy or names other files.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT std::expected<ClipboardFiles, FilePasteError>
readClipboardFiles(const ClipboardContents& contents);

/// The contents for other programs. Empty when `readClipboardFiles()` would not
/// read these files.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT ClipboardContents writeClipboardFiles(const ClipboardFiles& files);

} // namespace PhosphorServiceFiles
