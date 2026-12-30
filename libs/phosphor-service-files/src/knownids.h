// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "actionproblem.h"
#include "entrymove.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>

namespace PhosphorServiceFiles {

/// The files that the user saw at the names of a call. A name with no readable id is
/// not in it, and its entry is then refused.
using KnownIds = QHash<QByteArray, NodeId>;

/// `ids` has one text for each name. With another count, nothing tells which id is
/// of which name, so no name has one. The same is true for a name with two ids.
[[nodiscard]] KnownIds knownIds(const QByteArrayList& names, const QStringList& ids);

/// The problem when the entry `now` is not the file that the user saw. `what` is as in
/// `systemProblem()`. Only a call that takes no ids has no `known`.
[[nodiscard]] std::optional<ActionProblem> checkId(const std::optional<KnownIds>& known, const QByteArray& name,
                                                   const Node& now, const QString& what);

} // namespace PhosphorServiceFiles
