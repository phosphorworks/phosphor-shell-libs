// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QSet>

#include <optional>

namespace PhosphorServiceFiles {

/// The folders with the `.desktop` files of the apps.
struct AppFolders
{
    /// `$XDG_DATA_HOME/applications`.
    QByteArray user;
    /// `applications` in each folder of `$XDG_DATA_DIRS`.
    QByteArrayList system;

    [[nodiscard]] bool operator==(const AppFolders&) const = default;
};

/// Reads the environment. Call it in the thread of the program.
[[nodiscard]] AppFolders appFoldersFromEnvironment();

/// The path of an open file with no link in it, or nothing.
[[nodiscard]] QByteArray realPath(const Descriptor& file);

/// True when the open folder is one of the application folders or is below
/// one, after each link in both paths.
[[nodiscard]] bool isInAppFolder(const Descriptor& folder, const AppFolders& folders);

/// Finds the `.desktop` files that only root can change.
///
/// Such a file came with the system, so a link to it needs no approval. Each
/// fault and each doubt gives false. It looks at the disk at the first
/// question that needs it, and keeps the list of the files. So make a new
/// object for each scan and for each launch.
class SystemApps
{
public:
    explicit SystemApps(AppFolders folders);

    /// Judges the open file, and not the name that led to it. It is true when
    /// all of these are true:
    ///  - The program does not run as root.
    ///  - The file is regular. Root owns it and each folder on its path, and
    ///    nobody else can write into one of them. The mode tells that, and also
    ///    access(), which knows the access lists. A sticky folder that others
    ///    can write, but not this user, counts too. Nobody can replace an entry
    ///    of root in it.
    ///  - It is an entry of a system application folder. The same rule holds
    ///    for the path of that folder.
    [[nodiscard]] bool has(const Descriptor& file);

private:
    AppFolders m_folders;
    /// The device and the inode of each entry.
    std::optional<QSet<QByteArray>> m_entries;
};

} // namespace PhosphorServiceFiles
