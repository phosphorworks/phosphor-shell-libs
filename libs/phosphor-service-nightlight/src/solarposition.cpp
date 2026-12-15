// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "solarposition.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace PhosphorServiceNightLight {

namespace {

constexpr double kRadiansPerDegree = std::numbers::pi / 180.0;

constexpr double radians(double degrees) noexcept
{
    return degrees * kRadiansPerDegree;
}

constexpr double degrees(double radians) noexcept
{
    return radians / kRadiansPerDegree;
}

// @p value reduced to [0, period).
double wrap(double value, double period) noexcept
{
    const double reduced = std::fmod(value, period);
    return reduced < 0.0 ? reduced + period : reduced;
}

} // namespace

SolarObserver makeSolarObserver(double latitude, double longitude) noexcept
{
    const double phi = radians(latitude);
    return {std::sin(phi), std::cos(phi), longitude};
}

double solarElevationSineAtUtcMsecs(const SolarObserver& observer, qint64 utcMsecs) noexcept
{
    // Days since J2000.0 (2000-01-01 12:00 TT, taken as UT).
    const double n = static_cast<double>(utcMsecs) / 86400000.0 - 10957.5;

    const double meanLongitude = wrap(280.460 + 0.9856474 * n, 360.0);
    const double meanAnomaly = radians(wrap(357.528 + 0.9856003 * n, 360.0));
    const double sinM = std::sin(meanAnomaly);
    const double cosM = std::cos(meanAnomaly);
    const double eclipticLongitude = radians(meanLongitude + 1.915 * sinM + 0.040 * sinM * cosM);
    const double obliquity = radians(23.439 - 0.0000004 * n);

    const double sinEcl = std::sin(eclipticLongitude);
    const double cosEcl = std::cos(eclipticLongitude);
    const double sinObl = std::sin(obliquity);
    const double cosObl = std::cos(obliquity);

    const double rightAscension = std::atan2(cosObl * sinEcl, cosEcl);
    const double sinDecl = sinObl * sinEcl;
    const double cosDecl = std::sqrt(std::max(0.0, 1.0 - sinDecl * sinDecl));

    const double siderealDegrees = wrap(280.46061837 + 360.98564736629 * n, 360.0);
    const double hourAngle = radians(siderealDegrees + observer.longitude) - rightAscension;

    const double sine = observer.sinPhi * sinDecl + observer.cosPhi * cosDecl * std::cos(hourAngle);
    return std::clamp(sine, -1.0, 1.0);
}

double solarElevationAtUtcMsecs(const SolarObserver& observer, qint64 utcMsecs) noexcept
{
    return degrees(std::asin(solarElevationSineAtUtcMsecs(observer, utcMsecs)));
}

double solarElevation(double latitude, double longitude, const QDateTime& when)
{
    return solarElevationAtUtcMsecs(makeSolarObserver(latitude, longitude), when.toMSecsSinceEpoch());
}

} // namespace PhosphorServiceNightLight
