// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

/// The part of a `.desktop` file that an icon on the desktop needs.
struct DesktopFile
{
    enum class Type : quint8 {
        Application,
        Link,
    };
    Type type = Type::Application;
    QString name;
    QString icon;
    QString url;
};

/// Why a file is no app link and no location link.
enum class DesktopFileError : quint8 {
    /// The file does not start with the group "Desktop Entry".
    NoEntryGroup,
    /// The type is missing, or it is not one of `DesktopFile::Type`.
    OtherType,
    /// A location link has no URL.
    NoUrl,
};

/// Reads the group "Desktop Entry". `languages` are the languages of the user
/// in the form of the keys ("de_AT", "de"), the best one first.
[[nodiscard]] std::expected<DesktopFile, DesktopFileError> parseDesktopFile(QByteArrayView content,
                                                                            const QList<QByteArray>& languages);

/// The languages for `parseDesktopFile()`, from the variables of the
/// environment (`LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, `LANG`).
[[nodiscard]] QList<QByteArray> desktopFileLanguages();

} // namespace PhosphorServiceFiles
