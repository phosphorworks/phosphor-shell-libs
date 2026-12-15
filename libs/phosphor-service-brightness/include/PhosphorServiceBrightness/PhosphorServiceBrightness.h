// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceBrightness.h
 * @brief Umbrella header for the PhosphorServiceBrightness library.
 *
 * PhosphorServiceBrightness exposes display and keyboard backlight brightness
 * as Qt/QML-friendly types for Phosphor-based desktop shells. The library has
 * no UI of its own. For internal panels and keyboard backlights the read path
 * is sysfs (`/sys/class/backlight` and the `*::kbd_backlight` entries under
 * `/sys/class/leds`) and the write path is logind's
 * `org.freedesktop.login1.Session.SetBrightness`, so no root or udev rules are
 * required. When built with libddcutil (PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL),
 * external monitors are additionally driven over DDC/CI: brightness is read and
 * written through VCP feature 0x10 over I2C on a dedicated worker thread, and
 * the monitors surface through the same `BrightnessHost` as `ExternalDisplay`
 * devices.
 *
 * Shells consume:
 *   - `BrightnessHost`: enumerates the brightness-controllable devices and
 *     exposes read-only access to `BrightnessStore`.
 *   - `BrightnessStore`: QObject-free generational slot map and hot/cold device
 *     tables.
 *   - `BrightnessDevice` + `BrightnessDeviceModel`: per-device state
 *     (brightness / maxBrightness / percentage / kind) and the set surface.
 * and render however they like.
 *
 * Built on the generic `PhosphorDBus::Client` async helper for the logind
 * call.
 */

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessDeviceModel.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>
#include <PhosphorServiceBrightness/QmlRegistration.h>
