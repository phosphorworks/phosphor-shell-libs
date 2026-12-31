// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashfolder.h"

#include "nametext.h"
#include "trashgate.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <optional>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

constexpr char kHomeTrash[] = "Trash";
constexpr char kSharedTrash[] = ".Trash";

/// File systems of the kernel, which hold no files of the user.
constexpr std::string_view kKernelTypes[] = {
    "autofs",      "bdev",       "binfmt_misc", "bpf",      "cgroup",   "cgroup2", "configfs",
    "cpuset",      "debugfs",    "devpts",      "devtmpfs", "efivarfs", "fusectl", "fuse.gvfsd-fuse",
    "fuse.portal", "hugetlbfs",  "mqueue",      "nsfs",     "proc",     "pstore",  "ramfs",
    "rpc_pipefs",  "securityfs", "selinuxfs",   "sysfs",    "tmpfs",    "tracefs",
};

constexpr std::string_view kNetworkTypes[] = {
    "9p",          "afs",       "ceph",       "cifs",   "fuse.cephfs", "fuse.curlftpfs", "fuse.glusterfs",
    "fuse.rclone", "fuse.s3fs", "fuse.sshfs", "lustre", "nfs",         "nfs4",           "smb3",
};

struct Disk
{
    quint64 mount = 0;
    /// The path where the disk is mounted.
    QByteArray top;
};

bool canHaveTrash(const QByteArray& type)
{
    const std::string_view name(type.constData(), size_t(type.size()));
    return !std::ranges::contains(kKernelTypes, name) && !std::ranges::contains(kNetworkTypes, name);
}

/// The list of the mounts writes a space, a tab, a line break and a backslash
/// as "\040" and so on.
QByteArray unescaped(const QByteArray& text)
{
    QByteArray plain;
    for (qsizetype i = 0; i < text.size(); ++i) {
        bool ok = false;
        const uint code = text[i] == '\\' && i + 3 < text.size() ? text.sliced(i + 1, 3).toUInt(&ok, 8) : 0;
        plain += ok ? char(code) : text[i];
        i += ok ? 3 : 0;
    }
    return plain;
}

/// The error is that of the list.
std::expected<std::vector<Disk>, QFileDevice::FileError> readDisks(const TrashEnvironment& environment)
{
    std::vector<Disk> disks;
    QFile file(QFile::decodeName(environment.mounts));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(file.error());
    }
    // "36 35 98:0 /root /mnt rw,noatime master:1 - ext4 /dev/sda1 rw". The
    // number of the fields before the "-" can change.
    constexpr qsizetype topField = 4;
    const QByteArrayList lines = file.readAll().split('\n');
    if (file.error() != QFileDevice::NoError) {
        return std::unexpected(file.error());
    }
    for (const QByteArray& line : lines) {
        const QByteArrayList fields = line.split(' ');
        const qsizetype end = fields.indexOf("-", topField + 1);
        if (end > 0 && end + 1 < fields.size() && canHaveTrash(fields[end + 1])) {
            disks.push_back({fields[0].toULongLong(), unescaped(fields[topField])});
        }
    }
    return disks;
}

/// The two places for a trash on a disk. The first one is in a folder that all
/// users share.
std::vector<TrashPlace> placesOf(const QByteArray& top)
{
    const QByteArray user = QByteArray::number(::geteuid());
    const QByteArray shared = (top == "/" ? QByteArray() : top) + '/' + kSharedTrash;
    return {{shared, user, top}, {top, QByteArray(kSharedTrash) + '-' + user, top}};
}

std::unexpected<TrashFault> refusal(const QByteArray& path, const QString& why, int error = 0)
{
    return std::unexpected(TrashFault{error, quotedName(path) + QLatin1String(" cannot be a trash: ") + why});
}

std::unexpected<TrashFault> refusal(const QByteArray& path, int error)
{
    return refusal(path, errorText(error), error);
}

/// Why the user cannot use this folder for a trash.
std::optional<QString> faultOf(const Descriptor& folder, bool isOnOtherDisk)
{
    const auto node = nodeOf(folder.get());
    if (!node) {
        return errorText(node.error());
    }
    if (node->owner != ::geteuid()) {
        return QStringLiteral("it belongs to another user");
    }
    if (isOnOtherDisk && (node->mode & (S_IWGRP | S_IWOTH)) != 0) {
        return QStringLiteral("other users can write into it");
    }
    return std::nullopt;
}

/// Opens one folder of a trash, and makes it before when it may.
std::expected<Descriptor, TrashFault> openPart(const Descriptor& parent, const QByteArray& name,
                                               const TrashPlace& place, WhenMissing missing)
{
    if (missing == WhenMissing::Make) {
        if (const auto made = TrashGate::makeIn(parent, name); !made) {
            return refusal(place.path(), made.error());
        }
    }
    auto folder = TrashGate::openIn(parent, name);
    if (!folder) {
        return refusal(place.path(), folder.error());
    }
    if (const auto fault = faultOf(*folder, !place.top.isEmpty())) {
        return refusal(place.path(), *fault);
    }
    return std::move(*folder);
}

/// Opens the folder that holds the trash. `.Trash` must be a real folder with
/// the sticky bit. Otherwise another user could change what is in it.
std::expected<Descriptor, TrashFault> openParent(const TrashPlace& place)
{
    const bool isShared = !place.top.isEmpty() && place.parent != place.top;
    auto folder = TrashGate::openPath(isShared ? place.top : place.parent);
    if (folder && isShared) {
        folder = TrashGate::openIn(*folder, kSharedTrash);
    }
    const auto node = folder ? nodeOf(folder->get()) : std::unexpected(folder.error());
    if (!node) {
        return refusal(place.path(), node.error());
    }
    if (isShared && (node->mode & S_ISVTX) == 0) {
        return refusal(place.path(), QStringLiteral("the shared folder has no sticky bit"));
    }
    return std::move(*folder);
}

/// Makes a folder with each folder above it that is missing.
std::expected<void, int> makePath(const QByteArray& path)
{
    auto nearest = nearestFolder(path);
    if (!nearest) {
        return std::unexpected(nearest.error());
    }
    for (const QByteArray& name : std::as_const(nearest->missing)) {
        if (const auto made = TrashGate::makeIn(nearest->folder, name); !made) {
            return made;
        }
        auto next = TrashGate::openIn(nearest->folder, name);
        if (!next) {
            return std::unexpected(next.error());
        }
        nearest->folder = std::move(*next);
    }
    return {};
}

/// Each place on these disks and in the home.
std::vector<TrashPlace> placesIn(const TrashEnvironment& environment, const std::vector<Disk>& disks)
{
    std::vector<TrashPlace> places;
    if (!environment.dataHome.isEmpty()) {
        places.push_back({environment.dataHome, kHomeTrash, {}});
    }
    for (const Disk& disk : disks) {
        for (TrashPlace& place : placesOf(disk.top)) {
            places.push_back(std::move(place));
        }
    }
    return places;
}

/// True when something has the name of the trash. A disk that the user may not enter,
/// such as /boot, counts as one with no trash.
bool isNameTaken(const TrashPlace& place)
{
    const bool isAtTop = place.top.isEmpty() || place.parent == place.top;
    const auto folder = TrashGate::openPath(isAtTop ? place.parent : place.top);
    const auto node = folder ? nodeAt(folder->get(), isAtTop ? place.name : QByteArray(kSharedTrash))
                             : std::unexpected(folder.error());
    return node || (node.error() != ENOENT && node.error() != ENOTDIR && node.error() != EACCES);
}

} // namespace

bool TrashFault::isNoTrash() const
{
    return error == 0 || error == ENOENT || error == ENOTDIR || error == ELOOP;
}

QByteArray TrashPlace::path() const
{
    return parent.endsWith('/') ? QByteArray(parent + name) : QByteArray(parent + '/' + name);
}

TrashEnvironment readTrashEnvironment()
{
    const QByteArray testRoot = TrashGate::testRoot();
    const QByteArray home = qgetenv("HOME");
    TrashGate::check(home);
    TrashEnvironment environment{qgetenv("XDG_DATA_HOME"), "/proc/self/mountinfo"};
    // The specification of the base folders ignores a relative path.
    if (!environment.dataHome.startsWith('/')) {
        environment.dataHome = home.startsWith('/') ? QByteArray(home + "/.local/share") : QByteArray();
    }
    while (environment.dataHome.size() > 1 && environment.dataHome.endsWith('/')) {
        environment.dataHome.chop(1);
    }
    TrashGate::check(environment.dataHome);
    if (!testRoot.isEmpty()) {
        environment.mounts = testRoot + "/mountinfo";
    }
    return environment;
}

std::expected<NearestFolder, int> nearestFolder(QByteArray path)
{
    NearestFolder nearest;
    for (;;) {
        auto folder = TrashGate::openPath(path);
        if (folder) {
            nearest.folder = std::move(*folder);
            return nearest;
        }
        const qsizetype slash = path.lastIndexOf('/');
        if (folder.error() != ENOENT || slash < 0 || path.size() < 2) {
            return std::unexpected(folder.error());
        }
        if (slash + 1 < path.size()) {
            nearest.missing.prepend(path.sliced(slash + 1));
        }
        path.truncate(qMax(qsizetype(1), slash));
    }
}

bool isOnHomeDisk(const TrashEnvironment& environment, const Node& folder)
{
    if (environment.dataHome.isEmpty()) {
        return false;
    }
    const auto nearest = nearestFolder(environment.dataHome);
    const auto node = nearest ? nodeOf(nearest->folder.get()) : std::unexpected(nearest.error());
    return node && node->id.deviceMajor == folder.id.deviceMajor && node->id.deviceMinor == folder.id.deviceMinor;
}

TrashResult openTrash(const TrashPlace& place, WhenMissing missing)
{
    const auto parent = openParent(place);
    if (!parent) {
        return std::unexpected(parent.error());
    }
    const auto trash = openPart(*parent, place.name, place, missing);
    if (!trash) {
        return std::unexpected(trash.error());
    }
    // An entry with no origin is an entry too.
    std::expected<Descriptor, TrashFault> info;
    const auto infoNode = missing == WhenMissing::Fail ? nodeAt(trash->get(), kInfoFolder) : std::unexpected(0);
    if (infoNode || infoNode.error() != ENOENT) {
        info = openPart(*trash, kInfoFolder, place, missing);
    }
    if (!info) {
        return std::unexpected(info.error());
    }
    auto files = openPart(*trash, kFilesFolder, place, missing);
    if (!files) {
        return std::unexpected(files.error());
    }
    return TrashFolder{place, std::move(*files), std::move(*info)};
}

TrashResult openHomeTrash(const TrashEnvironment& environment, WhenMissing missing)
{
    if (environment.dataHome.isEmpty()) {
        return std::unexpected(TrashFault{0, QStringLiteral("The user has no home folder for a trash")});
    }
    if (missing == WhenMissing::Make) {
        if (const auto made = makePath(environment.dataHome); !made) {
            return refusal(environment.dataHome, made.error());
        }
    }
    return openTrash({environment.dataHome, kHomeTrash, {}}, missing);
}

namespace {

/// The top of the disk that holds a folder.
std::expected<QByteArray, TrashFault> topOf(const TrashEnvironment& environment, const Node& folder)
{
    const std::vector<Disk> disks = readDisks(environment).value_or(std::vector<Disk>());
    const auto disk = std::ranges::find(disks, folder.mount, &Disk::mount);
    if (folder.mount == 0 || disk == disks.end()) {
        return std::unexpected(TrashFault{0, QStringLiteral("The disk of the folder can have no trash")});
    }
    // Another disk can be mounted over this one.
    const auto top = TrashGate::openPath(disk->top);
    const auto node = top ? nodeOf(top->get()) : std::unexpected(top.error());
    if (!node || node->mount != folder.mount) {
        return refusal(disk->top, QStringLiteral("its path leads to another disk"));
    }
    return disk->top;
}

bool canTakeEntries(const TrashPlace& place)
{
    const auto trash = openTrash(place, WhenMissing::Fail);
    if (trash || trash.error().error != ENOENT) {
        return trash.has_value();
    }
    // Nobody makes the shared folder of a disk.
    if (!place.top.isEmpty() && !openParent(place)) {
        return false;
    }
    const auto nearest = nearestFolder(place.path());
    return nearest && ::faccessat(nearest->folder.get(), ".", W_OK | X_OK, AT_EACCESS) == 0;
}

} // namespace

bool canTakeEntries(const Descriptor& folder, const TrashEnvironment& environment)
{
    const auto node = nodeOf(folder.get());
    if (!node) {
        return true; // the work tells it
    }
    if (isOnHomeDisk(environment, *node)) {
        return canTakeEntries({environment.dataHome, kHomeTrash, {}});
    }
    const auto top = topOf(environment, *node);
    return top && std::ranges::any_of(placesOf(*top), [](const TrashPlace& place) {
               return canTakeEntries(place);
           });
}

TrashResult openDiskTrash(const TrashEnvironment& environment, const Node& folder, WhenMissing missing)
{
    const auto top = topOf(environment, folder);
    if (!top) {
        return std::unexpected(top.error());
    }
    TrashResult trash;
    for (const TrashPlace& place : placesOf(*top)) {
        trash = openTrash(place, missing);
        if (trash) {
            break;
        }
    }
    return trash;
}

std::vector<TrashPlace> trashPlaces(const TrashEnvironment& environment)
{
    return placesIn(environment, readDisks(environment).value_or(std::vector<Disk>()));
}

AllTrash openEachTrash(const TrashEnvironment& environment)
{
    AllTrash all;
    std::vector<NodeId> known;
    const auto disks = readDisks(environment);
    all.isComplete = disks.has_value();
    for (TrashPlace& place : placesIn(environment, disks.value_or(std::vector<Disk>()))) {
        auto trash = openTrash(place, WhenMissing::Fail);
        if (!trash) {
            const TrashFault& fault = trash.error();
            // A disk that the user may not enter counts as one with no trash.
            if (!fault.isNoTrash() && (fault.error != EACCES || place.top.isEmpty())) {
                all.faults.push_back({std::move(place), std::move(trash.error())});
            } else if (fault.error != ENOENT && isNameTaken(place)) {
                all.isComplete = false;
            }
            continue;
        }
        const auto node = nodeOf(trash->files.get());
        if (!node) {
            all.isComplete = false;
        } else if (!std::ranges::contains(known, node->id)) {
            known.push_back(node->id);
            all.folders.push_back(std::move(*trash));
        }
    }
    return all;
}

} // namespace PhosphorServiceFiles
