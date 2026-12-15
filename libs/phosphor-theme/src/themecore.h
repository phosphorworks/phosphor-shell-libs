// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

// Internal QObject-free routines for phosphor-theme: single-pass template
// placeholder scanning, zero-allocation color formatting, WCAG contrast math,
// and settings token validators.

#include <QStringView>

#include <cstdint>

namespace PhosphorTheme::ThemeCore {

struct PlaceholderSpan
{
    qsizetype start = 0;
    qsizetype end = 0;
    QStringView name;
    QStringView field;
};

enum class ColorField : uint8_t {
    Hex,
    Hexa,
    Red,
    Green,
    Blue,
    Alpha,
    Rgb,
    Rgba,
    Unknown,
};

struct RgbF
{
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

// Finds the next placeholder matching:
//   \{\{\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:\.\s*([A-Za-z]+))?\s*\}\}
// using ASCII whitespace semantics. Returns false when no placeholder remains.
[[nodiscard]] bool findNextPlaceholder(QStringView source, qsizetype from, PlaceholderSpan& out) noexcept;

// Classifies an optional dot-field name without allocating.
[[nodiscard]] ColorField parseColorField(QStringView field) noexcept;

// Formats an ARGB32 color + alphaF (0.0..1.0) into a stack UTF-16 buffer.
// Unknown fields format as Hex ("#RRGGBB"). Returns the number of char16_t
// units written.
[[nodiscard]] qsizetype formatColorField(uint32_t argb, float alphaF, ColorField field, char16_t (&out)[48]) noexcept;

// Exact WCAG 2.x relative luminance for sRGB channels in [0, 1].
[[nodiscard]] double srgbChannelLinear(double channel) noexcept;
[[nodiscard]] double srgbLuminance(double r, double g, double b) noexcept;

// Standard HSL ([0, 1] or h < 0 for achromatic) to sRGB ([0, 1]).
[[nodiscard]] RgbF hslToRgb(double hue, double saturation, double lightness) noexcept;

// Adjusts lightness in up to 40 steps of 0.02 until WCAG contrast against all
// three precomputed background luminances reaches >= 4.5. Falls back to black
// (light mode) or white (dark mode) if no step satisfies the ratio.
[[nodiscard]] RgbF readableOnBackgrounds(double hue, double saturation, double seedLightness, const double (&bgLum)[3],
                                         bool light) noexcept;

// Zero-allocation settings validators matching AppearanceStore's schema rules.
[[nodiscard]] bool isValidPaletteTokenName(QStringView name) noexcept;
[[nodiscard]] bool isValidGpuId(QStringView id) noexcept;
[[nodiscard]] bool isValidBarWidgetId(QStringView id) noexcept;
[[nodiscard]] bool isValidTrayPreferenceKey(QStringView key) noexcept;
[[nodiscard]] bool isPrintableLimited(QStringView text, qsizetype maxLen) noexcept;

} // namespace PhosphorTheme::ThemeCore
