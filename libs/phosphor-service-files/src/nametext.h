// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorDesktopLaunch/ValueText.h>
#include <PhosphorServiceFiles/FileName.h>

#include <QByteArray>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

using PhosphorDesktopLaunch::decodeUtf8;
using PhosphorDesktopLaunch::shortText;

/// The text of an `errno` value.
[[nodiscard]] QString errorText(int error);

/// The name of a file for a log, in quotation marks and safe to show.
[[nodiscard]] QString quotedName(const QByteArray& name);

/// Two names with one key can be one name on a disk that ignores case. Such a disk can ignore
/// characters that nobody sees too.
[[nodiscard]] QString caseKey(const QByteArray& name);

/// Checks the name of an entry that is there. It can have bytes that are not
/// UTF-8, but a path would lead out of the folder.
[[nodiscard]] std::expected<void, FileNameError> checkNameOfEntry(const QByteArray& name);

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
    /// The same, but 1 is a number as each other one.
    [[nodiscard]] QByteArray withEachNumber(int number, qsizetype maxBytes = kMaxFileNameBytes) const;
};

/// Divides a name. The name of a folder has no extension, because "Version
/// 1.2" becomes "Version 1.2 2".
[[nodiscard]] NumberedName numberedName(const QByteArray& name, bool isFolder);

} // namespace PhosphorServiceFiles
