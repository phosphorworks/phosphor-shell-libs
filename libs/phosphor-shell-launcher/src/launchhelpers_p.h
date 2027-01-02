// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// The start of an app, for the providers. Not installed, not exported.

#include <PhosphorDesktopLaunch/LaunchPlan.h>
#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/DesktopEntry.h>
#include <PhosphorShellLauncher/PreparedStart.h>

#include <expected>

namespace PhosphorShellLauncher::Private {

/// The environment and the folder of this program.
[[nodiscard]] PhosphorDesktopLaunch::LaunchContext launchContext(const LaunchOptions& options);

/// What would start for the `Exec` of the entry. It starts nothing.
[[nodiscard]] std::expected<PhosphorDesktopLaunch::LaunchPlan, StartFailure>
planFor(const DesktopEntry& entry, const PhosphorDesktopLaunch::LaunchContext& context);

} // namespace PhosphorShellLauncher::Private
