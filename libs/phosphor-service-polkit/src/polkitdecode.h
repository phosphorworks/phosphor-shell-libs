// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) decode helpers shared between the agent and its unit
// test. They convert polkit-qt's request data into the plain Qt types the
// AuthRequest exposes. The test builds polkitdecode.cpp too, because the library
// does not export them.

#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>

#include <QStringList>
#include <QVariantMap>

namespace PhosphorServicePolkit::detail {

/// polkit `Details` (a string→string map) to a `QVariantMap`.
inline QVariantMap detailsToMap(const PolkitQt1::Details& details)
{
    QVariantMap map;
    const QStringList keys = details.keys();
    for (const QString& key : keys)
        map.insert(key, details.lookup(key));
    return map;
}

/// The identities the user may authenticate as, as display strings (e.g.
/// `unix-user:alice`).
QStringList identityNames(const PolkitQt1::Identity::List& identities);

} // namespace PhosphorServicePolkit::detail
