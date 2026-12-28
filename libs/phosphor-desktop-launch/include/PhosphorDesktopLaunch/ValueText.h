// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

namespace PhosphorDesktopLaunch {

/// The longest value of a `.desktop` file, in bytes, that nobody checked
/// before.
inline constexpr qsizetype kMaxValueBytes = 4096;

/// Bytes as text, with U+FFFD for each bad byte. `QString::fromUtf8()` drops a
/// byte order mark at the start, and a name without its mark is another name.
/// So this function keeps the mark.
[[nodiscard]] QString decodeUtf8(const QByteArray& bytes);

/// The start of a value for a log. A value of a file can have a megabyte.
[[nodiscard]] QString shortText(const QString& value);

/// Resolves the escapes of a value of the type string (`\s`, `\n`, `\t`, `\r`
/// and `\\`) and of the characters in `others`. Each other backslash stays.
[[nodiscard]] QByteArray unescapedValue(QByteArrayView value, QByteArrayView others = {});

} // namespace PhosphorDesktopLaunch
