// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNightLight/ColorTemperature.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace PhosphorServiceNightLight {

namespace {

// Second radiation constant h*c/k, in meter-kelvin (CODATA 2018 exact values).
constexpr double kSecondRadiationConstant = 6.62607015e-34 * 2.99792458e8 / 1.380649e-23;

// The display encoding the ramp factors are expressed in.
constexpr double kEncodingGamma = 2.2;

constexpr int kMinNm = 380;
constexpr int kMaxNm = 780;
constexpr std::size_t kSpectrumSamples = static_cast<std::size_t>(kMaxNm - kMinNm + 1);

// A piecewise Gaussian: sigma1 left of the mean, sigma2 right of it.
double lobe(double wavelength, double mean, double sigma1, double sigma2)
{
    const double t = (wavelength - mean) / (wavelength < mean ? sigma1 : sigma2);
    return std::exp(-0.5 * t * t);
}

struct Tristimulus
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// The CIE 1931 color matching functions, Wyman, Sloan and Shirley's
// multi-lobe fit (JCGT 2(2), 2013, equation 2).
Tristimulus matching(double nm)
{
    return {
        1.056 * lobe(nm, 599.8, 37.9, 31.0) + 0.362 * lobe(nm, 442.0, 16.0, 26.7) - 0.065 * lobe(nm, 501.1, 20.4, 26.2),
        0.821 * lobe(nm, 568.8, 46.9, 40.5) + 0.286 * lobe(nm, 530.9, 16.3, 31.1),
        1.217 * lobe(nm, 437.0, 11.8, 36.0) + 0.681 * lobe(nm, 459.0, 26.0, 13.8),
    };
}

// Precomputed SoA spectrum table over [380, 780] nm. Removes all wavelength-only
// std::exp and std::pow work from per-frame whitePoint() evaluation.
struct SpectrumTable
{
    std::array<double, kSpectrumSamples> c2OverLambda{};
    std::array<double, kSpectrumSamples> cmfXOverLambda5{};
    std::array<double, kSpectrumSamples> cmfYOverLambda5{};
    std::array<double, kSpectrumSamples> cmfZOverLambda5{};
    std::array<double, 3> invNeutralSrgb{};
};

// XYZ to linear sRGB, IEC 61966-2-1.
std::array<double, 3> linearSrgb(const Tristimulus& c) noexcept
{
    return {
        3.2406 * c.x - 1.5372 * c.y - 0.4986 * c.z,
        -0.9689 * c.x + 1.8758 * c.y + 0.0415 * c.z,
        0.0557 * c.x - 0.2040 * c.y + 1.0570 * c.z,
    };
}

Tristimulus blackBodyFromTable(const SpectrumTable& table, double kelvin) noexcept
{
    const double invKelvin = 1.0 / kelvin;
    double sumX = 0.0;
    double sumY = 0.0;
    double sumZ = 0.0;
    for (std::size_t i = 0; i < kSpectrumSamples; ++i) {
        const double invExp = 1.0 / std::expm1(table.c2OverLambda[i] * invKelvin);
        sumX += invExp * table.cmfXOverLambda5[i];
        sumY += invExp * table.cmfYOverLambda5[i];
        sumZ += invExp * table.cmfZOverLambda5[i];
    }
    return {sumX, sumY, sumZ};
}

const SpectrumTable& spectrumTable()
{
    static const SpectrumTable table = [] {
        SpectrumTable t;
        for (std::size_t i = 0; i < kSpectrumSamples; ++i) {
            const double nm = static_cast<double>(kMinNm + static_cast<int>(i));
            const double metres = nm * 1e-9;
            const double invM5 = 1.0 / std::pow(metres, 5);
            const Tristimulus cmf = matching(nm);
            t.c2OverLambda[i] = kSecondRadiationConstant / metres;
            t.cmfXOverLambda5[i] = cmf.x * invM5;
            t.cmfYOverLambda5[i] = cmf.y * invM5;
            t.cmfZOverLambda5[i] = cmf.z * invM5;
        }
        const auto neutral = linearSrgb(blackBodyFromTable(t, ColorTemperature::Neutral));
        t.invNeutralSrgb = {1.0 / neutral[0], 1.0 / neutral[1], 1.0 / neutral[2]};
        return t;
    }();
    return table;
}

} // namespace

WhitePoint whitePoint(int kelvin)
{
    kelvin = ColorTemperature::bound(kelvin);
    if (kelvin == ColorTemperature::Neutral) {
        return {};
    }
    const SpectrumTable& table = spectrumTable();
    const auto rgb = linearSrgb(blackBodyFromTable(table, kelvin));
    std::array<double, 3> relative;
    for (std::size_t i = 0; i < relative.size(); ++i) {
        // Below about 1900 K blue falls outside the sRGB gamut; it is dark, not negative.
        relative[i] = std::max(0.0, rgb[i] * table.invNeutralSrgb[i]);
    }
    const double peak = std::max({relative[0], relative[1], relative[2]});
    const double invPeak = 1.0 / peak;
    constexpr double invGamma = 1.0 / kEncodingGamma;
    return {
        std::pow(relative[0] * invPeak, invGamma),
        std::pow(relative[1] * invPeak, invGamma),
        std::pow(relative[2] * invPeak, invGamma),
    };
}

bool writeGammaTable(const WhitePoint& white, quint32 size, std::span<quint16> out) noexcept
{
    if (size < 2) {
        return false;
    }
    const std::size_t count = static_cast<std::size_t>(size);
    if (out.size() / 3 < count) {
        return false;
    }
    const double invMaxIndex = 65535.0 / static_cast<double>(size - 1);
    const std::array<double, 3> channels = {white.red, white.green, white.blue};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const double factor = std::isnan(channels[channel]) ? 0.0 : std::clamp(channels[channel], 0.0, 1.0);
        const double scale = invMaxIndex * factor;
        quint16* ramp = out.data() + channel * count;
        for (quint32 i = 0; i < size; ++i) {
            ramp[i] = static_cast<quint16>(static_cast<double>(i) * scale + 0.5);
        }
    }
    return true;
}

QByteArray gammaTable(const WhitePoint& white, quint32 size)
{
    if (size < 2) {
        return {};
    }
    constexpr std::size_t kMaxSize =
        static_cast<std::size_t>(std::numeric_limits<qsizetype>::max()) / (3 * sizeof(quint16));
    if (static_cast<std::size_t>(size) > kMaxSize) {
        return {};
    }
    const qsizetype byteCount = static_cast<qsizetype>(static_cast<std::size_t>(size) * 3 * sizeof(quint16));
    QByteArray table(byteCount, Qt::Uninitialized);
    auto* entries = reinterpret_cast<quint16*>(table.data());
    const std::size_t entryCount = static_cast<std::size_t>(table.size()) / sizeof(quint16);
    if (!writeGammaTable(white, size, std::span<quint16>(entries, entryCount))) {
        return {};
    }
    return table;
}

} // namespace PhosphorServiceNightLight
