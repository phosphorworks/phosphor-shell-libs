// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <PhosphorTheme/phosphortheme_export.h>
#include <QColor>
#include <QList>
#include <QVariantMap>

namespace PhosphorTheme {
// The colors of the shell. roles() is the one source: the roles of Material
// (matugen's names, such as surface_container and primary) and the four
// brand_stop_N, for the appearance settings. Phosphor.Design's Theme takes the
// same map as its palette. A ShellPalette is a view of those roles with the
// grounds that Theme gives them, so that a shell surface and a Phosphor.Design
// component show the same colors. The QML surfaces read it as `Appearance`.
struct PHOSPHORTHEME_EXPORT ShellPalette
{
    QColor surface; // Theme.surface
    QColor card; // Theme.card
    QColor recess; // Theme.desktop
    QColor text; // Theme.text
    QColor muted; // Theme.muted
    QColor outline;
    QColor accent; // Theme.accent, the primary role
    // Theme.spectrum, or for the default palette the four brand colors of the
    // mode: a mark in one of them is readable on the grounds of that mode.
    QList<QColor> stops;
    // The four colors that can be the accent, in the order of accentNames().
    QList<QColor> accents;
    qreal opacity = 1;
    // The surface of a translucent shell surface: `surface` at `opacity`. With
    // the wallpaper palette and a wallpaper of known luminance, it is
    // WallpaperScheme::openGlassSurface(), which lets the wallpaper show
    // through as far as the text stays readable.
    QColor glass;
    static QVariantMap roles(const QVariantMap& settings);
    // True when the colors of the shell follow the wallpaper: only the
    // wallpaper palette does.
    static bool followsWallpaper(const QVariantMap& settings);
    // True when the surfaceTint setting changes the grounds: the wallpaper
    // palette has current roles of a scheme that is not gray (neutral and
    // monochrome keep their gray grounds) and a key color with a hue.
    static bool surfaceTintApplies(const QVariantMap& settings);
    static ShellPalette fromRoles(const QVariantMap& roles, const QString& palette, const QString& material);
    static ShellPalette fromSettings(const QVariantMap& settings);
    // The same, from the roles that roles(settings) gave: a caller that has
    // them does not compute them again.
    static ShellPalette fromSettings(const QVariantMap& settings, const QVariantMap& roles);
    static QString brandStopName(int index);
    // True when text on `ground` is dark: its WCAG luminance is 0.5 or more.
    // Phosphor.Design's Theme decides `dark` from the background role with
    // the same test.
    static bool isLightGround(const QColor& ground);
    // The WCAG contrast of two opaque colors, from 1 to 21.
    static double contrast(const QColor& a, const QColor& b);
    // `tokens` with the four brand_stop_N that it does not have: primary,
    // secondary, tertiary and source_color, readable on its grounds. The
    // spectrum of a palette is a part of the palette.
    static QVariantMap withSpectrum(const QVariantMap& tokens);
    // The format of a library palette. Format 2 reads the light grounds one
    // step higher: the window is surface_container, the sidebar
    // surface_container_high, the card surface and the field
    // surface_container_highest.
    static constexpr int LibraryPaletteFormat = 2;
    // True when `format` (a stored setting or the "format" of a palette file)
    // is a number of the current format or later. A missing or other value is
    // format 1.
    static bool isCurrentLibraryFormat(const QVariant& format);
    // A light palette of format 1 rewritten as format 2: each ground keeps
    // the color that it showed, and so do the text roles that format 1 made
    // from them. A dark palette stays as it is. The result has at most
    // MaxPaletteTokens tokens. It is not idempotent: call it only for a
    // palette of format 1.
    [[nodiscard]] static QVariantMap migrateLightLadder(QVariantMap tokens);
    // The names of the setting "accent", as Theme.accentName of
    // Phosphor.Design has them. Each is a place in `accents`: the first is the
    // own primary color of the palette.
    static QStringList accentNames();
    // The palettes that the shell has beside its default one, as values of the
    // setting "palette". Each has a dark and a light mode.
    static QStringList includedPalettes();
    // True for an included palette that is made for the light mode.
    static bool isLightPalette(const QString& id);
    QVariantMap toVariant() const;
    QColor windowColor(int index) const;
};
}
