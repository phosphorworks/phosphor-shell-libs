// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "knownids.h"

#include <QSet>

namespace PhosphorServiceFiles {

KnownIds knownIds(const QByteArrayList& names, const QStringList& ids)
{
    KnownIds known;
    if (names.size() != ids.size()) {
        return known;
    }
    QSet<QByteArray> refused;
    for (qsizetype i = 0; i < names.size(); ++i) {
        const auto id = nodeIdFromText(ids[i]);
        const auto earlier = known.constFind(names[i]);
        if (!id || (earlier != known.constEnd() && *earlier != *id)) {
            refused.insert(names[i]);
        } else {
            known.insert(names[i], *id);
        }
    }
    known.removeIf([&refused](const KnownIds::iterator& entry) {
        return refused.contains(entry.key());
    });
    return known;
}

std::optional<ActionProblem> checkId(const std::optional<KnownIds>& known, const QByteArray& name, const Node& now,
                                     const QString& what)
{
    if (!known) {
        return std::nullopt;
    }
    const auto id = known->constFind(name);
    if (id == known->constEnd()) {
        return ActionProblem{.error = FileActionError::ChangedSince,
                             .reason = what + QLatin1String(": its id is missing or cannot be read")};
    }
    return *id == now.id ? std::nullopt : std::optional(changedProblem(what));
}

} // namespace PhosphorServiceFiles
