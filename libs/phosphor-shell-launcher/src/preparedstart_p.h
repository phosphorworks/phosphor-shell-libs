// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorDesktopLaunch/LaunchPlan.h>
#include <PhosphorShellLauncher/PreparedStart.h>

#include <QString>

namespace PhosphorShellLauncher {

struct PreparedStart::Data
{
    PhosphorDesktopLaunch::LaunchContext context;
    PhosphorDesktopLaunch::LaunchPlan plan;
    /// Not empty for an app that the session bus starts. It has no plan.
    QString busName;
};

} // namespace PhosphorShellLauncher
