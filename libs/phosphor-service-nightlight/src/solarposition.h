// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed): where the sun is, computed locally.

#include <QDateTime>
#include <QtGlobal>

namespace PhosphorServiceNightLight {

/// Precomputed trigonometric terms for one geographic location.
struct SolarObserver
{
    double sinPhi = 0.0;
    double cosPhi = 1.0;
    double longitude = 0.0;
};

/// Build a reusable `SolarObserver` for @p latitude and @p longitude (degrees, north and east positive).
[[nodiscard]] SolarObserver makeSolarObserver(double latitude, double longitude) noexcept;

/// Compute the sine of the sun's geometric elevation at @p utcMsecs (milliseconds since Unix epoch).
[[nodiscard]] double solarElevationSineAtUtcMsecs(const SolarObserver& observer, qint64 utcMsecs) noexcept;

/// Compute the sun's geometric elevation in degrees at @p utcMsecs (milliseconds since Unix epoch).
[[nodiscard]] double solarElevationAtUtcMsecs(const SolarObserver& observer, qint64 utcMsecs) noexcept;

/// The sun's elevation above the horizon, in degrees, seen from @p latitude /
/// @p longitude (degrees, north and east positive) at @p when. Geometric, no
/// refraction. Accurate to about 0.01° for dates within a few centuries of
/// 2000, which is far finer than a night light needs.
///
/// The low-precision solar coordinates of the Astronomical Almanac (as given
/// in its section C, "Low precision formulas for the Sun") and the Greenwich
/// mean sidereal time of the IAU 1982 expression, linearized.
[[nodiscard]] double solarElevation(double latitude, double longitude, const QDateTime& when);

} // namespace PhosphorServiceNightLight
