// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QString>
#include <QStringView>

#include <expected>

namespace PhosphorServiceFiles {

/// The longest file name, in bytes of UTF-8 (`NAME_MAX` of Linux).
inline constexpr qsizetype kMaxFileNameBytes = 255;

/// Why a text cannot be the name of a file.
enum class FileNameError : quint8 {
    Empty,
    /// The name has a "/".
    HasSlash,
    /// The name has a NUL character.
    HasNul,
    /// The name is "." or "..".
    IsDotOrDotDot,
    /// The name is longer than `kMaxFileNameBytes`.
    TooLong,
    /// The name has half of a surrogate pair, which UTF-8 cannot hold.
    NotUnicode,
};

/// Text of another program, such as a file name, in a form that a view can
/// show. Each control character, line break and character that changes the
/// direction of the text becomes U+FFFD. Thus "evil\u202Egnp.exe" cannot look
/// like "evilexe.png". Most characters that show nothing become U+FFFD too.
/// The joiners U+200C and U+200D, the variation selectors and the tag
/// characters stay, because scripts and emoji need them. So two names can
/// still look the same. The result is for the eye only. It is not the name of
/// a file.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT QString displayText(QStringView text);

/// Checks a name that the user wants to give to a file. It does not look at
/// the disk, so the file can still exist already.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT std::expected<void, FileNameError> checkFileName(QStringView name);

} // namespace PhosphorServiceFiles
