// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileName.h>

#include <QByteArray>
#include <QString>

namespace PhosphorServiceFiles {

/// The name of a file as text, with U+FFFD for each bad byte. A path of Qt
/// drops a byte order mark at the start of a name, and a name without its mark
/// is the name of another file. So this function keeps the mark.
[[nodiscard]] QString decodeUtf8(const QByteArray& bytes);

/// The start of a value for a log. A value of a file can have a megabyte.
[[nodiscard]] QString shortText(const QString& value);

/// The text of an `errno` value.
[[nodiscard]] QString errorText(int error);

/// The name of a file for a log, in quotation marks and safe to show.
[[nodiscard]] QString quotedName(const QByteArray& name);

/// A name that can get a number, such as "Notes 2.txt".
struct NumberedName
{
    QByteArray stem;
    /// With its dot. Empty for a folder.
    QByteArray extension;

    /// The name with this number before the extension. The numbers start with
    /// 2, and 1 gives the name with no number. The stem gets shorter when the
    /// name is longer than `maxBytes`. The cut never divides a character.
    [[nodiscard]] QByteArray withNumber(int number, qsizetype maxBytes = kMaxFileNameBytes) const;
};

/// Divides a name. The name of a folder has no extension, because "Version
/// 1.2" becomes "Version 1.2 2".
[[nodiscard]] NumberedName numberedName(const QByteArray& name, bool isFolder);

} // namespace PhosphorServiceFiles
