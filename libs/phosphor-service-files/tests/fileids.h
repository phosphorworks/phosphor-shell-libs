// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/NodeId.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QString>
#include <QStringList>

#include <fcntl.h>
#include <sys/stat.h>

/// The ids that `DesktopFolderModel` gives for the present files. A test with `FileCalls` uses
/// `FileCalls::idsIn()`, because the library sees another disk there.
namespace FileIds {

/// Empty when the entry is not there.
inline QString idAt(const QByteArray& path)
{
    struct statx info{};
    if (::statx(AT_FDCWD, path.constData(), AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS | STATX_BTIME, &info) != 0) {
        return {};
    }
    const bool hasBirth = (info.stx_mask & STATX_BTIME) != 0;
    return PhosphorServiceFiles::toText(
        {info.stx_dev_major, info.stx_dev_minor, info.stx_ino,
         hasBirth ? qint64(info.stx_btime.tv_sec) * 1'000'000'000 + info.stx_btime.tv_nsec : 0});
}

inline QStringList idsIn(const QByteArray& folder, const QByteArrayList& names)
{
    QStringList ids;
    for (const QByteArray& name : names) {
        ids.append(idAt(folder + '/' + name));
    }
    return ids;
}

} // namespace FileIds
