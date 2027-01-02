// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

#include <span>

#include <sys/stat.h>

class QMimeDatabase;
class QMimeType;

namespace PhosphorServiceFiles {

/// The MIME type of an entry that is no regular file, such as
/// `inode/directory`.
[[nodiscard]] QString typeOfSpecialFile(mode_t mode);

/// The most bytes from the start of a file that the MIME database gets.
inline constexpr qint64 kMimeBytes = 4096;

/// True for a type that an app can execute when it opens the file, such as a
/// Windows program or a script.
[[nodiscard]] bool isProgramType(const QMimeType& type);

/// The name of a type in the language of the user. Empty for a type that has no name there, because its identifier,
/// such as `application/x-example`, is not a text for the user.
[[nodiscard]] QString typeText(const QMimeType& type);

/// The types of `isArchiveType()`. A test compares them with the MIME database.
[[nodiscard]] std::span<const QLatin1StringView> archiveTypes();

/// The MIME type of a regular file. The name decides when it is clear, and else
/// the start of the content does too. The name of a program counts only when the
/// content agrees or is not known. The name of a script counts for each text. So a picture named "setup.exe" is a
/// picture, and a program named "photo.jpg" is one too.
[[nodiscard]] QString typeOfContent(const QMimeDatabase& types, const QByteArray& fileName, QByteArrayView head);

/// `typeOfContent()` for a file in the open folder. It opens only a file whose
/// name is not clear or is that of a program. `flags` are those of `openToRead()`.
[[nodiscard]] QString typeOfRegularFile(const QMimeDatabase& types, int folder, const QByteArray& fileName,
                                        int flags = 0);

} // namespace PhosphorServiceFiles
