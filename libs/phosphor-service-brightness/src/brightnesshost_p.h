// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

namespace PhosphorServiceBrightness {

class BrightnessHost;
class MonitorWorker;

/// Internal access to `BrightnessHost::Private` without widening public headers.
struct BrightnessHostInternal
{
    /// Take the external monitors from @p worker. The production constructor
    /// passes the shared worker, and a test passes one with a backend of its own.
    static void startMonitors(BrightnessHost* host, MonitorWorker* worker);
};

} // namespace PhosphorServiceBrightness
