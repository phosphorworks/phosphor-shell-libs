// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <PhosphorTheme/phosphortheme_export.h>
#include <QColor>
#include <QStringList>
#include <QVariantMap>

class QImage;

namespace PhosphorTheme {
// How the shell makes a palette from a wallpaper: the scheme type that it
// asks matugen for, the tint of the grounds, and the correction of a
// translucent surface for the wallpaper behind it.
namespace WallpaperScheme {

// What the shell measures on a wallpaper.
struct Traits
{
    // Hasler and Süsstrunk's colorfulness M (0 for a gray picture, about
    // 15 "slightly", 33 "moderately", 59 "quite" and 109 "extremely" colorful).
    double colorfulness = 0;
    // The mean relative luminance (0 black, 1 white).
    double luminance = 0;
};
PHOSPHORTHEME_EXPORT Traits measure(const QImage& image);

// The wallpaper that the palette follows: the one for every screen, else the
// first one that a screen has. Empty when there is none.
PHOSPHORTHEME_EXPORT QString primaryWallpaper(const QVariantMap& settings);
// The mean luminance of primaryWallpaper() that `wallpaperTraits` holds, or
// -1 when the traits are of another wallpaper or missing.
PHOSPHORTHEME_EXPORT double backdropLuminance(const QVariantMap& settings);

// The choices of the scheme type setting: "auto", then the scheme types of
// matugen without their "scheme-" prefix.
PHOSPHORTHEME_EXPORT const QStringList& types();
// The scheme type that `setting` names. "auto" chooses from the
// colorfulness: "neutral" for a picture that is almost gray, "content" for a
// muted picture (the palette keeps its few colors) and "tonal-spot" for the
// others.
PHOSPHORTHEME_EXPORT QString resolveType(const QString& setting, double colorfulness);

// The levels of the surface tint setting: "off", "low", "medium", "high".
PHOSPHORTHEME_EXPORT const QStringList& tintLevels();
// The ground roles that the tint changes: background, surface and the
// surface containers.
PHOSPHORTHEME_EXPORT const QStringList& groundRoles();
// `color` with its chroma scaled for `level` at the same CIELAB lightness,
// so its luminance (and every contrast with it) stays the same. "off" makes
// it gray, "low" keeps it, "medium" and "high" multiply the chroma by 2 and
// 3, up to a CIELAB chroma of 10 and 16 (a ground that has more keeps it).
// The chroma stops at the edge of sRGB.
PHOSPHORTHEME_EXPORT QColor tint(const QColor& color, const QString& level);
// `roles` with tint() applied to each of groundRoles().
PHOSPHORTHEME_EXPORT QVariantMap tintGrounds(const QVariantMap& roles, const QString& level);

// A translucent surface for a backdrop of `backdropLuminance`: the same color
// with its lightness moved so that the surface over that backdrop shows the
// lightness of the opaque surface. Text keeps its contrast over a light and
// a dark wallpaper. Where white or black stops the shift, the surface becomes
// more opaque instead. A backdrop luminance below 0 (not known) returns
// `surface` at `opacity`. An opacity of 1 returns `surface`, and an opacity of
// 0 or less returns `surface` with alpha 0.
PHOSPHORTHEME_EXPORT QColor glassSurface(const QColor& surface, double opacity, double backdropLuminance);

} // namespace WallpaperScheme
} // namespace PhosphorTheme
