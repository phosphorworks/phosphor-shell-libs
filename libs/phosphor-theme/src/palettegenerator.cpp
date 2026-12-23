// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/WallpaperScheme.h>

#include "themecore.h"

#include <QFileInfo>
#include <QImageReader>
#include <QLatin1String>
#include <QMetaObject>
#include <QPointer>
#include <QSize>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <numbers>
#include <span>
#include <utility>

namespace PhosphorTheme {

struct PaletteGenerator::SharedState
{
    std::mutex mutex;
    PaletteGenerator* owner = nullptr;
    std::atomic<std::uint64_t> activeGeneration{0};
};

namespace {

constexpr int kMaxSampleEdge = 128;
constexpr qint64 kMaxImageBytes = 64LL * 1024 * 1024;
constexpr qint64 kMaxImagePixels = 16384LL * 16384;

// Wu 5-bit per channel 3D moments cube (0..32 inclusive on each axis).
constexpr int kWuBits = 5;
constexpr int kWuSide = (1 << kWuBits) + 1; // 33
constexpr int kWuCubeSize = kWuSide * kWuSide * kWuSide; // 35,937
constexpr int kMaxClusters = 64;

// OKLab chroma thresholds matching WallpaperScheme's neutral detection.
constexpr float kNeutralMeanChroma = 0.015f;
constexpr float kNeutralPeakChroma = 0.035f;
constexpr double kSeedNeutralChroma = 0.015;

// Fallback brand blue (#3B82F6) for closest-to-fallback scoring.
constexpr uint32_t kFallbackSeedRgb = 0xFF3B82F6u;

enum class CutAxis : uint8_t {
    Red = 0,
    Green = 1,
    Blue = 2,
};

struct WuBox
{
    int r0 = 0;
    int r1 = 0;
    int g0 = 0;
    int g1 = 0;
    int b0 = 0;
    int b1 = 0;
};

// Single contiguous preallocated scratchpad for Wu quantization + SoA OKLCH
// candidate scoring. Allocated once per extraction run with zero per-pixel
// heap allocations and zero node-based containers.
struct WuWorkspace
{
    std::array<uint32_t, kWuCubeSize> wt{};
    std::array<uint32_t, kWuCubeSize> mr{};
    std::array<uint32_t, kWuCubeSize> mg{};
    std::array<uint32_t, kWuCubeSize> mb{};
    std::array<uint64_t, kWuCubeSize> m2{};

    std::array<WuBox, kMaxClusters> boxes{};
    std::array<double, kMaxClusters> variance{};

    // Flat Structure-of-Arrays (SoA) for quantized cluster candidates.
    std::array<float, kMaxClusters> L{};
    std::array<float, kMaxClusters> a{};
    std::array<float, kMaxClusters> b{};
    std::array<float, kMaxClusters> chroma{};
    std::array<float, kMaxClusters> hue{}; // degrees [0, 360)
    std::array<float, kMaxClusters> weight{};
    std::array<uint8_t, kMaxClusters> r8{};
    std::array<uint8_t, kMaxClusters> g8{};
    std::array<uint8_t, kMaxClusters> b8{};
    int candidateCount = 0;

    std::array<float, 360> hueBuckets{};
};

constexpr int wuIndex(int r, int g, int b) noexcept
{
    return (r * kWuSide + g) * kWuSide + b;
}

const std::array<double, 256>& srgbToLinearLut() noexcept
{
    static const std::array<double, 256> kLut = [] {
        std::array<double, 256> table{};
        for (int i = 0; i < 256; ++i) {
            const double v = static_cast<double>(static_cast<float>(i) / 255.0f);
            table[static_cast<std::size_t>(i)] = ThemeCore::srgbChannelLinear(v);
        }
        return table;
    }();
    return kLut;
}

inline double linearToSrgb(double v) noexcept
{
    if (v <= 0.0) {
        return 0.0;
    }
    if (v >= 1.0) {
        return 1.0;
    }
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

struct Oklab
{
    double L = 0.0;
    double a = 0.0;
    double b = 0.0;
};

struct Oklch
{
    double L = 0.0;
    double C = 0.0;
    double hRad = 0.0;
};

inline Oklab linearRgbToOklab(double r, double g, double b) noexcept
{
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {
        0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s,
    };
}

inline Oklab colorToOklab(const QColor& c) noexcept
{
    const auto& lut = srgbToLinearLut();
    return linearRgbToOklab(lut[static_cast<std::size_t>(std::clamp(c.red(), 0, 255))],
                            lut[static_cast<std::size_t>(std::clamp(c.green(), 0, 255))],
                            lut[static_cast<std::size_t>(std::clamp(c.blue(), 0, 255))]);
}

inline Oklch oklabToOklch(const Oklab& lab) noexcept
{
    return {lab.L, std::hypot(lab.a, lab.b), std::atan2(lab.b, lab.a)};
}

struct LinearRgb
{
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

inline LinearRgb oklabToLinearRgb(double L, double a, double b) noexcept
{
    const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
    const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
    const double s_ = L - 0.0894841775 * a - 1.2914855480 * b;
    const double l = l_ * l_ * l_;
    const double m = m_ * m_ * m_;
    const double s = s_ * s_ * s_;
    return {
        +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
        -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
        -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
    };
}

inline bool inLinearGamut(const LinearRgb& rgb) noexcept
{
    constexpr double kEps = 1e-6;
    return rgb.r >= -kEps && rgb.r <= 1.0 + kEps && rgb.g >= -kEps && rgb.g <= 1.0 + kEps && rgb.b >= -kEps
        && rgb.b <= 1.0 + kEps;
}

inline QColor linearRgbToQColor(const LinearRgb& rgb) noexcept
{
    const auto toByte = [](double lin) noexcept {
        return static_cast<int>(std::clamp(std::lround(linearToSrgb(lin) * 255.0), 0L, 255L));
    };
    return QColor(toByte(rgb.r), toByte(rgb.g), toByte(rgb.b));
}

// Maps OKLCH to the nearest in-gamut 8-bit sRGB color by bisecting chroma at
// fixed perceptual lightness L and hue H.
QColor oklchToQColor(double L, double C, double hRad) noexcept
{
    const double clampedL = std::clamp(L, 0.0, 1.0);
    if (clampedL <= 0.0) {
        return QColor(0, 0, 0);
    }
    if (clampedL >= 1.0) {
        return QColor(255, 255, 255);
    }
    const double clampedC = std::max(0.0, C);
    if (clampedC < 1e-6) {
        return linearRgbToQColor(oklabToLinearRgb(clampedL, 0.0, 0.0));
    }

    const double cosH = std::cos(hRad);
    const double sinH = std::sin(hRad);
    const LinearRgb direct = oklabToLinearRgb(clampedL, clampedC * cosH, clampedC * sinH);
    if (inLinearGamut(direct)) {
        return linearRgbToQColor(direct);
    }

    double lo = 0.0;
    double hi = clampedC;
    for (int i = 0; i < 20; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (inLinearGamut(oklabToLinearRgb(clampedL, mid * cosH, mid * sinH))) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return linearRgbToQColor(oklabToLinearRgb(clampedL, lo * cosH, lo * sinH));
}

inline double degToRad(double deg) noexcept
{
    return deg * (std::numbers::pi / 180.0);
}

inline double wrapHueRad(double hRad) noexcept
{
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    double r = std::fmod(hRad, kTwoPi);
    if (r < 0.0) {
        r += kTwoPi;
    }
    return r;
}

inline double harmonizeHueRad(double semanticDeg, double seedRad, bool achromatic, double maxShiftDeg = 12.0) noexcept
{
    const double baseRad = degToRad(semanticDeg);
    if (achromatic) {
        return baseRad;
    }
    double diff = std::fmod(seedRad - baseRad + std::numbers::pi, 2.0 * std::numbers::pi);
    if (diff < 0.0) {
        diff += 2.0 * std::numbers::pi;
    }
    diff -= std::numbers::pi;
    const double shift = std::clamp(diff * 0.18, -degToRad(maxShiftDeg), degToRad(maxShiftDeg));
    return wrapHueRad(baseRad + shift);
}

inline double wcagLuminance8(const QColor& c) noexcept
{
    const auto& lut = srgbToLinearLut();
    const double r = lut[static_cast<std::size_t>(std::clamp(c.red(), 0, 255))];
    const double g = lut[static_cast<std::size_t>(std::clamp(c.green(), 0, 255))];
    const double b = lut[static_cast<std::size_t>(std::clamp(c.blue(), 0, 255))];
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

bool passesAllGrounds(const QColor& candidate, std::span<const double> groundLums, double minRatio) noexcept
{
    const double lc = wcagLuminance8(candidate);
    for (const double lg : groundLums) {
        const double ratio = (std::max(lc, lg) + 0.05) / (std::min(lc, lg) + 0.05);
        if (ratio < minRatio) {
            return false;
        }
    }
    return true;
}

// Adjusts OKLCH lightness (verifying after 8-bit sRGB rounding!) so the
// resulting color achieves at least `minRatio` WCAG contrast against every
// ground luminance in `groundLums`.
QColor ensureContrastOnGrounds(double targetL, double targetC, double hRad, std::span<const double> groundLums,
                               double minRatio, bool preferLighter) noexcept
{
    const QColor initial = oklchToQColor(targetL, targetC, hRad);
    if (passesAllGrounds(initial, groundLums, minRatio)) {
        return initial;
    }

    const auto searchDirection = [&](double endL) noexcept -> std::pair<bool, QColor> {
        const QColor extreme = oklchToQColor(endL, 0.0, hRad);
        if (!passesAllGrounds(extreme, groundLums, minRatio)) {
            return {false, extreme};
        }
        double lo = 0.0;
        double hi = 1.0;
        QColor best = extreme;
        for (int i = 0; i < 22; ++i) {
            const double mid = 0.5 * (lo + hi);
            const double candidateL = targetL + (endL - targetL) * mid;
            const QColor cand = oklchToQColor(candidateL, targetC, hRad);
            if (passesAllGrounds(cand, groundLums, minRatio)) {
                best = cand;
                hi = mid;
            } else {
                lo = mid;
            }
        }
        return {true, best};
    };

    const double primaryEnd = preferLighter ? 1.0 : 0.0;
    const double secondaryEnd = preferLighter ? 0.0 : 1.0;
    if (const auto [ok, color] = searchDirection(primaryEnd); ok) {
        return color;
    }
    if (const auto [ok, color] = searchDirection(secondaryEnd); ok) {
        return color;
    }
    // Unreachable for valid backgrounds and minRatio <= 4.5, but pick the
    // extreme with higher minimum contrast as a hard safety net.
    const QColor white(255, 255, 255);
    const QColor black(0, 0, 0);
    double minW = 21.0;
    double minB = 21.0;
    for (const double lg : groundLums) {
        minW = std::min(minW, (1.0 + 0.05) / (lg + 0.05));
        minB = std::min(minB, (lg + 0.05) / 0.05);
    }
    return minW >= minB ? white : black;
}

QColor ensureContrastOnSingle(double targetL, double targetC, double hRad, const QColor& ground, double minRatio,
                              bool preferLighter) noexcept
{
    const std::array<double, 1> lums{wcagLuminance8(ground)};
    return ensureContrastOnGrounds(targetL, targetC, hRad, lums, minRatio, preferLighter);
}

// ---------------------------------------------------------------------------
// Wu 3D Color Quantizer (flat contiguous arrays, zero per-pixel allocations)
// ---------------------------------------------------------------------------

template<typename T>
inline int64_t wuVol(const WuBox& b, const std::array<T, kWuCubeSize>& m) noexcept
{
    return static_cast<int64_t>(m[wuIndex(b.r1, b.g1, b.b1)]) - static_cast<int64_t>(m[wuIndex(b.r1, b.g1, b.b0)])
        - static_cast<int64_t>(m[wuIndex(b.r1, b.g0, b.b1)]) + static_cast<int64_t>(m[wuIndex(b.r1, b.g0, b.b0)])
        - static_cast<int64_t>(m[wuIndex(b.r0, b.g1, b.b1)]) + static_cast<int64_t>(m[wuIndex(b.r0, b.g1, b.b0)])
        + static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b1)]) - static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b0)]);
}

template<typename T>
inline int64_t wuBottom(const WuBox& b, CutAxis dir, const std::array<T, kWuCubeSize>& m) noexcept
{
    switch (dir) {
    case CutAxis::Red:
        return -static_cast<int64_t>(m[wuIndex(b.r0, b.g1, b.b1)]) + static_cast<int64_t>(m[wuIndex(b.r0, b.g1, b.b0)])
            + static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b1)]) - static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b0)]);
    case CutAxis::Green:
        return -static_cast<int64_t>(m[wuIndex(b.r1, b.g0, b.b1)]) + static_cast<int64_t>(m[wuIndex(b.r1, b.g0, b.b0)])
            + static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b1)]) - static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b0)]);
    case CutAxis::Blue:
        return -static_cast<int64_t>(m[wuIndex(b.r1, b.g1, b.b0)]) + static_cast<int64_t>(m[wuIndex(b.r1, b.g0, b.b0)])
            + static_cast<int64_t>(m[wuIndex(b.r0, b.g1, b.b0)]) - static_cast<int64_t>(m[wuIndex(b.r0, b.g0, b.b0)]);
    }
    return 0;
}

template<typename T>
inline int64_t wuTop(const WuBox& b, CutAxis dir, int pos, const std::array<T, kWuCubeSize>& m) noexcept
{
    switch (dir) {
    case CutAxis::Red:
        return static_cast<int64_t>(m[wuIndex(pos, b.g1, b.b1)]) - static_cast<int64_t>(m[wuIndex(pos, b.g1, b.b0)])
            - static_cast<int64_t>(m[wuIndex(pos, b.g0, b.b1)]) + static_cast<int64_t>(m[wuIndex(pos, b.g0, b.b0)]);
    case CutAxis::Green:
        return static_cast<int64_t>(m[wuIndex(b.r1, pos, b.b1)]) - static_cast<int64_t>(m[wuIndex(b.r1, pos, b.b0)])
            - static_cast<int64_t>(m[wuIndex(b.r0, pos, b.b1)]) + static_cast<int64_t>(m[wuIndex(b.r0, pos, b.b0)]);
    case CutAxis::Blue:
        return static_cast<int64_t>(m[wuIndex(b.r1, b.g1, pos)]) - static_cast<int64_t>(m[wuIndex(b.r1, b.g0, pos)])
            - static_cast<int64_t>(m[wuIndex(b.r0, b.g1, pos)]) + static_cast<int64_t>(m[wuIndex(b.r0, b.g0, pos)]);
    }
    return 0;
}

double wuVariance(const WuWorkspace& ws, const WuBox& b) noexcept
{
    const int64_t w = wuVol(b, ws.wt);
    if (w <= 0) {
        return 0.0;
    }
    const double dr = static_cast<double>(wuVol(b, ws.mr));
    const double dg = static_cast<double>(wuVol(b, ws.mg));
    const double db = static_cast<double>(wuVol(b, ws.mb));
    const double xx = static_cast<double>(wuVol(b, ws.m2));
    return std::max(0.0, xx - (dr * dr + dg * dg + db * db) / static_cast<double>(w));
}

double wuMaximize(const WuWorkspace& ws, const WuBox& b, CutAxis dir, int first, int last, int& cutPos, int64_t wholeR,
                  int64_t wholeG, int64_t wholeB, int64_t wholeW) noexcept
{
    const int64_t baseR = wuBottom(b, dir, ws.mr);
    const int64_t baseG = wuBottom(b, dir, ws.mg);
    const int64_t baseB = wuBottom(b, dir, ws.mb);
    const int64_t baseW = wuBottom(b, dir, ws.wt);

    double maxGain = 0.0;
    cutPos = -1;
    for (int i = first; i < last; ++i) {
        const int64_t halfW = baseW + wuTop(b, dir, i, ws.wt);
        const int64_t remW = wholeW - halfW;
        if (halfW <= 0 || remW <= 0) {
            continue;
        }
        const int64_t halfR = baseR + wuTop(b, dir, i, ws.mr);
        const int64_t halfG = baseG + wuTop(b, dir, i, ws.mg);
        const int64_t halfB = baseB + wuTop(b, dir, i, ws.mb);

        const double hr = static_cast<double>(halfR);
        const double hg = static_cast<double>(halfG);
        const double hb = static_cast<double>(halfB);
        const double rr = static_cast<double>(wholeR - halfR);
        const double rg = static_cast<double>(wholeG - halfG);
        const double rb = static_cast<double>(wholeB - halfB);

        const double gain = (hr * hr + hg * hg + hb * hb) / static_cast<double>(halfW)
            + (rr * rr + rg * rg + rb * rb) / static_cast<double>(remW);
        if (gain > maxGain) {
            maxGain = gain;
            cutPos = i;
        }
    }
    return maxGain;
}

bool wuCut(const WuWorkspace& ws, WuBox& first, WuBox& second) noexcept
{
    const int64_t wholeR = wuVol(first, ws.mr);
    const int64_t wholeG = wuVol(first, ws.mg);
    const int64_t wholeB = wuVol(first, ws.mb);
    const int64_t wholeW = wuVol(first, ws.wt);

    int cutR = -1;
    int cutG = -1;
    int cutB = -1;
    const double maxR =
        wuMaximize(ws, first, CutAxis::Red, first.r0 + 1, first.r1, cutR, wholeR, wholeG, wholeB, wholeW);
    const double maxG =
        wuMaximize(ws, first, CutAxis::Green, first.g0 + 1, first.g1, cutG, wholeR, wholeG, wholeB, wholeW);
    const double maxB =
        wuMaximize(ws, first, CutAxis::Blue, first.b0 + 1, first.b1, cutB, wholeR, wholeG, wholeB, wholeW);

    CutAxis axis = CutAxis::Red;
    if (maxR >= maxG && maxR >= maxB) {
        if (cutR < 0) {
            return false;
        }
        axis = CutAxis::Red;
    } else if (maxG >= maxR && maxG >= maxB) {
        if (cutG < 0) {
            return false;
        }
        axis = CutAxis::Green;
    } else {
        if (cutB < 0) {
            return false;
        }
        axis = CutAxis::Blue;
    }

    second = first;
    switch (axis) {
    case CutAxis::Red:
        second.r0 = first.r1 = cutR;
        break;
    case CutAxis::Green:
        second.g0 = first.g1 = cutG;
        break;
    case CutAxis::Blue:
        second.b0 = first.b1 = cutB;
        break;
    }
    return true;
}

QSize clampedSampleSize(const QSize& size) noexcept
{
    QSize scaled = size.scaled(kMaxSampleEdge, kMaxSampleEdge, Qt::KeepAspectRatio);
    scaled.setWidth(std::max(1, scaled.width()));
    scaled.setHeight(std::max(1, scaled.height()));
    return scaled;
}

// Prepares an RGBA8888 image bounded to <= kMaxSampleEdge on its longest edge.
QImage prepareSampleImage(const QImage& input)
{
    if (input.isNull() || input.width() <= 0 || input.height() <= 0) {
        return {};
    }
    QImage working = input;
    if (working.width() > kMaxSampleEdge || working.height() > kMaxSampleEdge) {
        working = working.scaled(clampedSampleSize(working.size()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    if (working.format() != QImage::Format_RGBA8888) {
        working = working.convertToFormat(QImage::Format_RGBA8888);
    }
    return working;
}

uint32_t populateHistogramAndMoments(WuWorkspace& ws, const QImage& rgbaImage) noexcept
{
    const int width = rgbaImage.width();
    const int height = rgbaImage.height();
    uint32_t totalOpaque = 0;

    for (int y = 0; y < height; ++y) {
        const uint8_t* const row = rgbaImage.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            const std::size_t off = static_cast<std::size_t>(x) * 4u;
            const uint8_t a = row[off + 3u];
            if (a < 128u) {
                continue;
            }
            const uint32_t r = row[off + 0u];
            const uint32_t g = row[off + 1u];
            const uint32_t b = row[off + 2u];
            const int ir = static_cast<int>(r >> (8 - kWuBits)) + 1;
            const int ig = static_cast<int>(g >> (8 - kWuBits)) + 1;
            const int ib = static_cast<int>(b >> (8 - kWuBits)) + 1;
            const int cell = wuIndex(ir, ig, ib);
            ws.wt[static_cast<std::size_t>(cell)] += 1u;
            ws.mr[static_cast<std::size_t>(cell)] += r;
            ws.mg[static_cast<std::size_t>(cell)] += g;
            ws.mb[static_cast<std::size_t>(cell)] += b;
            ws.m2[static_cast<std::size_t>(cell)] += static_cast<uint64_t>(r * r + g * g + b * b);
            ++totalOpaque;
        }
    }

    if (totalOpaque == 0u) {
        return 0u;
    }

    // Build 3D integral moments in-place.
    for (int r = 1; r < kWuSide; ++r) {
        std::array<uint32_t, kWuSide> areaWt{};
        std::array<uint32_t, kWuSide> areaR{};
        std::array<uint32_t, kWuSide> areaG{};
        std::array<uint32_t, kWuSide> areaB{};
        std::array<uint64_t, kWuSide> area2{};
        for (int g = 1; g < kWuSide; ++g) {
            uint32_t lineWt = 0;
            uint32_t lineR = 0;
            uint32_t lineG = 0;
            uint32_t lineB = 0;
            uint64_t line2 = 0;
            for (int b = 1; b < kWuSide; ++b) {
                const auto cur = static_cast<std::size_t>(wuIndex(r, g, b));
                lineWt += ws.wt[cur];
                lineR += ws.mr[cur];
                lineG += ws.mg[cur];
                lineB += ws.mb[cur];
                line2 += ws.m2[cur];

                const auto bi = static_cast<std::size_t>(b);
                areaWt[bi] += lineWt;
                areaR[bi] += lineR;
                areaG[bi] += lineG;
                areaB[bi] += lineB;
                area2[bi] += line2;

                const auto prev = static_cast<std::size_t>(wuIndex(r - 1, g, b));
                ws.wt[cur] = ws.wt[prev] + areaWt[bi];
                ws.mr[cur] = ws.mr[prev] + areaR[bi];
                ws.mg[cur] = ws.mg[prev] + areaG[bi];
                ws.mb[cur] = ws.mb[prev] + areaB[bi];
                ws.m2[cur] = ws.m2[prev] + area2[bi];
            }
        }
    }

    return totalOpaque;
}

void buildCandidatesSoA(WuWorkspace& ws, uint32_t totalOpaque) noexcept
{
    ws.boxes[0] = {0, kWuSide - 1, 0, kWuSide - 1, 0, kWuSide - 1};
    ws.variance[0] = wuVariance(ws, ws.boxes[0]);
    int boxCount = 1;
    int nextIdx = 0;

    while (boxCount < kMaxClusters) {
        if (wuCut(ws, ws.boxes[static_cast<std::size_t>(nextIdx)], ws.boxes[static_cast<std::size_t>(boxCount)])) {
            ws.variance[static_cast<std::size_t>(nextIdx)] =
                wuVariance(ws, ws.boxes[static_cast<std::size_t>(nextIdx)]);
            ws.variance[static_cast<std::size_t>(boxCount)] =
                wuVariance(ws, ws.boxes[static_cast<std::size_t>(boxCount)]);
            ++boxCount;
        } else {
            ws.variance[static_cast<std::size_t>(nextIdx)] = 0.0;
        }

        nextIdx = 0;
        double maxVar = ws.variance[0];
        for (int i = 1; i < boxCount; ++i) {
            if (ws.variance[static_cast<std::size_t>(i)] > maxVar) {
                maxVar = ws.variance[static_cast<std::size_t>(i)];
                nextIdx = i;
            }
        }
        if (maxVar <= 0.0) {
            break;
        }
    }

    const auto& lut = srgbToLinearLut();
    const float invTotal = 1.0f / static_cast<float>(totalOpaque);
    ws.candidateCount = 0;
    ws.hueBuckets.fill(0.0f);

    for (int i = 0; i < boxCount; ++i) {
        const WuBox& box = ws.boxes[static_cast<std::size_t>(i)];
        const int64_t w = wuVol(box, ws.wt);
        if (w <= 0) {
            continue;
        }
        const auto r = static_cast<uint8_t>(std::clamp<int64_t>(wuVol(box, ws.mr) / w, 0, 255));
        const auto g = static_cast<uint8_t>(std::clamp<int64_t>(wuVol(box, ws.mg) / w, 0, 255));
        const auto b = static_cast<uint8_t>(std::clamp<int64_t>(wuVol(box, ws.mb) / w, 0, 255));

        const Oklab lab = linearRgbToOklab(lut[r], lut[g], lut[b]);
        const double C = std::hypot(lab.a, lab.b);
        double hueDeg = std::atan2(lab.b, lab.a) * (180.0 / std::numbers::pi);
        if (hueDeg < 0.0) {
            hueDeg += 360.0;
        }

        const auto dst = static_cast<std::size_t>(ws.candidateCount++);
        const float weight = static_cast<float>(w) * invTotal;
        ws.L[dst] = static_cast<float>(lab.L);
        ws.a[dst] = static_cast<float>(lab.a);
        ws.b[dst] = static_cast<float>(lab.b);
        ws.chroma[dst] = static_cast<float>(C);
        ws.hue[dst] = static_cast<float>(hueDeg);
        ws.weight[dst] = weight;
        ws.r8[dst] = r;
        ws.g8[dst] = g;
        ws.b8[dst] = b;

        if (C >= 0.015) {
            const int bucket = std::clamp(static_cast<int>(std::floor(hueDeg)) % 360, 0, 359);
            ws.hueBuckets[static_cast<std::size_t>(bucket)] += weight;
        }
    }
}

float excitedHueProportion(const std::array<float, 360>& buckets, float hueDeg) noexcept
{
    const int center = static_cast<int>(std::floor(hueDeg)) % 360;
    float sum = 0.0f;
    for (int offset = -15; offset <= 15; ++offset) {
        const int idx = (center + offset + 360) % 360;
        sum += buckets[static_cast<std::size_t>(idx)];
    }
    return sum;
}

enum class PreferStrategy : uint8_t {
    Saturation,
    LessSaturation,
    Darkness,
    Lightness,
    Value,
    ClosestToFallback,
};

PreferStrategy parsePreferStrategy(const QString& prefer) noexcept
{
    if (prefer == QLatin1String("less-saturation")) {
        return PreferStrategy::LessSaturation;
    }
    if (prefer == QLatin1String("darkness")) {
        return PreferStrategy::Darkness;
    }
    if (prefer == QLatin1String("lightness")) {
        return PreferStrategy::Lightness;
    }
    if (prefer == QLatin1String("value")) {
        return PreferStrategy::Value;
    }
    if (prefer == QLatin1String("closest-to-fallback")) {
        return PreferStrategy::ClosestToFallback;
    }
    return PreferStrategy::Saturation;
}

QColor selectSeedFromCandidates(const WuWorkspace& ws, PreferStrategy strategy, bool& isAchromatic) noexcept
{
    if (ws.candidateCount <= 0) {
        isAchromatic = true;
        return QColor(0x76, 0x76, 0x76);
    }

    float weightedChroma = 0.0f;
    float weightedL = 0.0f;
    float maxSignificantChroma = 0.0f;
    for (int i = 0; i < ws.candidateCount; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        weightedChroma += ws.weight[idx] * ws.chroma[idx];
        weightedL += ws.weight[idx] * ws.L[idx];
        if (ws.weight[idx] >= 0.01f) {
            maxSignificantChroma = std::max(maxSignificantChroma, ws.chroma[idx]);
        }
    }

    // Neutral/gray wallpaper detection: avoid amplifying tiny chroma noise into
    // a spurious hue.
    if (weightedChroma < kNeutralMeanChroma && maxSignificantChroma < kNeutralPeakChroma) {
        isAchromatic = true;
        const double grayL = std::clamp(static_cast<double>(weightedL), 0.35, 0.72);
        return oklchToQColor(grayL, 0.0, 0.0);
    }

    isAchromatic = false;
    const Oklab fallbackLab = colorToOklab(QColor::fromRgba(kFallbackSeedRgb));

    const auto scoreIndex = [&](int i) noexcept -> float {
        const auto idx = static_cast<std::size_t>(i);
        const float L = ws.L[idx];
        const float C = ws.chroma[idx];
        const float hueProp = excitedHueProportion(ws.hueBuckets, ws.hue[idx]);
        const float popFactor = 0.35f + 0.65f * std::clamp(hueProp, 0.0f, 1.0f);
        // Gentle bell favoring mid-range lightness for balanced seed selection.
        const float lDist = std::abs(L - 0.56f);
        const float lightnessBell = std::max(0.25f, 1.0f - 1.15f * lDist);

        switch (strategy) {
        case PreferStrategy::Saturation:
            return popFactor * (0.15f + 5.0f * C) * lightnessBell;
        case PreferStrategy::LessSaturation: {
            // Prefer calmer chromatic candidates near C = 0.065 over neon colors.
            const float calm = 1.0f / (1.0f + 16.0f * std::abs(C - 0.065f));
            return popFactor * calm * lightnessBell;
        }
        case PreferStrategy::Darkness: {
            const float darkness = std::clamp(1.05f - L, 0.05f, 1.05f);
            return popFactor * (0.75f + 0.6f * C) * darkness * darkness * darkness;
        }
        case PreferStrategy::Lightness: {
            const float lightFactor = std::clamp(0.05f + L, 0.05f, 1.05f);
            return popFactor * (0.75f + 0.6f * C) * lightFactor * lightFactor * lightFactor;
        }
        case PreferStrategy::Value: {
            const float hsvV = static_cast<float>(std::max({ws.r8[idx], ws.g8[idx], ws.b8[idx]})) / 255.0f;
            const float v = std::clamp(0.05f + hsvV, 0.05f, 1.05f);
            return popFactor * (0.75f + 0.6f * C) * v * v * v;
        }
        case PreferStrategy::ClosestToFallback: {
            const float dL = L - static_cast<float>(fallbackLab.L);
            const float da = ws.a[idx] - static_cast<float>(fallbackLab.a);
            const float db = ws.b[idx] - static_cast<float>(fallbackLab.b);
            const float dist = std::sqrt(dL * dL + da * da + db * db);
            return popFactor / (0.04f + dist);
        }
        }
        return popFactor;
    };

    // First pass: consider chromatic, non-extreme clusters so pure shadows or
    // highlights do not steal the seed when chromatic regions exist.
    int bestIdx = -1;
    float bestScore = -1.0f;
    for (int i = 0; i < ws.candidateCount; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        if (ws.chroma[idx] < 0.025f || ws.L[idx] < 0.12f || ws.L[idx] > 0.95f) {
            continue;
        }
        const float score = scoreIndex(i);
        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }

    // Fallback pass if every cluster was extreme dark/light or low chroma.
    if (bestIdx < 0) {
        for (int i = 0; i < ws.candidateCount; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            if (ws.chroma[idx] < 0.015f) {
                continue;
            }
            const float score = scoreIndex(i);
            if (score > bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
    }

    if (bestIdx < 0) {
        isAchromatic = true;
        const double grayL = std::clamp(static_cast<double>(weightedL), 0.35, 0.72);
        return oklchToQColor(grayL, 0.0, 0.0);
    }

    const auto bIdx = static_cast<std::size_t>(bestIdx);
    return QColor(ws.r8[bIdx], ws.g8[bIdx], ws.b8[bIdx]);
}

// ---------------------------------------------------------------------------
// Phosphor Design-Language Token Generation
// ---------------------------------------------------------------------------

struct SchemeTuning
{
    double primaryHueOffsetDeg = 0.0;
    double secondaryHueOffsetDeg = 12.0;
    double tertiaryHueOffsetDeg = 60.0;
    double groundHueOffsetDeg = 0.0;

    double primaryChromaDark = 0.145;
    double primaryChromaLight = 0.155;
    double secondaryChromaDark = 0.065;
    double secondaryChromaLight = 0.075;
    double tertiaryChromaDark = 0.105;
    double tertiaryChromaLight = 0.115;

    double groundChromaDark = 0.016;
    double groundChromaLight = 0.008;
    double textChroma = 0.010;
    double mutedChroma = 0.014;
    double outlineChroma = 0.020;

    bool forceAchromatic = false;
    bool preserveSeedChroma = false;
};

SchemeTuning tuningForType(const QString& type) noexcept
{
    SchemeTuning t;
    if (type == QLatin1String("monochrome")) {
        t.forceAchromatic = true;
        t.primaryChromaDark = 0.0;
        t.primaryChromaLight = 0.0;
        t.secondaryChromaDark = 0.0;
        t.secondaryChromaLight = 0.0;
        t.tertiaryChromaDark = 0.0;
        t.tertiaryChromaLight = 0.0;
        t.groundChromaDark = 0.0;
        t.groundChromaLight = 0.0;
        t.textChroma = 0.0;
        t.mutedChroma = 0.0;
        t.outlineChroma = 0.0;
    } else if (type == QLatin1String("neutral")) {
        t.primaryChromaDark = 0.028;
        t.primaryChromaLight = 0.032;
        t.secondaryChromaDark = 0.016;
        t.secondaryChromaLight = 0.020;
        t.tertiaryChromaDark = 0.022;
        t.tertiaryChromaLight = 0.026;
        t.groundChromaDark = 0.004;
        t.groundChromaLight = 0.003;
        t.textChroma = 0.004;
        t.mutedChroma = 0.005;
        t.outlineChroma = 0.008;
    } else if (type == QLatin1String("content")) {
        t.preserveSeedChroma = true;
        t.secondaryHueOffsetDeg = 8.0;
        t.tertiaryHueOffsetDeg = 35.0;
        t.groundChromaDark = 0.012;
        t.groundChromaLight = 0.007;
    } else if (type == QLatin1String("vibrant")) {
        t.secondaryHueOffsetDeg = 18.0;
        t.tertiaryHueOffsetDeg = 48.0;
        t.primaryChromaDark = 0.185;
        t.primaryChromaLight = 0.195;
        t.secondaryChromaDark = 0.095;
        t.secondaryChromaLight = 0.105;
        t.tertiaryChromaDark = 0.135;
        t.tertiaryChromaLight = 0.145;
        t.groundChromaDark = 0.020;
        t.groundChromaLight = 0.011;
    } else if (type == QLatin1String("expressive")) {
        t.primaryHueOffsetDeg = 240.0;
        t.secondaryHueOffsetDeg = 15.0;
        t.tertiaryHueOffsetDeg = 120.0;
        t.groundHueOffsetDeg = 15.0;
        t.primaryChromaDark = 0.165;
        t.primaryChromaLight = 0.175;
        t.secondaryChromaDark = 0.090;
        t.secondaryChromaLight = 0.100;
        t.tertiaryChromaDark = 0.125;
        t.tertiaryChromaLight = 0.135;
        t.groundChromaDark = 0.016;
        t.groundChromaLight = 0.009;
    } else if (type == QLatin1String("rainbow")) {
        t.primaryChromaDark = 0.160;
        t.primaryChromaLight = 0.170;
        t.secondaryChromaDark = 0.070;
        t.secondaryChromaLight = 0.080;
        t.tertiaryChromaDark = 0.120;
        t.tertiaryChromaLight = 0.130;
        t.groundChromaDark = 0.0;
        t.groundChromaLight = 0.0;
        t.textChroma = 0.0;
        t.mutedChroma = 0.0;
        t.outlineChroma = 0.0;
    } else if (type == QLatin1String("fruit-salad")) {
        t.primaryHueOffsetDeg = -50.0;
        t.secondaryHueOffsetDeg = -50.0;
        t.tertiaryHueOffsetDeg = 0.0;
        t.primaryChromaDark = 0.160;
        t.primaryChromaLight = 0.170;
        t.secondaryChromaDark = 0.095;
        t.secondaryChromaLight = 0.105;
        t.tertiaryChromaDark = 0.135;
        t.tertiaryChromaLight = 0.145;
        t.groundChromaDark = 0.012;
        t.groundChromaLight = 0.008;
    }
    return t;
}

bool isValidMode(const QString& mode) noexcept
{
    return mode == QLatin1String("dark") || mode == QLatin1String("light");
}

bool isValidTypeSetting(const QString& type)
{
    return type.isEmpty() || WallpaperScheme::types().contains(type);
}

QVariantMap generateModeTokens(const QColor& rawSeed, bool light, const QString& resolvedType, bool achromaticInput)
{
    const Oklch seedLch = oklabToOklch(colorToOklab(rawSeed));
    SchemeTuning tuning = tuningForType(resolvedType);
    const bool achromatic = achromaticInput || tuning.forceAchromatic || seedLch.C < kSeedNeutralChroma;

    const double baseHue = achromatic ? 0.0 : seedLch.hRad;
    const double primaryHue = achromatic ? 0.0 : wrapHueRad(baseHue + degToRad(tuning.primaryHueOffsetDeg));
    const double secondaryHue = achromatic ? 0.0 : wrapHueRad(baseHue + degToRad(tuning.secondaryHueOffsetDeg));
    const double tertiaryHue = achromatic ? 0.0 : wrapHueRad(baseHue + degToRad(tuning.tertiaryHueOffsetDeg));
    const double groundHue = achromatic ? 0.0 : wrapHueRad(baseHue + degToRad(tuning.groundHueOffsetDeg));

    double primaryC = light ? tuning.primaryChromaLight : tuning.primaryChromaDark;
    double secondaryC = light ? tuning.secondaryChromaLight : tuning.secondaryChromaDark;
    double tertiaryC = light ? tuning.tertiaryChromaLight : tuning.tertiaryChromaDark;
    double groundC = light ? tuning.groundChromaLight : tuning.groundChromaDark;
    double textC = tuning.textChroma;
    double mutedC = tuning.mutedChroma;
    double outlineC = tuning.outlineChroma;

    if (achromatic) {
        primaryC = 0.0;
        secondaryC = 0.0;
        tertiaryC = 0.0;
        groundC = 0.0;
        textC = 0.0;
        mutedC = 0.0;
        outlineC = 0.0;
    } else if (tuning.preserveSeedChroma) {
        primaryC = std::clamp(seedLch.C, 0.04, 0.18);
        secondaryC = primaryC * 0.55;
        tertiaryC = primaryC * 0.78;
        groundC = std::min(groundC, seedLch.C * 0.25);
    }

    // The key color, and the last stop with it, is gray when the picture or the scheme is.
    const bool grayKey = achromatic || resolvedType == QLatin1String("neutral");
    const QColor sourceColor = grayKey ? oklchToQColor(std::clamp(seedLch.L, 0.32, 0.74), 0.0, 0.0) : rawSeed;

    // -----------------------------------------------------------------------
    // 1. Surface hierarchy (strict luminance ordering for Phosphor format 2)
    // -----------------------------------------------------------------------
    QColor surfaceDim;
    QColor surface;
    QColor surfaceBright;
    QColor surfaceContainerLowest;
    QColor surfaceContainerLow;
    QColor surfaceContainer;
    QColor surfaceContainerHigh;
    QColor surfaceContainerHighest;
    QColor surfaceVariant;
    QColor background;
    QColor inverseSurface;

    if (light) {
        // Format 2 Phosphor light ground ladder:
        //   surface_variant (track) < surface_dim (desktop/recess)
        //   < surface_container_highest (field) < surface_container_high (sidebar)
        //   < surface_container (window/background) < surface_container_low
        //   < surface (card/bright) < surface_container_lowest
        surfaceVariant = oklchToQColor(0.850, groundC * 1.15, groundHue);
        surfaceDim = oklchToQColor(0.890, groundC * 1.10, groundHue);
        surfaceContainerHighest = oklchToQColor(0.910, groundC * 1.05, groundHue);
        surfaceContainerHigh = oklchToQColor(0.925, groundC * 1.00, groundHue);
        surfaceContainer = oklchToQColor(0.948, groundC * 0.90, groundHue);
        background = surfaceContainer;
        surfaceContainerLow = oklchToQColor(0.968, groundC * 0.65, groundHue);
        surface = oklchToQColor(0.984, groundC * 0.45, groundHue);
        surfaceBright = surface;
        surfaceContainerLowest = oklchToQColor(1.000, 0.0, 0.0);
        inverseSurface = oklchToQColor(0.240, groundC * 1.25, groundHue);
    } else {
        // Dark ground ladder with subtle wallpaper tint:
        //   surface_container_lowest < surface_dim == background == surface
        //   < surface_container_low (recess) < surface_container
        //   < surface_container_high (window) < surface_container_highest (card)
        //   < surface_bright < surface_variant
        surfaceContainerLowest = oklchToQColor(0.140, groundC * 0.70, groundHue);
        surfaceDim = oklchToQColor(0.172, groundC * 0.85, groundHue);
        background = surfaceDim;
        surface = surfaceDim;
        surfaceContainerLow = oklchToQColor(0.205, groundC * 0.95, groundHue);
        surfaceContainer = oklchToQColor(0.238, groundC * 1.00, groundHue);
        surfaceContainerHigh = oklchToQColor(0.275, groundC * 1.05, groundHue);
        surfaceContainerHighest = oklchToQColor(0.320, groundC * 1.05, groundHue);
        surfaceBright = oklchToQColor(0.360, groundC * 0.95, groundHue);
        surfaceVariant = oklchToQColor(0.382, groundC * 0.95, groundHue);
        inverseSurface = oklchToQColor(0.930, groundC * 0.50, groundHue);
    }

    // All main grounds on which text, accents, borders, and status roles sit.
    const std::array<double, 6> mainGroundLums{
        wcagLuminance8(background),       wcagLuminance8(surfaceDim),           wcagLuminance8(surface),
        wcagLuminance8(surfaceContainer), wcagLuminance8(surfaceContainerHigh), wcagLuminance8(surfaceContainerHighest),
    };

    // ShellPalette's 3 grounds (recess, surface/window, card).
    const std::array<double, 3> shellGroundLums = light
        ? std::array<double, 3>{wcagLuminance8(surfaceContainer), wcagLuminance8(surface), wcagLuminance8(surfaceDim)}
        : std::array<double, 3>{wcagLuminance8(surfaceContainerHigh), wcagLuminance8(surfaceContainerHighest),
                                wcagLuminance8(surfaceContainerLow)};

    // -----------------------------------------------------------------------
    // 2. Text & Inverse text roles (mathematically enforced WCAG contrast)
    // -----------------------------------------------------------------------
    const QColor onSurface =
        ensureContrastOnGrounds(light ? 0.210 : 0.935, textC, groundHue, mainGroundLums, 7.0, !light);
    const QColor onBackground = onSurface;
    const QColor onSurfaceVariant =
        ensureContrastOnGrounds(light ? 0.400 : 0.765, mutedC, groundHue, mainGroundLums, 4.5, !light);
    const QColor inverseOnSurface =
        ensureContrastOnSingle(light ? 0.935 : 0.210, textC, groundHue, inverseSurface, 7.0, light);

    // -----------------------------------------------------------------------
    // 3. Accents (primary, secondary, tertiary + containers + on_* roles)
    // -----------------------------------------------------------------------
    const QColor primary =
        ensureContrastOnGrounds(light ? 0.460 : 0.780, primaryC, primaryHue, mainGroundLums, 4.5, !light);
    const QColor onPrimary =
        ensureContrastOnSingle(light ? 0.985 : 0.190, primaryC * 0.25, primaryHue, primary, 4.5, light);
    const QColor primaryContainer = oklchToQColor(light ? 0.875 : 0.340, primaryC * (light ? 0.55 : 0.75), primaryHue);
    const QColor onPrimaryContainer =
        ensureContrastOnSingle(light ? 0.220 : 0.920, primaryC * 0.45, primaryHue, primaryContainer, 4.5, !light);
    const QColor inversePrimary =
        ensureContrastOnSingle(light ? 0.780 : 0.460, primaryC, primaryHue, inverseSurface, 4.5, light);

    const QColor secondary =
        ensureContrastOnGrounds(light ? 0.470 : 0.765, secondaryC, secondaryHue, mainGroundLums, 4.5, !light);
    const QColor onSecondary =
        ensureContrastOnSingle(light ? 0.985 : 0.195, secondaryC * 0.25, secondaryHue, secondary, 4.5, light);
    const QColor secondaryContainer =
        oklchToQColor(light ? 0.885 : 0.355, secondaryC * (light ? 0.55 : 0.70), secondaryHue);
    const QColor onSecondaryContainer =
        ensureContrastOnSingle(light ? 0.225 : 0.915, secondaryC * 0.45, secondaryHue, secondaryContainer, 4.5, !light);

    const QColor tertiary =
        ensureContrastOnGrounds(light ? 0.465 : 0.775, tertiaryC, tertiaryHue, mainGroundLums, 4.5, !light);
    const QColor onTertiary =
        ensureContrastOnSingle(light ? 0.985 : 0.195, tertiaryC * 0.25, tertiaryHue, tertiary, 4.5, light);
    const QColor tertiaryContainer =
        oklchToQColor(light ? 0.880 : 0.350, tertiaryC * (light ? 0.55 : 0.72), tertiaryHue);
    const QColor onTertiaryContainer =
        ensureContrastOnSingle(light ? 0.225 : 0.920, tertiaryC * 0.45, tertiaryHue, tertiaryContainer, 4.5, !light);

    // -----------------------------------------------------------------------
    // 4. Fixed accents (identical in dark and light modes)
    // -----------------------------------------------------------------------
    const double fixedPrimaryC = achromatic ? 0.0 : (tuning.preserveSeedChroma ? primaryC : tuning.primaryChromaDark);
    const double fixedSecondaryC =
        achromatic ? 0.0 : (tuning.preserveSeedChroma ? secondaryC : tuning.secondaryChromaDark);
    const double fixedTertiaryC =
        achromatic ? 0.0 : (tuning.preserveSeedChroma ? tertiaryC : tuning.tertiaryChromaDark);

    const auto makeFixedGroup = [](double hue, double chroma) {
        const QColor fixed = oklchToQColor(0.900, std::min(chroma, 0.085), hue);
        const QColor fixedDim = oklchToQColor(0.805, std::min(chroma, 0.125), hue);
        const std::array<double, 2> fixedLums{wcagLuminance8(fixed), wcagLuminance8(fixedDim)};
        const QColor onFixed = ensureContrastOnGrounds(0.200, chroma * 0.45, hue, fixedLums, 7.0, false);
        const QColor onFixedVariant = ensureContrastOnGrounds(0.355, chroma * 0.75, hue, fixedLums, 4.5, false);
        return std::array<QColor, 4>{fixed, fixedDim, onFixed, onFixedVariant};
    };

    const auto pFixed = makeFixedGroup(primaryHue, fixedPrimaryC);
    const auto sFixed = makeFixedGroup(secondaryHue, fixedSecondaryC);
    const auto tFixed = makeFixedGroup(tertiaryHue, fixedTertiaryC);

    // -----------------------------------------------------------------------
    // 5. Semantic status roles (>= 4.5:1 against all light & dark grounds)
    // -----------------------------------------------------------------------
    const double errorHue = harmonizeHueRad(17.0, baseHue, achromatic, 8.0);
    const double successHue = harmonizeHueRad(162.0, baseHue, achromatic, 10.0);
    const double warningHue = harmonizeHueRad(72.0, baseHue, achromatic, 10.0);
    const double infoHue = harmonizeHueRad(218.0, baseHue, achromatic, 10.0);

    const double statusScale = tuning.forceAchromatic ? 0.45 : 1.0;

    const QColor error = ensureContrastOnGrounds(light ? 0.470 : 0.715, (light ? 0.190 : 0.170) * statusScale, errorHue,
                                                 mainGroundLums, 4.5, !light);
    const QColor errorBright = ensureContrastOnGrounds(light ? 0.430 : 0.790, (light ? 0.195 : 0.150) * statusScale,
                                                       errorHue, mainGroundLums, 4.5, !light);
    const QColor onError =
        ensureContrastOnSingle(light ? 0.985 : 0.185, 0.03 * statusScale, errorHue, error, 4.5, light);
    const QColor errorContainer = oklchToQColor(light ? 0.895 : 0.330, (light ? 0.065 : 0.115) * statusScale, errorHue);
    const QColor onErrorContainer =
        ensureContrastOnSingle(light ? 0.230 : 0.925, 0.05 * statusScale, errorHue, errorContainer, 4.5, !light);

    const QColor success = ensureContrastOnGrounds(light ? 0.455 : 0.785, (light ? 0.135 : 0.145) * statusScale,
                                                   successHue, mainGroundLums, 4.5, !light);
    const QColor successBright = ensureContrastOnGrounds(light ? 0.420 : 0.845, (light ? 0.145 : 0.130) * statusScale,
                                                         successHue, mainGroundLums, 4.5, !light);

    const QColor warning = ensureContrastOnGrounds(light ? 0.475 : 0.825, (light ? 0.140 : 0.150) * statusScale,
                                                   warningHue, mainGroundLums, 4.5, !light);
    const QColor warningBright = ensureContrastOnGrounds(light ? 0.435 : 0.880, (light ? 0.145 : 0.135) * statusScale,
                                                         warningHue, mainGroundLums, 4.5, !light);

    const QColor info = ensureContrastOnGrounds(light ? 0.455 : 0.785, (light ? 0.135 : 0.140) * statusScale, infoHue,
                                                mainGroundLums, 4.5, !light);
    const QColor infoBright = ensureContrastOnGrounds(light ? 0.420 : 0.850, (light ? 0.140 : 0.125) * statusScale,
                                                      infoHue, mainGroundLums, 4.5, !light);

    // -----------------------------------------------------------------------
    // 6. Outline (>= 3.0:1 UI contrast), outline_variant, shadow, scrim
    // -----------------------------------------------------------------------
    const QColor outline =
        ensureContrastOnGrounds(light ? 0.500 : 0.640, outlineC, groundHue, mainGroundLums, 3.0, !light);
    const QColor outlineVariant =
        ensureContrastOnGrounds(light ? 0.740 : 0.430, outlineC * 0.75, groundHue, shellGroundLums, 1.35, !light);
    const QColor shadow(0, 0, 0);
    const QColor scrim(0, 0, 0);

    // -----------------------------------------------------------------------
    // 7. Brand gradient stops (>= 4.5:1 against shell grounds)
    // -----------------------------------------------------------------------
    const auto readableStop = [&](const QColor& c) noexcept {
        const Oklch lch = oklabToOklch(colorToOklab(c));
        return ensureContrastOnGrounds(lch.L, achromatic ? 0.0 : lch.C, achromatic ? 0.0 : lch.hRad, shellGroundLums,
                                       4.5, !light);
    };
    const QColor brandStop0 = readableStop(primary);
    const QColor brandStop1 = readableStop(secondary);
    const QColor brandStop2 = readableStop(tertiary);
    const QColor brandStop3 = readableStop(sourceColor);

    // Emit the complete canonical 61-token map (50 M3 + 7 status + 4 brand stops).
    QVariantMap out;
    const auto put = [&out](const char* name, const QColor& c) {
        out.insert(QString::fromLatin1(name), c);
    };

    put(TokenNames::Background, background);
    put(TokenNames::OnBackground, onBackground);
    put(TokenNames::Surface, surface);
    put(TokenNames::SurfaceDim, surfaceDim);
    put(TokenNames::SurfaceBright, surfaceBright);
    put(TokenNames::SurfaceContainerLowest, surfaceContainerLowest);
    put(TokenNames::SurfaceContainerLow, surfaceContainerLow);
    put(TokenNames::SurfaceContainer, surfaceContainer);
    put(TokenNames::SurfaceContainerHigh, surfaceContainerHigh);
    put(TokenNames::SurfaceContainerHighest, surfaceContainerHighest);
    put(TokenNames::SurfaceVariant, surfaceVariant);
    put(TokenNames::OnSurface, onSurface);
    put(TokenNames::OnSurfaceVariant, onSurfaceVariant);
    put(TokenNames::SurfaceTint, primary);
    put(TokenNames::InverseSurface, inverseSurface);
    put(TokenNames::InverseOnSurface, inverseOnSurface);

    put(TokenNames::Primary, primary);
    put(TokenNames::OnPrimary, onPrimary);
    put(TokenNames::PrimaryContainer, primaryContainer);
    put(TokenNames::OnPrimaryContainer, onPrimaryContainer);
    put(TokenNames::InversePrimary, inversePrimary);

    put(TokenNames::Secondary, secondary);
    put(TokenNames::OnSecondary, onSecondary);
    put(TokenNames::SecondaryContainer, secondaryContainer);
    put(TokenNames::OnSecondaryContainer, onSecondaryContainer);

    put(TokenNames::Tertiary, tertiary);
    put(TokenNames::OnTertiary, onTertiary);
    put(TokenNames::TertiaryContainer, tertiaryContainer);
    put(TokenNames::OnTertiaryContainer, onTertiaryContainer);

    put(TokenNames::PrimaryFixed, pFixed[0]);
    put(TokenNames::PrimaryFixedDim, pFixed[1]);
    put(TokenNames::OnPrimaryFixed, pFixed[2]);
    put(TokenNames::OnPrimaryFixedVariant, pFixed[3]);

    put(TokenNames::SecondaryFixed, sFixed[0]);
    put(TokenNames::SecondaryFixedDim, sFixed[1]);
    put(TokenNames::OnSecondaryFixed, sFixed[2]);
    put(TokenNames::OnSecondaryFixedVariant, sFixed[3]);

    put(TokenNames::TertiaryFixed, tFixed[0]);
    put(TokenNames::TertiaryFixedDim, tFixed[1]);
    put(TokenNames::OnTertiaryFixed, tFixed[2]);
    put(TokenNames::OnTertiaryFixedVariant, tFixed[3]);

    put(TokenNames::Error, error);
    put(TokenNames::OnError, onError);
    put(TokenNames::ErrorContainer, errorContainer);
    put(TokenNames::OnErrorContainer, onErrorContainer);

    put(TokenNames::Outline, outline);
    put(TokenNames::OutlineVariant, outlineVariant);
    put(TokenNames::Shadow, shadow);
    put(TokenNames::Scrim, scrim);

    put(TokenNames::SourceColor, sourceColor);

    put(TokenNames::Success, success);
    put(TokenNames::SuccessBright, successBright);
    put(TokenNames::Warning, warning);
    put(TokenNames::WarningBright, warningBright);
    put(TokenNames::ErrorBright, errorBright);
    put(TokenNames::Info, info);
    put(TokenNames::InfoBright, infoBright);

    put(TokenNames::BrandStop0, brandStop0);
    put(TokenNames::BrandStop1, brandStop1);
    put(TokenNames::BrandStop2, brandStop2);
    put(TokenNames::BrandStop3, brandStop3);

    return out;
}

QImage loadDownsampledImage(const QString& path, QString& errorOut)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        errorOut = QStringLiteral("wallpaper does not exist");
        return {};
    }
    if (!info.isFile() || !info.isReadable()) {
        errorOut = QStringLiteral("wallpaper is not a readable file");
        return {};
    }
    if (info.size() > kMaxImageBytes) {
        errorOut = QStringLiteral("wallpaper exceeds the 64 MiB limit");
        return {};
    }

    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid()) {
        if (size.isEmpty() || static_cast<qint64>(size.width()) * size.height() > kMaxImagePixels) {
            errorOut = QStringLiteral("wallpaper dimensions are outside supported bounds");
            return {};
        }
        if (size.width() > kMaxSampleEdge || size.height() > kMaxSampleEdge) {
            reader.setScaledSize(clampedSampleSize(size));
        }
    }

    QImage img = reader.read();
    if (img.isNull()) {
        const QString detail = reader.errorString();
        errorOut = detail.isEmpty() ? QStringLiteral("cannot decode wallpaper image")
                                    : QStringLiteral("cannot decode wallpaper image: %1").arg(detail);
        return {};
    }
    if (static_cast<qint64>(img.width()) * img.height() > kMaxImagePixels) {
        errorOut = QStringLiteral("wallpaper dimensions are outside supported bounds");
        return {};
    }
    return prepareSampleImage(img);
}

} // namespace

PaletteGenerator::PaletteGenerator(QObject* parent)
    : QObject(parent)
    , m_mode(QStringLiteral("dark"))
    , m_prefer(QStringLiteral("saturation"))
    , m_state(std::make_shared<SharedState>())
{
    m_state->owner = this;
}

PaletteGenerator::~PaletteGenerator()
{
    std::scoped_lock lock(m_state->mutex);
    m_state->owner = nullptr;
    m_state->activeGeneration.store(++m_generation, std::memory_order_release);
}

QString PaletteGenerator::mode() const
{
    return m_mode;
}

void PaletteGenerator::setMode(const QString& mode)
{
    if (mode == m_mode) {
        return;
    }
    m_mode = mode;
    Q_EMIT modeChanged();
}

QString PaletteGenerator::prefer() const
{
    return m_prefer;
}

void PaletteGenerator::setPrefer(const QString& prefer)
{
    if (prefer == m_prefer) {
        return;
    }
    m_prefer = prefer;
    Q_EMIT preferChanged();
}

QString PaletteGenerator::type() const
{
    return m_type;
}

void PaletteGenerator::setType(const QString& type)
{
    if (type == m_type) {
        return;
    }
    m_type = type;
    Q_EMIT typeChanged();
}

bool PaletteGenerator::isRunning() const
{
    return m_running;
}

void PaletteGenerator::setRunning(bool running)
{
    if (m_running == running) {
        return;
    }
    m_running = running;
    Q_EMIT runningChanged();
}

void PaletteGenerator::run(const QUrl& wallpaperUrl)
{
    if (!wallpaperUrl.isLocalFile()) {
        cancel();
        Q_EMIT failed(wallpaperUrl.toString(), QStringLiteral("wallpaper URL is not a local file"));
        return;
    }
    run(wallpaperUrl.toLocalFile());
}

void PaletteGenerator::run(const QString& wallpaperPath)
{
    if (!QFileInfo::exists(wallpaperPath)) {
        cancel();
        Q_EMIT failed(wallpaperPath, QStringLiteral("wallpaper does not exist"));
        return;
    }
    if (!isValidMode(m_mode)) {
        cancel();
        Q_EMIT failed(wallpaperPath, QStringLiteral("unknown mode \"%1\"").arg(m_mode));
        return;
    }
    if (!isValidTypeSetting(m_type)) {
        cancel();
        Q_EMIT failed(wallpaperPath, QStringLiteral("unknown scheme type \"%1\"").arg(m_type));
        return;
    }

    const QString absolutePath = QFileInfo(wallpaperPath).absoluteFilePath();
    const QString requestedMode = m_mode;
    const QString requestedPrefer = m_prefer;
    const QString requestedType = m_type;

    ++m_generation;
    const std::uint64_t generation = m_generation;
    m_state->activeGeneration.store(generation, std::memory_order_release);

    setRunning(true);

    std::shared_ptr<SharedState> state = m_state;
    QThreadPool::globalInstance()->start([state, generation, absolutePath, requestedMode, requestedPrefer,
                                          requestedType]() {
        if (state->activeGeneration.load(std::memory_order_acquire) != generation) {
            return;
        }

        QString error;
        const QImage sample = loadDownsampledImage(absolutePath, error);
        if (state->activeGeneration.load(std::memory_order_acquire) != generation) {
            return;
        }

        QVariantMap modes;
        if (!sample.isNull()) {
            modes = generateModesFromImage(sample, requestedPrefer, requestedType);
            if (modes.isEmpty()) {
                error = QStringLiteral("cannot extract usable palette from wallpaper");
            }
        }

        std::scoped_lock lock(state->mutex);
        if (!state->owner || state->activeGeneration.load(std::memory_order_acquire) != generation) {
            return;
        }
        PaletteGenerator* const target = state->owner;
        QMetaObject::invokeMethod(
            target,
            [target, generation, absolutePath, requestedMode, modes = std::move(modes), error = std::move(error)]() {
                const QPointer<PaletteGenerator> guard(target);
                if (!guard || guard->m_generation != generation) {
                    return;
                }
                guard->setRunning(false);
                if (!guard || guard->m_generation != generation) {
                    return;
                }
                if (!error.isEmpty() || modes.isEmpty()) {
                    Q_EMIT guard->failed(absolutePath,
                                         error.isEmpty() ? QStringLiteral("palette generation failed") : error);
                    return;
                }
                const QVariantMap tokens = modes.value(requestedMode).toMap();
                if (tokens.isEmpty()) {
                    Q_EMIT guard->failed(absolutePath, QStringLiteral("palette missing requested mode"));
                    return;
                }
                Q_EMIT guard->schemeReady(modes, absolutePath);
                if (!guard || guard->m_generation != generation) {
                    return;
                }
                Q_EMIT guard->paletteReady(tokens, absolutePath);
            },
            Qt::QueuedConnection);
    });
}

void PaletteGenerator::cancel()
{
    ++m_generation;
    m_state->activeGeneration.store(m_generation, std::memory_order_release);
    setRunning(false);
}

QColor PaletteGenerator::extractSeedColor(const QImage& image, const QString& prefer, bool* isAchromatic)
{
    const QImage sample = prepareSampleImage(image);
    if (sample.isNull()) {
        if (isAchromatic) {
            *isAchromatic = true;
        }
        return {};
    }

    auto ws = std::make_unique<WuWorkspace>();
    const uint32_t totalOpaque = populateHistogramAndMoments(*ws, sample);
    if (totalOpaque == 0u) {
        if (isAchromatic) {
            *isAchromatic = true;
        }
        return QColor(0x76, 0x76, 0x76);
    }

    buildCandidatesSoA(*ws, totalOpaque);

    bool achromatic = false;
    const QColor seed = selectSeedFromCandidates(*ws, parsePreferStrategy(prefer), achromatic);
    if (isAchromatic) {
        *isAchromatic = achromatic;
    }
    return seed;
}

QVariantMap PaletteGenerator::generateTokensFromColor(const QColor& seed, const QString& mode, const QString& type)
{
    if (!seed.isValid() || !isValidMode(mode) || !isValidTypeSetting(type)) {
        return {};
    }
    const Oklch lch = oklabToOklch(colorToOklab(seed));
    const bool achromatic = lch.C < kSeedNeutralChroma;
    QString effectiveType = type;
    if (effectiveType.isEmpty() || effectiveType == QLatin1String("auto")) {
        effectiveType = achromatic ? QStringLiteral("neutral") : QStringLiteral("tonal-spot");
    }
    return generateModeTokens(seed, mode == QLatin1String("light"), effectiveType, achromatic);
}

QVariantMap PaletteGenerator::generateModesFromImage(const QImage& image, const QString& prefer, const QString& type,
                                                     QString* resolvedType)
{
    if (!isValidTypeSetting(type)) {
        return {};
    }
    const QImage sample = prepareSampleImage(image);
    if (sample.isNull()) {
        return {};
    }

    bool achromatic = false;
    const QColor seed = extractSeedColor(sample, prefer, &achromatic);
    if (!seed.isValid()) {
        return {};
    }

    QString effectiveType = type;
    if (effectiveType.isEmpty() || effectiveType == QLatin1String("auto")) {
        if (achromatic) {
            effectiveType = QStringLiteral("neutral");
        } else {
            const WallpaperScheme::Traits traits = WallpaperScheme::measure(sample);
            effectiveType = WallpaperScheme::resolveType(QStringLiteral("auto"), traits.colorfulness, traits.chroma);
        }
    }
    if (resolvedType) {
        *resolvedType = effectiveType;
    }

    return QVariantMap{
        {QStringLiteral("dark"), generateModeTokens(seed, false, effectiveType, achromatic)},
        {QStringLiteral("light"), generateModeTokens(seed, true, effectiveType, achromatic)},
    };
}

QVariantMap PaletteGenerator::generateFromImage(const QImage& image, const QString& mode, const QString& prefer,
                                                const QString& type)
{
    if (!isValidMode(mode)) {
        return {};
    }
    const QVariantMap modes = generateModesFromImage(image, prefer, type);
    return modes.value(mode).toMap();
}

} // namespace PhosphorTheme
