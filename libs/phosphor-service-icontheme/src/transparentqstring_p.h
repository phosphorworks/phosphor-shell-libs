// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QHashFunctions>
#include <QString>
#include <QStringView>

#include <cstddef>

namespace PhosphorServiceIconTheme::detail {

struct TransparentQStringHash
{
    using is_transparent = void;

    std::size_t operator()(QStringView sv) const noexcept
    {
        return static_cast<std::size_t>(qHash(sv));
    }

    std::size_t operator()(const QString& s) const noexcept
    {
        return static_cast<std::size_t>(qHash(QStringView(s)));
    }
};

struct TransparentQStringEqual
{
    using is_transparent = void;

    bool operator()(QStringView a, QStringView b) const noexcept
    {
        return a == b;
    }

    bool operator()(const QString& a, QStringView b) const noexcept
    {
        return QStringView(a) == b;
    }

    bool operator()(QStringView a, const QString& b) const noexcept
    {
        return a == QStringView(b);
    }

    bool operator()(const QString& a, const QString& b) const noexcept
    {
        return a == b;
    }
};

} // namespace PhosphorServiceIconTheme::detail
