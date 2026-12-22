// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/WallpaperScheme.h>

#include "themecore.h"

#include <QImage>

#include <algorithm>
#include <array>
#include <cmath>

namespace PhosphorTheme::WallpaperScheme {

namespace {

// Hasler and Süsstrunk, "Measuring colourfulness in natural images" (2003):
// below 15 a picture is "not colorful", below 33 "slightly colorful".
constexpr double kNeutralColorfulness = 15;
constexpr double kContentColorfulness = 33;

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
    const qsizetype count = qsizetype(image.width()) * image.height();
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
            sumY += ThemeCore::srgbLuminance(r / 255.0, g / 255.0, b / 255.0);
        }
    }
    const double n = static_cast<double>(count);
    const double meanRg = sumRg / n;
    const double meanYb = sumYb / n;
    const double varRg = std::max(0.0, sumRg2 / n - meanRg * meanRg);
    const double varYb = std::max(0.0, sumYb2 / n - meanYb * meanYb);
    traits.colorfulness = std::sqrt(varRg + varYb) + 0.3 * std::hypot(meanRg, meanYb);
    traits.luminance = sumY / n;
    return traits;
}

QString primaryWallpaper(const QVariantMap& settings)
{
    const auto wallpapers = settings.value(QStringLiteral("wallpapers")).toMap();
    const auto all = wallpapers.constFind(QString());
    const auto chosen = all != wallpapers.constEnd() ? all : wallpapers.constBegin();
    return chosen == wallpapers.constEnd() ? QString()
                                           : chosen.value().toMap().value(QStringLiteral("path")).toString();
}

double backdropLuminance(const QVariantMap& settings)
{
    const auto traits = settings.value(QStringLiteral("wallpaperTraits")).toMap();
    const QString path = primaryWallpaper(settings);
    if (path.isEmpty() || traits.value(QStringLiteral("path")).toString() != path) {
        return -1;
    }
    return traits.value(QStringLiteral("luminance"), -1.0).toDouble();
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

QString resolveType(const QString& setting, double colorfulness)
{
    if (setting != QLatin1String("auto") && types().contains(setting)) {
        return setting;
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

QColor tint(const QColor& color, const QString& level)
{
    if (!color.isValid() || level == QLatin1String("low") || !tintLevels().contains(level)) {
        return color;
    }
    const Lab lab = toLab(color);
    const double chroma = std::hypot(lab.a, lab.b);
    double scale = 0;
    if (level != QLatin1String("off")) {
        if (chroma < 1e-6) {
            return color;
        }
        const bool medium = level == QLatin1String("medium");
        const double factor = medium ? 2.0 : 3.0;
        const double cap = medium ? 10.0 : 16.0;
        scale = std::min(factor * chroma, std::max(chroma, cap)) / chroma;
    }
    const auto at = [&lab](double s) {
        return linearRgb({lab.l, lab.a * s, lab.b * s});
    };
    // Only the lightness of a gray is sure to be in gamut. Find the largest
    // scale up to the wanted one that is.
    if (!inGamut(at(scale))) {
        double low = 0;
        double high = scale;
        for (int i = 0; i < 30; ++i) {
            const double middle = (low + high) / 2;
            (inGamut(at(middle)) ? low : high) = middle;
        }
        scale = low;
    }
    return fromLinear(at(scale), color.alphaF());
}

QVariantMap tintGrounds(const QVariantMap& roles, const QString& level)
{
    QVariantMap r = roles;
    for (const QString& name : groundRoles()) {
        const auto it = r.find(name);
        if (it == r.end()) {
            continue;
        }
        const QColor c =
            it.value().typeId() == QMetaType::QColor ? it.value().value<QColor>() : QColor(it.value().toString());
        if (c.isValid()) {
            it.value() = tint(c, level);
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

} // namespace PhosphorTheme::WallpaperScheme
