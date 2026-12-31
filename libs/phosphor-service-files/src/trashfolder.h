// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QString>

#include <expected>
#include <utility>
#include <vector>

namespace PhosphorServiceFiles {

// The folders of the trash, as the trash specification 1.0 of freedesktop.org
// tells: one in the home, and one on each other disk.

inline constexpr char kFilesFolder[] = "files";
inline constexpr char kInfoFolder[] = "info";
/// The end of the name of an info file.
inline constexpr char kInfoSuffix[] = ".trashinfo";

/// What the environment says about the trash.
struct TrashEnvironment
{
    /// `$XDG_DATA_HOME`. Its folder "Trash" is the trash of the home. Empty
    /// when the user has no home.
    QByteArray dataHome;
    /// The list of the mounted disks, in the form of `/proc/self/mountinfo`.
    QByteArray mounts;
};

/// Call it in the thread of the program, which can change the environment. In
/// a test, an environment that leads out of the test folder ends the program.
[[nodiscard]] TrashEnvironment readTrashEnvironment();

/// Where a trash can be.
struct TrashPlace
{
    /// The path of the folder that holds the trash.
    QByteArray parent;
    /// The name of the trash in it.
    QByteArray name;
    /// The top folder of the disk. Empty for the trash of the home.
    QByteArray top;

    [[nodiscard]] QByteArray path() const;
};

/// A trash that is open.
struct TrashFolder
{
    TrashPlace place;
    Descriptor files;
    /// Not valid when the trash has no folder for the info files. Only a trash
    /// that is opened with `WhenMissing::Make` always has it.
    Descriptor info;
};

enum class WhenMissing : quint8 {
    Fail,
    Make,
};

/// Why a trash does not open.
struct TrashFault
{
    /// The `errno` value, or 0 when the trash is refused.
    int error = 0;
    /// In English, for the log.
    QString reason;

    /// True when there is no trash that the user can use. Otherwise the disk or
    /// the system failed, and the trash can be there.
    [[nodiscard]] bool isNoTrash() const;
};

using TrashResult = std::expected<TrashFolder, TrashFault>;

/// Opens a trash that belongs to the user. It refuses a link. On another disk
/// than that of the home, it also refuses a folder that others can write.
[[nodiscard]] TrashResult openTrash(const TrashPlace& place, WhenMissing missing);
[[nodiscard]] TrashResult openHomeTrash(const TrashEnvironment& environment, WhenMissing missing);
/// The trash at the top of the disk that holds a folder.
[[nodiscard]] TrashResult openDiskTrash(const TrashEnvironment& environment, const Node& folder, WhenMissing missing);
/// True when the folder and the trash of the home are on one disk.
[[nodiscard]] bool isOnHomeDisk(const TrashEnvironment& environment, const Node& folder);

/// False when no entry of the folder can go to a trash: there is none, and none can be
/// made. It makes nothing.
[[nodiscard]] bool canTakeEntries(const Descriptor& folder, const TrashEnvironment& environment);

/// Each place that can have a trash of the user: the home, then two for each
/// disk that is mounted now. The file systems of the kernel have none. A
/// network disk has none too, because each look would hang while its server is
/// away.
[[nodiscard]] std::vector<TrashPlace> trashPlaces(const TrashEnvironment& environment);
struct AllTrash
{
    /// One that has two paths is in the list once.
    std::vector<TrashFolder> folders;
    /// Each place that failed. A place with no trash is not one of them.
    std::vector<std::pair<TrashPlace, TrashFault>> faults;
    /// False when there is one more that the user cannot use, such as a link or, on
    /// another disk, a folder with no rights. It is not in `faults`. Also false when the
    /// list of the disks cannot be read.
    bool isComplete = true;
};
/// Each trash that is there.
[[nodiscard]] AllTrash openEachTrash(const TrashEnvironment& environment);

/// The folder at a path, or the nearest one above it that is there.
struct NearestFolder
{
    Descriptor folder;
    /// The names from there to the path.
    QByteArrayList missing;
};
[[nodiscard]] std::expected<NearestFolder, int> nearestFolder(QByteArray path);

} // namespace PhosphorServiceFiles
