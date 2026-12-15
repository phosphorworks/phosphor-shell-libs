// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/ShellPalette.h>

#include "themecore.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace PhosphorTheme {

namespace {

QColor readableColor(const QColor& seed, const double (&bgLum)[3], bool light)
{
    const ThemeCore::RgbF rgb = ThemeCore::readableOnBackgrounds(static_cast<double>(seed.hslHueF()),
                                                                 static_cast<double>(seed.hslSaturationF()),
                                                                 static_cast<double>(seed.lightnessF()), bgLum, light);
    return QColor::fromRgbF(static_cast<float>(rgb.r), static_cast<float>(rgb.g), static_cast<float>(rgb.b));
}

void computeBackgroundLuminances(const ShellPalette& p, double (&out)[3]) noexcept
{
    out[0] = ThemeCore::srgbLuminance(p.surface.redF(), p.surface.greenF(), p.surface.blueF());
    out[1] = ThemeCore::srgbLuminance(p.card.redF(), p.card.greenF(), p.card.blueF());
    out[2] = ThemeCore::srgbLuminance(p.recess.redF(), p.recess.greenF(), p.recess.blueF());
}

void tintWallpaper(ShellPalette& p, const QVariantMap& settings, const QString& material)
{
    const auto colors = settings.value(QStringLiteral("wallpaperColors")).toList();
    if (colors.size() != 4) {
        return;
    }
    const QColor seed(colors.first().toString());
    if (!seed.isValid()) {
        return;
    }
    const bool light = material == QLatin1String("light");
    const qreal hue = std::max<qreal>(qreal(0), seed.hslHueF());
    const qreal saturation = std::min<qreal>(qreal(0.38), seed.hslSaturationF() * 1.15);
    const auto tone = [hue, saturation](qreal level, qreal scale = 1) {
        return QColor::fromHslF(static_cast<float>(hue), static_cast<float>(saturation * scale),
                                static_cast<float>(level));
    };
    p.surface = tone(light ? 0.952 : 0.135);
    p.card = tone(light ? 0.885 : 0.205, 0.86);
    p.recess = tone(light ? 0.916 : 0.085, 0.8);
    double bgLum[3];
    computeBackgroundLuminances(p, bgLum);
    p.text = readableColor(tone(light ? 0.145 : 0.945, 0.6), bgLum, light);
    p.muted = readableColor(tone(light ? 0.355 : 0.715, 0.65), bgLum, light);
    p.outline = tone(light ? 0.28 : 0.76, 0.7);
    p.outline.setAlpha(light ? 48 : 43);
    p.opacity = material == QLatin1String("solid") ? 1.0 : light ? 0.96 : 0.95;
    p.stops.clear();
    p.stops.reserve(4);
    for (const auto& color : colors) {
        p.stops.append(readableColor(QColor(color.toString()), bgLum, light));
    }
}

void applyLibraryPalette(ShellPalette& p, const QVariantMap& settings)
{
    const auto tokens = settings.value(QStringLiteral("libraryPalette")).toMap();
    const auto color = [&tokens](const QString& key, const QColor& fallback) {
        const auto it = tokens.constFind(key);
        if (it == tokens.constEnd()) {
            return fallback;
        }
        const QColor value(it.value().toString());
        return value.isValid() ? value : fallback;
    };

    static const QString kSurface = QStringLiteral("surface");
    static const QString kSurfaceContainerHigh = QStringLiteral("surface_container_high");
    static const QString kSurfaceContainer = QStringLiteral("surface_container");
    static const QString kBackground = QStringLiteral("background");
    static const QString kOnSurface = QStringLiteral("on_surface");
    static const QString kOnSurfaceVariant = QStringLiteral("on_surface_variant");
    static const QString kOutline = QStringLiteral("outline");
    static const std::array<QString, 4> kBrand{
        QStringLiteral("brand_stop_0"),
        QStringLiteral("brand_stop_1"),
        QStringLiteral("brand_stop_2"),
        QStringLiteral("brand_stop_3"),
    };
    static const std::array<QString, 4> kAccents{
        QStringLiteral("primary"),
        QStringLiteral("secondary"),
        QStringLiteral("tertiary"),
        QStringLiteral("primary"),
    };

    p.surface = color(kSurface, p.surface);
    p.card = color(kSurfaceContainerHigh, color(kSurfaceContainer, p.card));
    p.recess = color(kBackground, p.recess);
    double bgLum[3];
    computeBackgroundLuminances(p, bgLum);
    const bool light = bgLum[0] > 0.35;
    p.text = readableColor(color(kOnSurface, p.text), bgLum, light);
    p.muted = readableColor(color(kOnSurfaceVariant, p.muted), bgLum, light);
    p.outline = color(kOutline, p.outline);
    p.outline.setAlphaF(light ? 0.24f : 0.2f);
    for (int i = 0; i < 4; ++i) {
        p.stops[i] = readableColor(
            color(kBrand[static_cast<std::size_t>(i)], color(kAccents[static_cast<std::size_t>(i)], p.stops[i])), bgLum,
            light);
    }
}

} // namespace

ShellPalette ShellPalette::fromSettings(const QVariantMap& settings)
{
    const QString material = settings.value(QStringLiteral("material")).toString();
    const QString palette = settings.value(QStringLiteral("palette")).toString();
    const bool light = material == QLatin1String("light");
    const bool ember = palette == QLatin1String("ember");
    const bool wallpaper = palette == QLatin1String("wallpaper");

    ShellPalette p;
    p.surface = QColor::fromRgba(light ? 0xFFEEF2FAu : ember ? 0xFF272620u : wallpaper ? 0xFF222338u : 0xFF101D32u);
    p.card = QColor::fromRgba(light ? 0xFFDCE3EFu : ember ? 0xFF403C32u : wallpaper ? 0xFF39394Fu : 0xFF23314Au);
    p.recess = QColor::fromRgba(light ? 0xFFE1E8F4u : ember ? 0xFF1C1E1Bu : wallpaper ? 0xFF181B2Bu : 0xFF0B1528u);
    p.text = QColor::fromRgba(light ? 0xFF172740u : ember ? 0xFFEEE9DCu : 0xFFE8EEF9u);
    p.muted = QColor::fromRgba(light ? 0xFF4D607Au : ember ? 0xFFB6B1A4u : 0xFF97A8C0u);
    p.outline = QColor::fromRgba(light ? 0x28234064u : 0x1CB4C8F1u);
    p.opacity = light                        ? 0.93
        : material == QLatin1String("glass") ? (palette == QLatin1String("spectrum") ? 0.95 : 0.93)
                                             : 1.0;

    static constexpr std::array<uint32_t, 4> kEmberLight{0xFF856127u, 0xFF8B5A34u, 0xFF9D4E2Fu, 0xFF984350u};
    static constexpr std::array<uint32_t, 4> kEmberDark{0xFFE8C988u, 0xFFD4B08Au, 0xFFD3906Cu, 0xFFD27B83u};
    static constexpr std::array<uint32_t, 4> kWallpaperLight{0xFF49739Du, 0xFF6C63AAu, 0xFFA2577Du, 0xFF955A39u};
    static constexpr std::array<uint32_t, 4> kWallpaperDark{0xFF93B6DBu, 0xFFAEACE6u, 0xFFDB9AB4u, 0xFFEABB9Cu};
    static constexpr std::array<uint32_t, 4> kSpectrumLight{0xFF137B91u, 0xFF3567B3u, 0xFF8154A8u, 0xFFA34E76u};
    static constexpr std::array<uint32_t, 4> kSpectrumDark{0xFF41D4E8u, 0xFF6E9CFDu, 0xFFB68AEEu, 0xFFF390B3u};

    const auto& stopArgb = ember ? (light ? kEmberLight : kEmberDark)
        : wallpaper              ? (light ? kWallpaperLight : kWallpaperDark)
                                 : (light ? kSpectrumLight : kSpectrumDark);
    p.stops.reserve(4);
    for (const uint32_t argb : stopArgb) {
        p.stops.append(QColor::fromRgba(argb));
    }

    if (wallpaper) {
        tintWallpaper(p, settings, material);
    } else if (palette == QLatin1String("library")) {
        applyLibraryPalette(p, settings);
    }
    return p;
}

QVariantMap ShellPalette::toVariant() const
{
    QVariantList colors;
    colors.reserve(stops.size());
    for (const auto& color : stops) {
        colors.append(color);
    }
    return {{QStringLiteral("surface"), surface}, {QStringLiteral("card"), card},
            {QStringLiteral("recess"), recess},   {QStringLiteral("text"), text},
            {QStringLiteral("muted"), muted},     {QStringLiteral("outline"), outline},
            {QStringLiteral("opacity"), opacity}, {QStringLiteral("stops"), colors}};
}

QColor ShellPalette::windowColor(int index) const
{
    constexpr std::array<int, 4> order{0, 2, 3, 1};
    return stops.at(order.at(static_cast<std::size_t>(std::max(0, index)) % order.size()));
}

} // namespace PhosphorTheme
