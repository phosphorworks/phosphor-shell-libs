// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>
#include <QString>

#include <expected>
#include <optional>

namespace PhosphorServiceFiles {

// What each action checks first: its folder, and the names of its entries.

/// How many numbers a new name tries.
inline constexpr int kMaxNumber = 10000;

[[nodiscard]] ActionProblem nameProblem(FileNameError error, const QByteArray& name);

/// The name of an entry can have bytes that are not UTF-8, but a path would
/// lead out of the folder.
[[nodiscard]] std::expected<void, ActionProblem> checkEntryName(const QByteArray& name);

/// Opens the folder of the actions. The home folder is a problem.
[[nodiscard]] std::expected<Descriptor, ActionProblem> openActionFolder(const QString& path, const QString& home);

/// Opens a folder that the user selected as a target, by the exact bytes of its
/// absolute path. It can be the home folder.
[[nodiscard]] std::expected<Descriptor, ActionProblem> openTargetFolder(const QByteArray& path);

/// A folder of autofs, which mounts a disk when somebody uses it. When the disk is mounted, its top is another folder.
[[nodiscard]] bool isAutomount(const Descriptor& folder);

/// An open entry of a folder, and what it was then. A link is not followed.
struct HeldIcon
{
    Descriptor entry;
    Node node;
};
/// Opens the entry `name` of the open folder `own` when it still has this id. It mounts no disk that is mounted only on
/// demand. The problem is `ChangedSince` when the entry is another one or when there is no id, and `SourceMissing` when
/// it is gone.
[[nodiscard]] std::expected<HeldIcon, ActionProblem> openEntryIn(const Descriptor& own, const QByteArray& name,
                                                                 const std::optional<NodeId>& id);

/// An open folder and its path, which has no link in it.
struct HeldFolder
{
    Descriptor folder;
    QByteArray path;
};
/// Opens a folder icon: the entry `name` of the open folder `own`, which is a folder or a link to one. `id` is that
/// of the entry itself, as the user saw it. It opens each part once, so a change after that has no effect on what is
/// open. The problem is `ChangedSince` when the entry is another one or when there is no id.
[[nodiscard]] std::expected<HeldFolder, ActionProblem> openFolderIn(const Descriptor& own, const QByteArray& name,
                                                                    const std::optional<NodeId>& id);

} // namespace PhosphorServiceFiles
