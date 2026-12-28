// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "mimeapps.h"
#include "systemapps.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QString>
#include <QStringList>

#include <expected>
#include <functional>

namespace PhosphorServiceFiles {

/// Where the files `mimeapps.list` are, apart from the application folders.
struct MimeAppsPlaces
{
    /// `$XDG_CONFIG_HOME`.
    QByteArray userConfig;
    /// `$XDG_CONFIG_DIRS`.
    QByteArrayList systemConfig;
    /// The names of `$XDG_CURRENT_DESKTOP`, in their order.
    QByteArrayList desktops;
};

/// Reads the environment. Call it in the thread of the program.
[[nodiscard]] MimeAppsPlaces mimeAppsPlacesFromEnvironment();

/// The files of one folder.
struct MimeAppsLevel
{
    /// `$desktop-mimeapps.list` for each desktop. Only their defaults count.
    QList<MimeAppsList> desktops;
    MimeAppsList main;
    /// The application folder with this number in `appFolderList()`, or -1 for
    /// a folder of settings.
    qsizetype appFolder = -1;
};

/// The application folders, the most important one first.
[[nodiscard]] QByteArrayList appFolderList(const AppFolders& folders);

/// All files, the most important folder first. The first level is that of the
/// user, also when it has no file.
struct MimeAppsFiles
{
    QList<MimeAppsLevel> levels;
    /// Files that are there and count as empty, because they cannot be read.
    /// English, for a log.
    QStringList faults;
};
[[nodiscard]] MimeAppsFiles readMimeAppsFiles(const MimeAppsPlaces& places, const AppFolders& folders);

/// Why the file of the user was not changed.
struct SaveProblem
{
    enum class Kind : quint8 {
        /// An `errno` value tells why.
        System,
        /// Another program holds the lock, or writes the file again and again.
        Busy,
        /// `ChangeFile` refused the change.
        Refused,
        /// The file is there, and it is no valid list. See `checkMimeApps()`.
        Damaged,
    };
    Kind kind = Kind::System;
    int error = 0;
    /// English, for a log.
    QString reason;
};

/// Gives the new content for the present one. The error is a reason, and the
/// file then stays as it is.
using ChangeFile = std::function<std::expected<QByteArray, QString>(const QByteArray& content)>;

/// Changes `$XDG_CONFIG_HOME/mimeapps.list`, and makes it when it is missing.
///
/// The new file takes the place of the old one in one step. A symbolic link
/// stays, and its target changes. The lock is the one that KDE programs take.
/// Other programs take none. So the file that leaves its place must be the one
/// that was read, else it comes back and `change` runs again with it. After an
/// error, the file is as it was.
[[nodiscard]] std::expected<void, SaveProblem> changeUserMimeApps(const MimeAppsPlaces& places,
                                                                  const ChangeFile& change);

} // namespace PhosphorServiceFiles
