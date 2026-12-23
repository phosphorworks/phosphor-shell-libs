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
    // The mean OKLab chroma of the pixels: 0 for a gray picture. Unlike the
    // colorfulness, it stays high for a dark picture that has color.
    double chroma = 0;
    // The relative luminance of the darkest and the lightest pixels: the
    // 1st and the 99th percentiles.
    double luminanceLow = 0;
    double luminanceHigh = 0;
};
PHOSPHORTHEME_EXPORT Traits measure(const QImage& image);

// The wallpaper that the palette follows: the one that the screen
// `paletteScreen` shows, or empty when that screen shows none. Without that
// setting, the one for every screen, else the first one that a screen has.
PHOSPHORTHEME_EXPORT QString primaryWallpaper(const QVariantMap& settings);
// The mean luminance of primaryWallpaper() that `wallpaperTraits` holds, or
// -1 when the traits are of another wallpaper or missing.
PHOSPHORTHEME_EXPORT double backdropLuminance(const QVariantMap& settings);
// The 1st and the 99th percentile luminance of primaryWallpaper() that
// `wallpaperTraits` holds, or -1 when they are not known.
PHOSPHORTHEME_EXPORT double backdropLuminanceLow(const QVariantMap& settings);
PHOSPHORTHEME_EXPORT double backdropLuminanceHigh(const QVariantMap& settings);

// The choices of the scheme type setting: "auto", then the scheme types of
// matugen without their "scheme-" prefix.
PHOSPHORTHEME_EXPORT const QStringList& types();
// The scheme type that `setting` names. "auto" chooses from the
// colorfulness and the chroma: "neutral" only for a gray picture (a chroma
// below 0.015), "content" for a colorfulness below 33 and a chroma of 0.035
// or more, and "tonal-spot" for the others. A picture with a little color,
// such as a dark navy one, is tonal-spot: content would give it gray grounds,
// as its neutral chroma is the source chroma / 8. A chroma below 0 (not
// known) chooses from the colorfulness alone.
PHOSPHORTHEME_EXPORT QString resolveType(const QString& setting, double colorfulness, double chroma = -1);

// The levels of the surface tint setting: "off", "low", "medium", "high".
PHOSPHORTHEME_EXPORT const QStringList& tintLevels();
// The ground roles that the tint changes: background, surface and the
// surface containers.
PHOSPHORTHEME_EXPORT const QStringList& groundRoles();
// True for a valid color with no hue that the eye can see (a CIELAB chroma
// below 1), such as the key color of a gray picture.
PHOSPHORTHEME_EXPORT bool isGray(const QColor& color);
// `color` with its chroma changed for `level` at the same CIELAB lightness,
// so its luminance (and every contrast with it) stays the same. "off" makes
// it gray and "low" keeps it. "medium" and "high" give it the hue of
// `source` and a CIELAB chroma of the source chroma (12 at least, 30 at
// most), up to 0.85 and 1.0 of the most that sRGB has at that lightness and
// hue. A ground that has more keeps it. A gray source changes nothing. With
// no valid source, the chroma keeps its hue and is multiplied by 2 and 3, up
// to 10 and 16.
PHOSPHORTHEME_EXPORT QColor tint(const QColor& color, const QString& level, const QColor& source = {});
// `roles` with tint() applied to each of groundRoles(), with the
// `source_color` role as the source.
PHOSPHORTHEME_EXPORT QVariantMap tintGrounds(const QVariantMap& roles, const QString& level);

// A translucent surface for a backdrop of `backdropLuminance`: the same color
// with its lightness moved so that the surface over that backdrop shows the
// lightness of the opaque surface. Text keeps its contrast over a light and
// a dark wallpaper. Where white or black stops the shift, the surface becomes
// more opaque instead. A backdrop luminance below 0 (not known) returns
// `surface` at `opacity`. An opacity of 1 returns `surface`, and an opacity of
// 0 or less returns `surface` with alpha 0.
PHOSPHORTHEME_EXPORT QColor glassSurface(const QColor& surface, double opacity, double backdropLuminance);
// A translucent surface that lets the backdrop show through: over a backdrop
// of `backdropLuminance` it shows the lightness of the opaque surface moved
// a part k toward the backdrop. k is the largest of 0 to `share` with which
// `text` and `muted` keep 4.7 to 1 over the worst backdrop, `worstLuminance`
// (the lightest pixels behind light text, the darkest behind dark text), or
// over the mean backdrop when it is worse.
// When no k passes, the glass keeps the lightness of the surface and becomes
// more opaque until the text passes. With no worst luminance (below 0) it is
// glassSurface() above. Phosphor.Design's Theme.openGlassSurface() has the
// same steps and bounds: change the two together.
PHOSPHORTHEME_EXPORT QColor openGlassSurface(const QColor& surface, double opacity, double backdropLuminance,
                                             double worstLuminance, const QColor& text, const QColor& muted,
                                             double share);

} // namespace WallpaperScheme
} // namespace PhosphorTheme
