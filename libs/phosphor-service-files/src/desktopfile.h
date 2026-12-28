// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorDesktopLaunch/ValueText.h>

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

/// A text that is longer than `kMaxValueBytes` counts as no text, so that a
/// name of a megabyte does not get to a text layout.
using PhosphorDesktopLaunch::kMaxValueBytes;
using PhosphorDesktopLaunch::unescapedValue;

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

/// One entry of the menu of an app, such as "New private window".
struct AppAction
{
    /// The key of the action in the file.
    QString id;
    QString name;
    QString icon;
    /// As in `AppFile`.
    QByteArray exec;
};

/// All that the start of an app needs. The names and the icons are texts. The
/// other values are the exact bytes of the file, with their escapes, because a
/// text can lose bytes.
struct AppFile
{
    QString name;
    QString icon;
    QByteArray exec;
    QByteArray tryExec;
    QByteArray path;
    bool isInTerminal = false;
    bool isDBusActivatable = false;
    QList<AppAction> actions;
};

/// The most actions of one app.
inline constexpr qsizetype kMaxAppActions = 32;

/// Reads the group "Desktop Entry". `languages` are the languages of the user
/// in the form of the keys ("de_AT", "de"), the best one first.
[[nodiscard]] std::expected<DesktopFile, DesktopFileError> parseDesktopFile(QByteArrayView content,
                                                                            const QList<QByteArray>& languages);

/// Reads an app with its actions. A file of another type gives `OtherType`. An
/// action with no group or with no name in any language is left out. An action
/// with no name in the language of the user has its id as the name.
[[nodiscard]] std::expected<AppFile, DesktopFileError> parseAppFile(QByteArrayView content,
                                                                    const QList<QByteArray>& languages);

/// The languages for `parseDesktopFile()`, from the variables of the
/// environment (`LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, `LANG`).
[[nodiscard]] QList<QByteArray> desktopFileLanguages();

} // namespace PhosphorServiceFiles
