// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QtCore/qnamespace.h>

#include <algorithm>
#include <cstdint>

namespace PhosphorShell::detail {

/// Target xdg_wm_base binding version (v7 in wayland-protocols 1.46+ / 1.50).
inline constexpr int kMaxXdgWmBaseVersion = 7;

/// Clamp the requested xdg_wm_base version to Qt's bundled interface version.
/// Older Qt builds bind cleanly without a version-cap warning. Newer Qt builds
/// bind up to v7 automatically.
constexpr int negotiatedXdgWmBaseVersion(int interfaceVersion) noexcept
{
    return interfaceVersion > 0 ? std::min(kMaxXdgWmBaseVersion, interfaceVersion) : kMaxXdgWmBaseVersion;
}

/// The value of xdg_positioner.anchor and xdg_positioner.gravity for a side or a corner. Both enums have the same
/// values.
constexpr std::uint32_t xdgSide(Qt::Edges edges) noexcept
{
    const bool top = edges.testFlag(Qt::TopEdge);
    const bool bottom = edges.testFlag(Qt::BottomEdge);
    if (edges.testFlag(Qt::LeftEdge)) {
        return top ? 5 : bottom ? 6 : 3;
    }
    if (edges.testFlag(Qt::RightEdge)) {
        return top ? 7 : bottom ? 8 : 4;
    }
    return top ? 1 : bottom ? 2 : 0;
}

} // namespace PhosphorShell::detail
