// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "layout.h"

#include <QByteArray>
#include <QHash>
#include <QPersistentModelIndex>
#include <QVariant>

#include <vector>

namespace PhosphorShellDesktop {

/// One picture of all monitors, which the models take.
struct ShownIcons
{
    struct Icon
    {
        QByteArray name;
        Placement place;
        QPersistentModelIndex source;
    };
    std::vector<Icon> icons;
    QHash<QByteArray, int> indexOf;
};

/// The exact bytes of a name. QML can give text too.
inline QByteArray nameFrom(const QVariant& value)
{
    return value.metaType() == QMetaType::fromType<QByteArray>() ? value.toByteArray() : value.toString().toUtf8();
}

} // namespace PhosphorShellDesktop
