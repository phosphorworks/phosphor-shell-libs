// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// The start of an app, for the providers. Not installed, not exported.

#include <PhosphorDesktopLaunch/LaunchPlan.h>
#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/DesktopEntry.h>

#include <QString>

#include <expected>

namespace PhosphorShellLauncher::Private {

/// The environment and the folder of this program.
[[nodiscard]] PhosphorDesktopLaunch::LaunchContext launchContext(const LaunchOptions& options);

/// What would start for the `Exec` of the entry. It starts nothing.
[[nodiscard]] std::expected<PhosphorDesktopLaunch::LaunchPlan, QString>
planFor(const DesktopEntry& entry, const PhosphorDesktopLaunch::LaunchContext& context);

/// The D-Bus name of an app, which is the name of its file. Empty when it is no
/// valid name.
[[nodiscard]] QString busNameOf(const QString& filePath);

/// Asks the app on the session bus to show itself. The bus starts it when it
/// does not run.
[[nodiscard]] std::expected<void, QString> activateOverBus(const DesktopEntry& entry, const QString& activationToken);

} // namespace PhosphorShellLauncher::Private
