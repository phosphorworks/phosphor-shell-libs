// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Before the headers of Qt: a header of GIO has a member `signals`, which is a
// keyword of Qt.
#include <polkit/polkit.h>

#include "polkitdecode.h"

#include <memory>

namespace PhosphorServicePolkit::detail {

QStringList identityNames(const PolkitQt1::Identity::List& identities)
{
    QStringList names;
    names.reserve(identities.size());
    for (const PolkitQt1::Identity& identity : identities) {
        // Identity::toString() of polkit-qt never frees this text.
        const std::unique_ptr<char, void (*)(gpointer)> name(polkit_identity_to_string(identity.identity()),
                                                             [](gpointer text) {
                                                                 g_free(text);
                                                             });
        names << QString::fromUtf8(name.get());
    }
    return names;
}

} // namespace PhosphorServicePolkit::detail
