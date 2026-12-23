// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "monitorbackend.h"

#include <QString>

namespace PhosphorServiceBrightness {

/// The connected outputs under @p drmDir (`/sys/class/drm`) with their EDID, and
/// the I2C devices in @p devDir (`/dev`) that this process can open. This reads
/// only cached kernel state and starts no I2C transfer.
[[nodiscard]] MonitorOutputs readMonitorOutputs(const QString& drmDir, const QString& devDir);

/// True when @p devDir has I2C devices for monitors and this process can open
/// none of them. @p i2cDir (`/sys/bus/i2c/devices`) tells which devices belong to
/// a graphics card. When none does, each device counts.
[[nodiscard]] bool monitorBusesDenied(const QString& i2cDir, const QString& devDir);

} // namespace PhosphorServiceBrightness
