// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QString>
#include <QStringView>

#include <expected>

namespace PhosphorServiceFiles {

/// The longest file name, in bytes of UTF-8 (`NAME_MAX` of Linux).
inline constexpr qsizetype kMaxFileNameBytes = 255;

/// Text of another program, such as a file name, in a form that a view can
/// show. Each control character, line break and character that changes the
/// direction of the text becomes U+FFFD. Thus "evil\u202Egnp.exe" cannot look
/// like "evilexe.png". Most characters that show nothing become U+FFFD too,
/// and so does each mark that makes a stack on a letter too high, because it
/// covers the lines above or below. A letter can have four marks, and six more
/// marks that have a width. Two more letters can join below it, and more in the
/// scripts of India.
/// The letters of Duployan shorthand and the Indic Siyaq numbers become U+FFFD,
/// because the text after them goes back over them.
/// The break U+200B, the joiners U+200C and U+200D, the variation selectors and the tag
/// characters stay, because scripts and emoji need them. So two names can
/// still look the same. The result is for the eye only. It is not the name of
/// a file.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT QString displayText(QStringView text);

/// False for a text that shows nothing, such as only spaces and joiners.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT bool hasVisibleText(QStringView text);

/// Checks a name that the user wants to give to a file. It does not look at
/// the disk, so the file can still exist already.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT std::expected<void, FileNameError> checkFileName(QStringView name);

} // namespace PhosphorServiceFiles
