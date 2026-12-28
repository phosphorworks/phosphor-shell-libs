// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "desktopfile.h"

#include <QByteArray>
#include <QHashFunctions>

namespace PhosphorServiceFiles {

/// What tells that a `.desktop` file is a link to an installed app: its name
/// with no language, and what starts. An update of the app often changes other
/// keys, such as a translation, and a copy from before it still counts.
struct AppKey
{
    QByteArray name;
    QByteArray exec;
    QByteArray path;
    bool isInTerminal = false;

    [[nodiscard]] bool operator==(const AppKey&) const = default;
    [[nodiscard]] friend size_t qHash(const AppKey& key, size_t seed = 0)
    {
        return qHashMulti(seed, key.name, key.exec, key.path, key.isInTerminal);
    }
};

[[nodiscard]] inline AppKey keyOf(const AppFile& file)
{
    return {.name = file.plainName, .exec = file.exec, .path = file.path, .isInTerminal = file.isInTerminal};
}

} // namespace PhosphorServiceFiles
