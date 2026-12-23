// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/WallpaperScheme.h>

#include "themecore.h"

#include <QImage>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace PhosphorTheme::WallpaperScheme {

namespace {

// Hasler and Süsstrunk, "Measuring colourfulness in natural images" (2003):
// below 15 a picture is "not colorful", below 33 "slightly colorful".
constexpr double kNeutralColorfulness = 15;
constexpr double kContentColorfulness = 33;
// The mean OKLab chroma of a gray picture (JPEG noise included), and of a
// muted picture that content keeps colored.
constexpr double kNeutralChroma = 0.015;
constexpr double kContentChroma = 0.035;
// The CIELAB chroma that a tinted ground takes from the source: at least
// the floor, so that a muted picture still colors the shell, at most the
// ceiling.
constexpr double kTintChromaFloor = 12;
constexpr double kTintChromaCeiling = 30;

struct Lab
{
    double l;
    double a;
    double b;
};

// The D65 white of sRGB.
constexpr std::array<double, 3> kWhite{0.95047, 1.0, 1.08883};
constexpr double kEpsilon = 216.0 / 24389.0;
constexpr double kKappa = 24389.0 / 27.0;

double toLinear(double v)
{
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

double toGamma(double v)
{
    return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

double labF(double t)
{
    return t > kEpsilon ? std::cbrt(t) : (kKappa * t + 16.0) / 116.0;
}

double labFInverse(double t)
{
    const double cube = t * t * t;
    return cube > kEpsilon ? cube : (116.0 * t - 16.0) / kKappa;
}

Lab toLab(const QColor& c)
{
    const double r = toLinear(c.redF());
    const double g = toLinear(c.greenF());
    const double b = toLinear(c.blueF());
    const double x = 0.4124564 * r + 0.3575761 * g + 0.1804375 * b;
    const double y = 0.2126729 * r + 0.7151522 * g + 0.0721750 * b;
    const double z = 0.0193339 * r + 0.1191920 * g + 0.9503041 * b;
    const double fx = labF(x / kWhite[0]);
    const double fy = labF(y / kWhite[1]);
    const double fz = labF(z / kWhite[2]);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}

// Linear sRGB of a CIELAB color, which can be outside of [0, 1].
std::array<double, 3> linearRgb(const Lab& lab)
{
    const double fy = (lab.l + 16.0) / 116.0;
    const double x = labFInverse(fy + lab.a / 500.0) * kWhite[0];
    const double y = labFInverse(fy) * kWhite[1];
    const double z = labFInverse(fy - lab.b / 200.0) * kWhite[2];
    return {3.2404542 * x - 1.5371385 * y - 0.4985314 * z, -0.9692660 * x + 1.8760108 * y + 0.0415560 * z,
            0.0556434 * x - 0.2040259 * y + 1.0572252 * z};
}

bool inGamut(const std::array<double, 3>& rgb)
{
    return std::all_of(rgb.cbegin(), rgb.cend(), [](double v) {
        return v >= -1e-9 && v <= 1.0 + 1e-9;
    });
}

// The OKLab chroma of a linear sRGB color.
double oklabChroma(double r, double g, double b)
{
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    return std::hypot(a, bb);
}

QColor fromLinear(const std::array<double, 3>& rgb, float alpha)
{
    const auto channel = [](double v) {
        return static_cast<float>(toGamma(std::clamp(v, 0.0, 1.0)));
    };
    return QColor::fromRgbF(channel(rgb[0]), channel(rgb[1]), channel(rgb[2]), alpha);
}

} // namespace

Traits measure(const QImage& source)
{
    Traits traits;
    if (source.isNull()) {
        return traits;
    }
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    double sumRg = 0;
    double sumYb = 0;
    double sumRg2 = 0;
    double sumYb2 = 0;
    double sumY = 0;
    double sumChroma = 0;
    const qsizetype count = qsizetype(image.width()) * image.height();
    std::vector<double> lums;
    lums.reserve(static_cast<std::size_t>(count));
    for (int row = 0; row < image.height(); ++row) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(row));
        for (int column = 0; column < image.width(); ++column) {
            const QRgb px = line[column];
            const double r = qRed(px);
            const double g = qGreen(px);
            const double b = qBlue(px);
            const double rg = r - g;
            const double yb = 0.5 * (r + g) - b;
            sumRg += rg;
            sumYb += yb;
            sumRg2 += rg * rg;
            sumYb2 += yb * yb;
            const double y = ThemeCore::srgbLuminance(r / 255.0, g / 255.0, b / 255.0);
            sumY += y;
            lums.push_back(y);
            sumChroma += oklabChroma(toLinear(r / 255.0), toLinear(g / 255.0), toLinear(b / 255.0));
        }
    }
    const double n = static_cast<double>(count);
    const double meanRg = sumRg / n;
    const double meanYb = sumYb / n;
    const double varRg = std::max(0.0, sumRg2 / n - meanRg * meanRg);
    const double varYb = std::max(0.0, sumYb2 / n - meanYb * meanYb);
    traits.colorfulness = std::sqrt(varRg + varYb) + 0.3 * std::hypot(meanRg, meanYb);
    traits.luminance = sumY / n;
    traits.chroma = sumChroma / n;
    const auto percentile = [&lums](double p) {
        const auto nth =
            lums.begin() + static_cast<std::ptrdiff_t>(std::lround(p * static_cast<double>(lums.size() - 1)));
        std::nth_element(lums.begin(), nth, lums.end());
        return *nth;
    };
    traits.luminanceLow = percentile(0.01);
    traits.luminanceHigh = percentile(0.99);
    return traits;
}

QString primaryWallpaper(const QVariantMap& settings)
{
    const auto wallpapers = settings.value(QStringLiteral("wallpapers")).toMap();
    const QString screen = settings.value(QStringLiteral("paletteScreen")).toString();
    if (!screen.isEmpty())
        return wallpapers.value(screen, wallpapers.value(QString())).toMap().value(QStringLiteral("path")).toString();
    const auto all = wallpapers.constFind(QString());
    const auto chosen = all != wallpapers.constEnd() ? all : wallpapers.constBegin();
    return chosen == wallpapers.constEnd() ? QString()
                                           : chosen.value().toMap().value(QStringLiteral("path")).toString();
}

namespace {
// The value `key` of `wallpaperTraits` for primaryWallpaper(), or -1 when the
// traits are of another wallpaper or do not have it.
double traitLuminance(const QVariantMap& settings, const char* key)
{
    const auto traits = settings.value(QStringLiteral("wallpaperTraits")).toMap();
    const QString path = primaryWallpaper(settings);
    if (path.isEmpty() || traits.value(QStringLiteral("path")).toString() != path) {
        return -1;
    }
    return traits.value(QString::fromLatin1(key), -1.0).toDouble();
}
} // namespace

double backdropLuminance(const QVariantMap& settings)
{
    return traitLuminance(settings, "luminance");
}

double backdropLuminanceLow(const QVariantMap& settings)
{
    return traitLuminance(settings, "luminanceLow");
}

double backdropLuminanceHigh(const QVariantMap& settings)
{
    return traitLuminance(settings, "luminanceHigh");
}

const QStringList& types()
{
    static const QStringList kTypes{
        QStringLiteral("auto"),       QStringLiteral("tonal-spot"), QStringLiteral("content"),
        QStringLiteral("vibrant"),    QStringLiteral("expressive"), QStringLiteral("neutral"),
        QStringLiteral("monochrome"), QStringLiteral("rainbow"),    QStringLiteral("fruit-salad"),
    };
    return kTypes;
}

QString resolveType(const QString& setting, double colorfulness, double chroma)
{
    if (setting != QLatin1String("auto") && types().contains(setting)) {
        return setting;
    }
    if (chroma >= 0) {
        if (chroma < kNeutralChroma) {
            return QStringLiteral("neutral");
        }
        if (colorfulness < kContentColorfulness && chroma >= kContentChroma) {
            return QStringLiteral("content");
        }
        return QStringLiteral("tonal-spot");
    }
    if (colorfulness < kNeutralColorfulness) {
        return QStringLiteral("neutral");
    }
    if (colorfulness < kContentColorfulness) {
        return QStringLiteral("content");
    }
    return QStringLiteral("tonal-spot");
}

const QStringList& tintLevels()
{
    static const QStringList kLevels{QStringLiteral("off"), QStringLiteral("low"), QStringLiteral("medium"),
                                     QStringLiteral("high")};
    return kLevels;
}

const QStringList& groundRoles()
{
    static const QStringList kRoles{
        QStringLiteral("background"),
        QStringLiteral("surface"),
        QStringLiteral("surface_dim"),
        QStringLiteral("surface_bright"),
        QStringLiteral("surface_container_lowest"),
        QStringLiteral("surface_container_low"),
        QStringLiteral("surface_container"),
        QStringLiteral("surface_container_high"),
        QStringLiteral("surface_container_highest"),
        QStringLiteral("surface_variant"),
    };
    return kRoles;
}

bool isGray(const QColor& color)
{
    if (!color.isValid())
        return false;
    const Lab lab = toLab(color);
    return std::hypot(lab.a, lab.b) < 1;
}

QColor tint(const QColor& color, const QString& level, const QColor& source)
{
    if (!color.isValid() || level == QLatin1String("low") || !tintLevels().contains(level)) {
        return color;
    }
    const Lab lab = toLab(color);
    const double chroma = std::hypot(lab.a, lab.b);
    const auto at = [&lab](double a, double b) {
        return linearRgb({lab.l, a, b});
    };
    // The largest scale from 0 to `wanted` of (a, b) that is in sRGB. Only
    // the lightness of a gray is sure to be in gamut.
    const auto fit = [&at](double a, double b, double wanted) {
        if (inGamut(at(a * wanted, b * wanted))) {
            return wanted;
        }
        double low = 0;
        double high = wanted;
        for (int i = 0; i < 30; ++i) {
            const double middle = (low + high) / 2;
            (inGamut(at(a * middle, b * middle)) ? low : high) = middle;
        }
        return low;
    };
    if (level == QLatin1String("off")) {
        return fromLinear(at(0, 0), color.alphaF());
    }
    const bool medium = level == QLatin1String("medium");
    // The hue of a gray is only a rounding error, so a gray key gives none.
    if (isGray(source)) {
        return color;
    }
    if (source.isValid()) {
        const Lab key = toLab(source);
        const double keyChroma = std::hypot(key.a, key.b);
        // The hue of the source, with the chroma of the source (12 at
        // least, 30 at most), up to a share of the most that sRGB has.
        const double ua = key.a / keyChroma;
        const double ub = key.b / keyChroma;
        const double most = fit(ua, ub, 150);
        const double wanted =
            std::min({std::max(keyChroma, kTintChromaFloor), (medium ? 0.85 : 1.0) * most, kTintChromaCeiling});
        if (wanted <= chroma) {
            return color;
        }
        return fromLinear(at(ua * wanted, ub * wanted), color.alphaF());
    }
    if (chroma < 1e-6) {
        return color;
    }
    const double factor = medium ? 2.0 : 3.0;
    const double cap = medium ? 10.0 : 16.0;
    const double scale = fit(lab.a, lab.b, std::min(factor * chroma, std::max(chroma, cap)) / chroma);
    return fromLinear(at(lab.a * scale, lab.b * scale), color.alphaF());
}

QVariantMap tintGrounds(const QVariantMap& roles, const QString& level)
{
    QVariantMap r = roles;
    const QVariant key = r.value(QStringLiteral("source_color"));
    const QColor source = key.typeId() == QMetaType::QColor ? key.value<QColor>() : QColor(key.toString());
    for (const QString& name : groundRoles()) {
        const auto it = r.find(name);
        if (it == r.end()) {
            continue;
        }
        const QColor c =
            it.value().typeId() == QMetaType::QColor ? it.value().value<QColor>() : QColor(it.value().toString());
        if (c.isValid()) {
            it.value() = tint(c, level, source);
        }
    }
    return r;
}

QColor glassSurface(const QColor& surface, double opacity, double backdropLuminance)
{
    if (!surface.isValid() || opacity >= 1) {
        return surface;
    }
    if (opacity <= 0) {
        QColor clear = surface;
        clear.setAlphaF(0);
        return clear;
    }
    if (backdropLuminance < 0) {
        QColor plain = surface;
        plain.setAlphaF(static_cast<float>(opacity));
        return plain;
    }
    // Over a backdrop of gray w, the surface shows a * s + (1 - a) * w in
    // each channel. A shift d of every channel makes that a * s + (1 - a) * g,
    // with g the gray of the surface's own luminance, so the surface keeps
    // its lightness: d = (1 - a) * (g - w) / a. Where white or black stops
    // the shift, the surface becomes more opaque instead.
    const double g = toGamma(ThemeCore::srgbLuminance(surface.redF(), surface.greenF(), surface.blueF()));
    const double w = toGamma(std::min(1.0, backdropLuminance));
    const double d = (1.0 - opacity) * (g - w) / opacity;
    const std::array<double, 3> shifted{surface.redF() + d, surface.greenF() + d, surface.blueF() + d};
    std::array<double, 3> clamped{};
    bool clipped = false;
    for (std::size_t i = 0; i < 3; ++i) {
        clamped[i] = std::clamp(shifted[i], 0.0, 1.0);
        clipped |= clamped[i] != shifted[i];
    }
    double alpha = opacity;
    if (clipped) {
        const double g1 = toGamma(ThemeCore::srgbLuminance(clamped[0], clamped[1], clamped[2]));
        if (std::abs(g1 - w) > 1e-6) {
            alpha = std::max(opacity, std::min(1.0, (g - w) / (g1 - w)));
        }
    }
    return QColor::fromRgbF(static_cast<float>(clamped[0]), static_cast<float>(clamped[1]),
                            static_cast<float>(clamped[2]), static_cast<float>(alpha));
}

QColor openGlassSurface(const QColor& surface, double opacity, double backdropLuminance, double worstLuminance,
                        const QColor& text, const QColor& muted, double share)
{
    if (!surface.isValid() || opacity >= 1 || opacity <= 0 || backdropLuminance < 0 || worstLuminance < 0
        || !text.isValid() || !muted.isValid()) {
        return glassSurface(surface, opacity, backdropLuminance);
    }
    // Over a backdrop gray w, a channel shows a * (s + d) + (1 - a) * w. The
    // glass shows the gray g of the surface moved a part k toward the mean
    // backdrop gray: d = (g + k * (w - g) - a * g - (1 - a) * w) / a. Over the
    // worst backdrop the gray moves by (1 - a) * (worst - w) more.
    const auto contrastWith = [](const QColor& c, double gray) {
        const double lc = ThemeCore::srgbLuminance(c.redF(), c.greenF(), c.blueF());
        const double lg = toLinear(std::clamp(gray, 0.0, 1.0));
        return (std::max(lc, lg) + 0.05) / (std::min(lc, lg) + 0.05);
    };
    const double a = opacity;
    const double g = toGamma(ThemeCore::srgbLuminance(surface.redF(), surface.greenF(), surface.blueF()));
    const double w = toGamma(std::min(1.0, backdropLuminance));
    // A mean beyond the worst part (a few white pixels on black) is worse.
    const bool lightText = ThemeCore::srgbLuminance(text.redF(), text.greenF(), text.blueF())
        > ThemeCore::srgbLuminance(surface.redF(), surface.greenF(), surface.blueF());
    const double worst = toGamma(std::min(
        1.0, lightText ? std::max(worstLuminance, backdropLuminance) : std::min(worstLuminance, backdropLuminance)));
    std::array<double, 3> best{surface.redF(), surface.greenF(), surface.blueF()};
    bool found = false;
    constexpr int kSteps = 60;
    for (int i = 0; i <= kSteps; ++i) {
        const double k = share * i / kSteps;
        const double d = (g + k * (w - g) - a * g - (1 - a) * w) / a;
        std::array<double, 3> shifted{std::clamp(surface.redF() + d, 0.0, 1.0),
                                      std::clamp(surface.greenF() + d, 0.0, 1.0),
                                      std::clamp(surface.blueF() + d, 0.0, 1.0)};
        const double gs = toGamma(ThemeCore::srgbLuminance(shifted[0], shifted[1], shifted[2]));
        const double seen = a * gs + (1 - a) * worst;
        if (contrastWith(text, seen) >= 4.7 && contrastWith(muted, seen) >= 4.7) {
            best = shifted;
            found = true;
        }
    }
    if (!found) {
        // No share passes: the glass keeps the lightness of the surface and
        // becomes more opaque until the text passes over the worst backdrop.
        constexpr int kOpacitySteps = 20;
        for (int i = 0; i < kOpacitySteps; ++i) {
            const QColor glass = glassSurface(surface, opacity + (1 - opacity) * i / kOpacitySteps, backdropLuminance);
            const double ga = glass.alphaF();
            const double seen =
                ga * toGamma(ThemeCore::srgbLuminance(glass.redF(), glass.greenF(), glass.blueF())) + (1 - ga) * worst;
            if (contrastWith(text, seen) >= 4.7 && contrastWith(muted, seen) >= 4.7) {
                return glass;
            }
        }
        QColor opaque = surface;
        opaque.setAlphaF(1);
        return opaque;
    }
    return QColor::fromRgbF(static_cast<float>(best[0]), static_cast<float>(best[1]), static_cast<float>(best[2]),
                            static_cast<float>(a));
}

} // namespace PhosphorTheme::WallpaperScheme
