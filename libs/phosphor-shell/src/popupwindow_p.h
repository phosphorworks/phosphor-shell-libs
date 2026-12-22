// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>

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

} // namespace PhosphorShell::detail
