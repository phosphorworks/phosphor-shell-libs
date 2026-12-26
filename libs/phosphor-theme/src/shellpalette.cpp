// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/WallpaperScheme.h>

#include "themecore.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace PhosphorTheme {

namespace {

// The colors that a built-in palette starts from: three grounds, two text
// colors, an outline and the four stops. roles() turns them into the roles of
// Material, which are the one source of every shell color.
struct Base
{
    QColor surface;
    QColor card;
    QColor recess;
    QColor text;
    QColor muted;
    QColor outline;
    QList<QColor> stops;
};

QColor readableColor(const QColor& seed, const double (&bgLum)[3], bool light)
{
    const ThemeCore::RgbF rgb = ThemeCore::readableOnBackgrounds(static_cast<double>(seed.hslHueF()),
                                                                 static_cast<double>(seed.hslSaturationF()),
                                                                 static_cast<double>(seed.lightnessF()), bgLum, light);
    return QColor::fromRgbF(static_cast<float>(rgb.r), static_cast<float>(rgb.g), static_cast<float>(rgb.b));
}

double luminance(const QColor& c) noexcept
{
    return ThemeCore::srgbLuminance(c.redF(), c.greenF(), c.blueF());
}

QColor blend(const QColor& a, const QColor& b, double t)
{
    const auto mix = [t](float x, float y) {
        return static_cast<float>(x + (y - x) * t);
    };
    return QColor::fromRgbF(mix(a.redF(), b.redF()), mix(a.greenF(), b.greenF()), mix(a.blueF(), b.blueF()));
}

void backgroundLuminances(const Base& b, double (&out)[3]) noexcept
{
    out[0] = luminance(b.surface);
    out[1] = luminance(b.card);
    out[2] = luminance(b.recess);
}

void tintWallpaper(Base& b, const QVariantMap& settings, bool light)
{
    const auto colors = settings.value(QStringLiteral("wallpaperColors")).toList();
    if (colors.size() != 4) {
        return;
    }
    const QColor seed(colors.first().toString());
    if (!seed.isValid()) {
        return;
    }
    const qreal hue = std::max<qreal>(qreal(0), seed.hslHueF());
    const qreal saturation = std::min<qreal>(qreal(0.38), seed.hslSaturationF() * 1.15);
    const auto tone = [hue, saturation](qreal level, qreal scale = 1) {
        return QColor::fromHslF(static_cast<float>(hue), static_cast<float>(saturation * scale),
                                static_cast<float>(level));
    };
    b.surface = tone(light ? 0.952 : 0.135);
    b.card = tone(light ? 0.885 : 0.205, 0.86);
    b.recess = tone(light ? 0.916 : 0.085, 0.8);
    double bgLum[3];
    backgroundLuminances(b, bgLum);
    b.text = readableColor(tone(light ? 0.145 : 0.945, 0.6), bgLum, light);
    b.muted = readableColor(tone(light ? 0.355 : 0.715, 0.65), bgLum, light);
    b.outline = tone(light ? 0.28 : 0.76, 0.7);
    b.stops.clear();
    for (const auto& color : colors) {
        b.stops.append(readableColor(QColor(color.toString()), bgLum, light));
    }
}

// An included palette: its grounds, its text and its four accents in each mode.
// `brand` is the four colors that name the palette, the same in the two modes.
// The accents are the secondary, the primary and the tertiary role.
struct IncludedMode
{
    uint32_t surface;
    uint32_t card;
    uint32_t recess;
    uint32_t text;
    uint32_t muted;
    std::array<uint32_t, 3> accents;
};
struct IncludedPalette
{
    const char* id;
    bool light; // the mode that the palette is made for
    std::array<uint32_t, 4> brand;
    IncludedMode darkMode;
    IncludedMode lightMode;
};

constexpr std::array<IncludedPalette, 4> kIncluded{{
    {"midnight",
     false,
     {0xFF22D3EEu, 0xFF3B82F6u, 0xFFA855F7u, 0xFFF43F5Eu},
     {0xFF141821u, 0xFF1D2330u, 0xFF0E1118u, 0xFFE6EDFFu, 0xFF9AA8BDu, {0xFF22D3EEu, 0xFF3B82F6u, 0xFFA855F7u}},
     {0xFFF1F3F8u, 0xFFFBFCFEu, 0xFFDDE2ECu, 0xFF141821u, 0xFF4B566Bu, {0xFF0E7490u, 0xFF2563EBu, 0xFF9333EAu}}},
    {"ember-bright",
     false,
     {0xFFF59E0Bu, 0xFFF97316u, 0xFFEF4444u, 0xFFF43F5Eu},
     {0xFF1C1514u, 0xFF281E1Cu, 0xFF130E0Du, 0xFFF3E9E4u, 0xFFB8A59Eu, {0xFFF59E0Bu, 0xFFF97316u, 0xFFEF4444u}},
     {0xFFFAF4F1u, 0xFFFFFCFAu, 0xFFEDE1DBu, 0xFF2A1C18u, 0xFF6B544Cu, {0xFF92580Au, 0xFFC2410Cu, 0xFFB91C1Cu}}},
    {"paper",
     true,
     {0xFF0EA5E9u, 0xFF2563EBu, 0xFF7C3AEDu, 0xFFE11D48u},
     {0xFF14181Fu, 0xFF1E242Eu, 0xFF0D1015u, 0xFFEEF2F8u, 0xFFA0ABBCu, {0xFF38BDF8u, 0xFF5B93F8u, 0xFFA78BFAu}},
     {0xFFF3F5F8u, 0xFFFFFFFFu, 0xFFDFE4ECu, 0xFF15202Eu, 0xFF4C5A6Eu, {0xFF0369A1u, 0xFF2563EBu, 0xFF7C3AEDu}}},
    {"fjord",
     false,
     {0xFF14B8A6u, 0xFF0EA5E9u, 0xFF6366F1u, 0xFF8B5CF6u},
     {0xFF121A1Eu, 0xFF1A252Bu, 0xFF0B1114u, 0xFFE4EEF1u, 0xFF97AAB2u, {0xFF14B8A6u, 0xFF0EA5E9u, 0xFF6366F1u}},
     {0xFFF0F5F7u, 0xFFFBFDFEu, 0xFFDAE4E8u, 0xFF12222Au, 0xFF455B66u, {0xFF0F766Eu, 0xFF0369A1u, 0xFF4F46E5u}}},
}};

const IncludedPalette* includedPalette(const QString& id)
{
    const auto it = std::find_if(kIncluded.cbegin(), kIncluded.cend(), [&id](const IncludedPalette& palette) {
        return id == QLatin1String(palette.id);
    });
    return it == kIncluded.cend() ? nullptr : &*it;
}

// The start of the ember palette, or of the wallpaper palette while no colors
// of the wallpaper are known.
Base builtInBase(const QString& palette, bool light)
{
    const bool wallpaper = palette == QLatin1String("wallpaper");
    Base b;
    b.surface = QColor::fromRgba(light ? 0xFFEEF2FAu : wallpaper ? 0xFF222338u : 0xFF272620u);
    b.card = QColor::fromRgba(light ? 0xFFDCE3EFu : wallpaper ? 0xFF39394Fu : 0xFF403C32u);
    b.recess = QColor::fromRgba(light ? 0xFFE1E8F4u : wallpaper ? 0xFF181B2Bu : 0xFF1C1E1Bu);
    b.text = QColor::fromRgba(light ? 0xFF172740u : wallpaper ? 0xFFE8EEF9u : 0xFFEEE9DCu);
    b.muted = QColor::fromRgba(light ? 0xFF4D607Au : wallpaper ? 0xFF97A8C0u : 0xFFB6B1A4u);
    b.outline = QColor::fromRgba(light ? 0xFF234064u : 0xFFB4C8F1u);

    static constexpr std::array<uint32_t, 4> kEmberLight{0xFF856127u, 0xFF8B5A34u, 0xFF9D4E2Fu, 0xFF984350u};
    static constexpr std::array<uint32_t, 4> kEmberDark{0xFFE8C988u, 0xFFD4B08Au, 0xFFD3906Cu, 0xFFD27B83u};
    static constexpr std::array<uint32_t, 4> kWallpaperLight{0xFF49739Du, 0xFF6C63AAu, 0xFFA2577Du, 0xFF955A39u};
    static constexpr std::array<uint32_t, 4> kWallpaperDark{0xFF93B6DBu, 0xFFAEACE6u, 0xFFDB9AB4u, 0xFFEABB9Cu};
    const auto& stopArgb = wallpaper ? (light ? kWallpaperLight : kWallpaperDark) : (light ? kEmberLight : kEmberDark);
    for (const uint32_t argb : stopArgb) {
        b.stops.append(QColor::fromRgba(argb));
    }
    return b;
}

// The roles of a built-in palette. The grounds keep the order of the theme
// (each ground in front is lighter), so the dark mode and the light mode use
// different roles, as Phosphor.Design's Theme reads them.
QVariantMap rolesFromBase(const Base& b, bool light)
{
    const QColor black(Qt::black);
    const QColor white(Qt::white);
    QVariantMap r;
    if (light) {
        // Each ground of the light mode keeps its color at the role that
        // Theme reads for it now: the window is surface_container, the
        // sidebar surface_container_high, the card surface and the field
        // surface_container_highest. The desktop is surface_dim and the
        // track surface_variant.
        const QColor card = blend(b.surface, white, 0.65);
        r[QStringLiteral("surface_dim")] = b.recess;
        r[QStringLiteral("surface_container_high")] = blend(b.recess, b.surface, 0.5);
        r[QStringLiteral("surface_container")] = b.surface;
        r[QStringLiteral("background")] = b.surface;
        r[QStringLiteral("surface")] = card;
        r[QStringLiteral("surface_bright")] = card;
        r[QStringLiteral("surface_container_low")] = blend(b.surface, card, 0.5);
        r[QStringLiteral("surface_container_lowest")] = blend(card, white, 0.5);
        r[QStringLiteral("surface_container_highest")] = blend(b.surface, b.text, 0.05);
        r[QStringLiteral("surface_variant")] = blend(b.surface, b.text, 0.14);
    } else {
        // Each ground of the dark mode reads the role one step lighter
        // than its name: the surface is surface_container_high.
        r[QStringLiteral("surface_container_lowest")] = blend(b.recess, black, 0.35);
        r[QStringLiteral("background")] = b.recess;
        r[QStringLiteral("surface")] = b.recess;
        r[QStringLiteral("surface_dim")] = b.recess;
        r[QStringLiteral("surface_container_low")] = b.recess;
        r[QStringLiteral("surface_container")] = blend(b.recess, b.surface, 0.5);
        r[QStringLiteral("surface_container_high")] = b.surface;
        r[QStringLiteral("surface_container_highest")] = b.card;
        r[QStringLiteral("surface_bright")] = blend(b.card, b.text, 0.07);
        r[QStringLiteral("surface_variant")] = blend(b.card, b.text, 0.14);
    }
    r[QStringLiteral("on_surface")] = b.text;
    r[QStringLiteral("on_background")] = b.text;
    r[QStringLiteral("on_surface_variant")] = b.muted;
    r[QStringLiteral("outline")] = b.outline;
    // The stops make the accents: stop 1 is the accent, as it was the default
    // accent of the shell, and stop 0 the secondary role, so that the focus of
    // the theme is the first stop.
    r[QStringLiteral("primary")] = b.stops[1];
    r[QStringLiteral("secondary")] = b.stops[0];
    r[QStringLiteral("tertiary")] = b.stops[2];
    r[QStringLiteral("source_color")] = b.stops[0];
    const QColor ink =
        ShellPalette::contrast(b.recess, b.stops[1]) >= ShellPalette::contrast(b.text, b.stops[1]) ? b.recess : b.text;
    r[QStringLiteral("on_primary")] = ink;
    for (int i = 0; i < 4; ++i) {
        r[ShellPalette::brandStopName(i)] = b.stops[i];
    }
    return r;
}

// The roles of the Phosphor palette, which is the brand: the colors that
// Phosphor.Design's Theme has with no palette (Theme.palettes), at the roles
// that Theme reads in each mode. So a panel of the shell has the colors of the
// design, and not colors that are mixed from a few others. Change the two
// together: tst_themesync.qml compares them.
QVariantMap brandRoles(bool light)
{
    struct Color
    {
        const char* role;
        uint32_t argb;
    };
    static constexpr std::array<Color, 30> kDark{{
        {"surface_container_lowest", 0xFF03060Eu},
        {"background", 0xFF050916u},
        {"surface", 0xFF050916u},
        {"surface_dim", 0xFF050916u},
        {"surface_container_low", 0xFF050916u}, // desktop
        {"surface_container", 0xFF060C1Bu}, // sidebar
        {"surface_container_high", 0xFF070F22u}, // surface
        {"surface_container_highest", 0xFF0B1730u}, // card
        {"surface_bright", 0xFF101A36u}, // field
        {"surface_variant", 0xFF18244Au}, // track
        {"on_surface", 0xFFE6EDFFu},
        {"on_background", 0xFFE6EDFFu},
        {"on_surface_variant", 0xFF94A3B8u},
        {"outline", 0xFF94A3B8u},
        {"primary", 0xFF3B82F6u},
        {"secondary", 0xFF22D3EEu},
        {"tertiary", 0xFFA855F7u},
        {"source_color", 0xFF22D3EEu},
        {"on_primary", 0xFF050916u},
        {"error", 0xFFF43F5Eu},
        {"brand_stop_0", 0xFF22D3EEu},
        {"brand_stop_1", 0xFF3B82F6u},
        {"brand_stop_2", 0xFFA855F7u},
        {"brand_stop_3", 0xFFF43F5Eu},
        {"danger", 0xFFF43F5Eu},
        {"success", 0xFF34D399u},
        {"warning", 0xFFFBBF24u},
        {"line", 0x2494A3B8u},
        {"hover", 0x12E6EDFFu},
        {"shade", 0x80000000u},
    }};
    static constexpr std::array<Color, 30> kLight{{
        {"surface_dim", 0xFFDDE4EFu}, // desktop
        {"surface_container_high", 0xFFEEF2F8u}, // sidebar
        {"surface_container", 0xFFF8FAFCu}, // surface
        {"background", 0xFFF8FAFCu},
        {"surface", 0xFFFFFFFFu}, // card
        {"surface_bright", 0xFFFFFFFFu},
        {"surface_container_low", 0xFFFCFDFEu},
        {"surface_container_lowest", 0xFFFFFFFFu},
        {"surface_container_highest", 0xFFEAEFF7u}, // field
        {"surface_variant", 0xFFD3DCEAu}, // track
        {"on_surface", 0xFF0B1730u},
        {"on_background", 0xFF0B1730u},
        {"on_surface_variant", 0xFF4B5A75u},
        {"outline", 0xFF0B1730u},
        {"primary", 0xFF2563EBu},
        {"secondary", 0xFF0E7490u},
        {"tertiary", 0xFF9333EAu},
        {"source_color", 0xFF0E7490u},
        {"on_primary", 0xFFFFFFFFu},
        {"error", 0xFFE11D48u},
        {"brand_stop_0", 0xFF22D3EEu},
        {"brand_stop_1", 0xFF3B82F6u},
        {"brand_stop_2", 0xFFA855F7u},
        {"brand_stop_3", 0xFFF43F5Eu},
        {"danger", 0xFFD80941u},
        {"success", 0xFF027C56u},
        {"warning", 0xFFB15103u},
        {"line", 0x210B1730u},
        {"hover", 0x0F0B1730u},
        {"shade", 0x330B1730u},
    }};
    QVariantMap r;
    for (const Color& color : light ? kLight : kDark) {
        r[QString::fromLatin1(color.role)] = QColor::fromRgba(color.argb);
    }
    return r;
}

QColor roleColor(const QVariantMap& roles, const QString& name)
{
    const auto it = roles.constFind(name);
    if (it == roles.constEnd()) {
        return {};
    }
    return it.value().typeId() == QMetaType::QColor ? it.value().value<QColor>() : QColor(it.value().toString());
}

// The first role of `names` that the palette has.
QColor firstRole(const QVariantMap& roles, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        const QColor c = roleColor(roles, QString::fromLatin1(name));
        if (c.isValid()) {
            return c;
        }
    }
    return {};
}

// `color` when it has 4.5:1 on each of the three grounds (window, card and
// recess). Else it moves toward black or white, whichever passes on all three.
QColor readableOnGrounds(const QColor& color, const std::array<QColor, 3>& grounds)
{
    const bool passes = std::all_of(grounds.cbegin(), grounds.cend(), [&color](const QColor& ground) {
        return ShellPalette::contrast(color, ground) >= 4.5;
    });
    if (passes) {
        return color;
    }
    const double lum[3]{luminance(grounds[0]), luminance(grounds[1]), luminance(grounds[2])};
    const double darkest = std::min({lum[0], lum[1], lum[2]});
    const double lightest = std::max({lum[0], lum[1], lum[2]});
    const bool darkText = (darkest + 0.05) / 0.05 >= 1.05 / (lightest + 0.05);
    return readableColor(color, lum, darkText);
}

// `color` with 4.5:1 on each of the three grounds, by the smallest change of its
// lightness. An accent of the design keeps its hue and stays near its color,
// so that the four accents of a palette stay different.
QColor nearestReadable(const QColor& color, const std::array<QColor, 3>& grounds, bool light)
{
    const auto passes = [&grounds](const QColor& c) {
        return std::all_of(grounds.cbegin(), grounds.cend(), [&c](const QColor& ground) {
            return ShellPalette::contrast(c, ground) >= 4.5;
        });
    };
    for (int step = 0; step <= 100; ++step) {
        const float lightness = std::clamp(color.lightnessF() + (light ? -0.005f : 0.005f) * float(step), 0.0f, 1.0f);
        const QColor next =
            step == 0 ? color : QColor::fromHslF(std::max(0.0f, color.hslHueF()), color.hslSaturationF(), lightness);
        // The contrast counts for the 8-bit color that a file and a style get.
        const QColor shown = QColor::fromRgb(next.rgb());
        if (passes(shown))
            return shown;
    }
    return readableOnGrounds(color, grounds);
}

// The roles of an included palette. The grounds have the steps of a built-in
// palette. The accents are readable as text on each ground.
QVariantMap includedRoles(const IncludedPalette& palette, bool light)
{
    const IncludedMode& mode = light ? palette.lightMode : palette.darkMode;
    Base b;
    b.surface = QColor::fromRgba(mode.surface);
    b.card = QColor::fromRgba(mode.card);
    b.recess = QColor::fromRgba(mode.recess);
    b.text = QColor::fromRgba(mode.text);
    b.muted = QColor::fromRgba(mode.muted);
    b.outline = b.muted;
    const std::array<QColor, 3> grounds{b.surface, b.card, b.recess};
    for (const uint32_t argb : mode.accents) {
        b.stops.append(nearestReadable(QColor::fromRgba(argb), grounds, light));
    }
    b.stops.append(QColor::fromRgba(palette.brand[3]));
    QVariantMap r = rolesFromBase(b, light);
    if (light) {
        r[QStringLiteral("surface")] = b.card;
        r[QStringLiteral("surface_bright")] = b.card;
    }
    r[QStringLiteral("on_primary")] = light ? QColor(Qt::white) : b.recess;
    for (int i = 0; i < 4; ++i) {
        r[ShellPalette::brandStopName(i)] = QColor::fromRgba(palette.brand[static_cast<std::size_t>(i)]);
    }
    return r;
}

// The roles that a library palette can leave out, made from the roles that
// it has. A palette needs only a surface and a primary color. The shell and
// Theme then read the same complete set of roles, and the text keeps its
// contrast on every ground.
void completeLibraryRoles(QVariantMap& r)
{
    const QColor surface = roleColor(r, QStringLiteral("surface"));
    if (!surface.isValid()) {
        return;
    }
    // The mode comes from the same role as in fromRoles(): the background,
    // else the surface.
    const bool light = ShellPalette::isLightGround(firstRole(r, {"background", "surface"}));
    const bool hadOnBackground = roleColor(r, QStringLiteral("on_background")).isValid();
    const auto fill = [&r](const char* name, const QColor& color) {
        const QString key = QString::fromLatin1(name);
        if (!roleColor(r, key).isValid()) {
            r[key] = color;
        }
    };
    fill("on_surface",
         hadOnBackground ? roleColor(r, QStringLiteral("on_background"))
                         : (light ? QColor(0x1d, 0x1b, 0x20) : QColor(0xe6, 0xe1, 0xe5)));
    const QColor text = roleColor(r, QStringLiteral("on_surface"));
    // The same steps toward the text as the grounds of a built-in palette. In
    // the dark mode surface_container_high is the surface of the shell: it is
    // the surface of the palette, as the user wrote it.
    const QColor background = roleColor(r, QStringLiteral("background"));
    if (light) {
        // Format 2: the surface is the card. The window, the sidebar, the
        // field and the desktop are steps toward the text, and the track
        // stands apart from the field.
        fill("surface_container", blend(surface, text, 0.05));
        fill("surface_container_high", blend(surface, text, 0.08));
        fill("surface_container_highest", blend(surface, text, 0.11));
        fill("surface_dim", blend(surface, text, 0.14));
        fill("surface_variant", blend(surface, text, 0.2));
        fill("surface_bright", surface);
        fill("surface_container_lowest", blend(surface, QColor(Qt::white), 0.65));
        fill("surface_container_low", blend(background, surface, 0.5));
    } else {
        fill("surface_container_low", background);
        fill("surface_container", blend(background, surface, 0.5));
        fill("surface_container_high", surface);
        fill("surface_container_highest", blend(surface, text, 0.08));
        fill("surface_bright", blend(surface, text, 0.11));
        fill("surface_container_lowest", blend(surface, QColor(Qt::black), 0.35));
    }
    fill("surface_variant", blend(surface, text, 0.14));
    fill("surface_dim", roleColor(r, QStringLiteral("background")));
    fill("on_surface_variant", blend(text, surface, 0.3));
    // The text of a palette stays readable on its grounds. A color that
    // already has 4.5:1 on each ground stays as the user wrote it. Else it
    // moves toward black or white, whichever passes on all three grounds.
    const ShellPalette view = ShellPalette::fromRoles(r, QStringLiteral("library"), {});
    const std::array<QColor, 3> grounds{view.surface, view.card, view.recess};
    const auto readable = [&](const char* name) {
        const QString key = QString::fromLatin1(name);
        r[key] = readableOnGrounds(roleColor(r, key), grounds);
    };
    readable("on_surface");
    readable("on_surface_variant");
    if (hadOnBackground) {
        readable("on_background");
    } else {
        r[QStringLiteral("on_background")] = r.value(QStringLiteral("on_surface"));
    }
    // The outline and the text on the primary come from the readable text.
    const QColor readableText = roleColor(r, QStringLiteral("on_surface"));
    fill("outline", blend(readableText, surface, 0.5));
    // The text on the primary: the text or the surface, whichever stands out.
    const QColor primary = roleColor(r, QStringLiteral("primary"));
    if (primary.isValid()) {
        fill("on_primary",
             ShellPalette::contrast(surface, primary) >= ShellPalette::contrast(readableText, primary) ? surface
                                                                                                       : readableText);
    }
}

// The roles of a palette that has the names of Material: a library palette,
// or the palette that matugen gives for the wallpaper.
QVariantMap tokenRoles(const QVariantMap& tokens, bool library = false)
{
    QVariantMap r;
    for (auto it = tokens.cbegin(); it != tokens.cend(); ++it) {
        const QColor c =
            it.value().typeId() == QMetaType::QColor ? it.value().value<QColor>() : QColor(it.value().toString());
        if (c.isValid()) {
            r[it.key()] = c;
        }
    }
    if (!r.contains(QStringLiteral("background")) && r.contains(QStringLiteral("surface"))) {
        r[QStringLiteral("background")] = r.value(QStringLiteral("surface"));
    }
    if (library) {
        completeLibraryRoles(r);
    }
    return ShellPalette::withSpectrum(r);
}

} // namespace

bool ShellPalette::isCurrentLibraryFormat(const QVariant& format)
{
    const auto type = format.metaType().id();
    return (type == QMetaType::Int || type == QMetaType::LongLong || type == QMetaType::Double)
        && format.toDouble() >= LibraryPaletteFormat;
}

QVariantMap ShellPalette::migrateLightLadder(QVariantMap r)
{
    const QColor surface = roleColor(r, QStringLiteral("surface"));
    if (!surface.isValid() || !isLightGround(firstRole(r, {"background", "surface"}))) {
        return r;
    }
    // The grounds of format 1, as completeLibraryRoles() of format 1 filled
    // the roles that the palette left out.
    const QColor text = firstRole(r, {"on_surface", "on_background"}).isValid()
        ? firstRole(r, {"on_surface", "on_background"})
        : QColor(0x1d, 0x1b, 0x20);
    const QColor background = firstRole(r, {"background", "surface"});
    const auto old = [&r](const char* name, const QColor& fallback) {
        const QColor c = roleColor(r, QString::fromLatin1(name));
        return c.isValid() ? c : fallback;
    };
    const QColor sidebar = old("surface_container_low", blend(background, surface, 0.5));
    const QColor card = old("surface_container_lowest", blend(surface, QColor(Qt::white), 0.65));
    const QColor field = old("surface_container", blend(surface, text, 0.05));
    const QColor desktop = old("surface_dim", blend(surface, text, 0.04));
    const QColor track = old("surface_variant", blend(surface, text, 0.14));
    const auto keep = [&r](const char* name, const QColor& color) {
        const QString key = QString::fromLatin1(name);
        if (!roleColor(r, key).isValid()) {
            r[key] = color;
        }
    };
    // The roles that format 1 made from the surface keep the old surface. The
    // outline and the text on the primary came from the text that format 1
    // made readable on its window, card and desktop.
    keep("background", surface);
    const std::array<QColor, 3> grounds{surface, card, desktop};
    keep("on_surface_variant", readableOnGrounds(blend(text, surface, 0.3), grounds));
    const QColor readableText = readableOnGrounds(text, grounds);
    keep("outline", blend(readableText, surface, 0.5));
    const QColor primary = roleColor(r, QStringLiteral("primary"));
    if (primary.isValid()) {
        keep("on_primary", contrast(surface, primary) >= contrast(readableText, primary) ? surface : readableText);
    }
    r[QStringLiteral("surface_dim")] = desktop;
    r[QStringLiteral("surface_variant")] = track;
    r[QStringLiteral("surface_container_high")] = sidebar;
    r[QStringLiteral("surface_container")] = surface;
    r[QStringLiteral("surface")] = card;
    r[QStringLiteral("surface_bright")] = card;
    r[QStringLiteral("surface_container_low")] = blend(surface, card, 0.5);
    r[QStringLiteral("surface_container_lowest")] = blend(card, QColor(Qt::white), 0.5);
    r[QStringLiteral("surface_container_highest")] = field;
    // The new roles can take a palette past MaxPaletteTokens. It then drops
    // the tokens that the shell does not name (not a Material role, a status
    // color or a brand stop), last name first.
    if (r.size() > MaxPaletteTokens) {
        static constexpr std::array<const char*, 14> kShellNames{TokenNames::Success,
                                                                 TokenNames::SuccessBright,
                                                                 TokenNames::Warning,
                                                                 TokenNames::WarningBright,
                                                                 TokenNames::ErrorBright,
                                                                 TokenNames::Info,
                                                                 TokenNames::InfoBright,
                                                                 TokenNames::BrandStop0,
                                                                 TokenNames::BrandStop1,
                                                                 TokenNames::BrandStop2,
                                                                 TokenNames::BrandStop3,
                                                                 "danger",
                                                                 "focus",
                                                                 "target"};
        const auto named = [](const QString& key) {
            const auto is = [&key](const char* name) {
                return key == QLatin1String(name);
            };
            return std::any_of(TokenNames::MaterialRoles.cbegin(), TokenNames::MaterialRoles.cend(), is)
                || std::any_of(kShellNames.cbegin(), kShellNames.cend(), is);
        };
        const QStringList keys = r.keys();
        for (auto it = keys.crbegin(); it != keys.crend() && r.size() > MaxPaletteTokens; ++it) {
            if (!named(*it)) {
                r.remove(*it);
            }
        }
    }
    return r;
}

bool ShellPalette::isLightGround(const QColor& ground)
{
    return ground.isValid() && luminance(ground) >= 0.5;
}

double ShellPalette::contrast(const QColor& a, const QColor& b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}
QString ShellPalette::brandStopName(int index)
{
    return QStringLiteral("brand_stop_%1").arg(index);
}

QVariantMap ShellPalette::withSpectrum(const QVariantMap& tokens)
{
    QVariantMap r = tokens;
    const QColor primary = roleColor(r, QStringLiteral("primary"));
    if (!primary.isValid()) {
        return r;
    }
    // Primary, secondary, tertiary and the key color, readable on the
    // surface, the card and the recess of the palette.
    const ShellPalette view = fromRoles(r, QStringLiteral("library"), {});
    const double bgLum[3]{luminance(view.surface), luminance(view.card), luminance(view.recess)};
    const bool light = bgLum[0] > 0.35;
    const std::array<QColor, 4> from{primary, firstRole(r, {"secondary", "primary"}),
                                     firstRole(r, {"tertiary", "primary"}), firstRole(r, {"source_color", "primary"})};
    for (int i = 0; i < 4; ++i) {
        const QString name = brandStopName(i);
        if (r.contains(name)) {
            continue;
        }
        const QColor stop = from[static_cast<std::size_t>(i)];
        const double lum = luminance(stop);
        const auto ratio = [lum](double bg) {
            return (std::max(lum, bg) + 0.05) / (std::min(lum, bg) + 0.05);
        };
        const bool readable = ratio(bgLum[0]) >= 4.5 && ratio(bgLum[1]) >= 4.5 && ratio(bgLum[2]) >= 4.5;
        r[name] = readable ? stop : readableColor(stop, bgLum, light);
    }
    return r;
}

namespace {
// The matugen roles of the wallpaper that is shown, made with the scheme
// setting, or an empty map: while matugen runs for another wallpaper or
// setting, or when it cannot, they are not current.
QVariantMap currentWallpaperModes(const QVariantMap& settings)
{
    const auto modes = settings.value(QStringLiteral("wallpaperPalette")).toMap();
    const bool current = modes.value(QStringLiteral("path")).toString() == WallpaperScheme::primaryWallpaper(settings)
        && modes.value(QStringLiteral("scheme")).toString()
            == settings.value(QStringLiteral("wallpaperScheme")).toString();
    return current ? modes : QVariantMap{};
}
bool grayType(const QVariantMap& modes)
{
    const QString type = modes.value(QStringLiteral("type")).toString();
    return type == QLatin1String("neutral") || type == QLatin1String("monochrome");
}
// The tokens of a gray scheme with a gray key color of the same tone. The
// key color of a gray scheme is gray too: for a picture with no color at
// all, matugen gives its fallback blue, which would be a stop of the
// spectrum that the picture does not have.
QVariantMap grayKey(QVariantMap tokens)
{
    const auto it = tokens.find(QStringLiteral("source_color"));
    if (it != tokens.end()) {
        const QColor key =
            it.value().typeId() == QMetaType::QColor ? it.value().value<QColor>() : QColor(it.value().toString());
        it.value() = WallpaperScheme::tint(key, QStringLiteral("off"));
    }
    return tokens;
}
QVariantMap colorRoles(const QVariantMap& settings)
{
    const QString palette = settings.value(QStringLiteral("palette")).toString();
    if (palette == QLatin1String("library")) {
        return tokenRoles(settings.value(QStringLiteral("libraryPalette")).toMap(), true);
    }
    const bool light = settings.value(QStringLiteral("colorMode")).toString() == QLatin1String("light");
    if (palette == QLatin1String("wallpaper")) {
        // The roles that matugen gave for the wallpaper, in the mode of the
        // setting, with the surface tint of the setting. A neutral or a
        // monochrome scheme keeps its gray grounds and gets a gray key
        // color: the tint would only add a hue that the picture does not
        // have. The roles count only for
        // the wallpaper that is shown and the scheme setting that made them:
        // while matugen runs for another wallpaper or setting, or when it
        // cannot, the shell uses its own ramp of the wallpaper colors.
        const auto modes = currentWallpaperModes(settings);
        const auto tokens = modes.value(light ? QStringLiteral("light") : QStringLiteral("dark")).toMap();
        if (!tokens.isEmpty()) {
            return tokenRoles(grayType(modes) ? grayKey(tokens)
                                              : WallpaperScheme::tintGrounds(
                                                    tokens, settings.value(QStringLiteral("surfaceTint")).toString()));
        }
        Base base = builtInBase(palette, light);
        tintWallpaper(base, settings, light);
        return rolesFromBase(base, light);
    }
    if (palette == QLatin1String("ember")) {
        return rolesFromBase(builtInBase(palette, light), light);
    }
    const IncludedPalette* included = includedPalette(palette);
    return included ? includedRoles(*included, light) : brandRoles(light);
}

// Makes the accent that the user chose the primary role. An accent is one of
// the four colors of the palette: "blue" is its own primary color, "cyan" its
// secondary, "purple" its tertiary and "rose" its fourth color. The names are
// the ones of Phosphor.Design's Theme.accentName. The secondary role stays, so
// the keyboard focus keeps its color.
void applyAccent(QVariantMap& r, const QVariantMap& settings)
{
    const int index = ShellPalette::accentNames().indexOf(settings.value(QStringLiteral("accent")).toString());
    if (index <= 0) {
        return;
    }
    const ShellPalette view = ShellPalette::fromRoles(r, settings.value(QStringLiteral("palette")).toString(), {});
    const QColor color = view.accents.at(index);
    if (!color.isValid()) {
        return;
    }
    r[QStringLiteral("primary")] = color;
    const QColor ink = roleColor(r, QStringLiteral("on_primary"));
    if (!ink.isValid() || ShellPalette::contrast(ink, color) < 4.5) {
        // Black or white has 4.5:1 on each color. The colors of the palette
        // come first.
        const std::array<QColor, 4> inks{view.recess, view.text, QColor(Qt::black), QColor(Qt::white)};
        const auto it = std::find_if(inks.cbegin(), inks.cend(), [&color](const QColor& candidate) {
            return ShellPalette::contrast(candidate, color) >= 4.5;
        });
        r[QStringLiteral("on_primary")] = it == inks.cend() ? view.text : *it;
    }
    // The container of the old primary color would be a second accent.
    if (r.contains(QStringLiteral("primary_container"))) {
        r[QStringLiteral("primary_container")] = blend(view.surface, color, 0.24);
        r[QStringLiteral("on_primary_container")] = view.text;
    }
}
} // namespace

QStringList ShellPalette::accentNames()
{
    static const QStringList kNames{QStringLiteral("blue"), QStringLiteral("cyan"), QStringLiteral("purple"),
                                    QStringLiteral("rose")};
    return kNames;
}

QStringList ShellPalette::includedPalettes()
{
    QStringList ids;
    for (const IncludedPalette& palette : kIncluded) {
        ids.append(QString::fromLatin1(palette.id));
    }
    return ids;
}

bool ShellPalette::isLightPalette(const QString& id)
{
    const IncludedPalette* palette = includedPalette(id);
    return palette && palette->light;
}

bool ShellPalette::followsWallpaper(const QVariantMap& settings)
{
    return settings.value(QStringLiteral("palette")).toString() == QLatin1String("wallpaper");
}

bool ShellPalette::surfaceTintApplies(const QVariantMap& settings)
{
    if (!followsWallpaper(settings))
        return false;
    const auto modes = currentWallpaperModes(settings);
    const auto key = modes.value(QStringLiteral("dark")).toMap().value(QStringLiteral("source_color"));
    return !modes.value(QStringLiteral("dark")).toMap().isEmpty() && !grayType(modes)
        && !WallpaperScheme::isGray(QColor(key.toString()));
}

QVariantMap ShellPalette::roles(const QVariantMap& settings)
{
    // The roles also give their mode (a bool "dark"): Phosphor.Design's
    // Theme then reads the role names of that mode, even for a mid-gray
    // ground. A library palette has no mode, so its background decides.
    QVariantMap r = colorRoles(settings);
    applyAccent(r, settings);
    const bool library = settings.value(QStringLiteral("palette")).toString() == QLatin1String("library");
    r[QStringLiteral("dark")] = library
        ? !isLightGround(r.value(QStringLiteral("background")).value<QColor>())
        : settings.value(QStringLiteral("colorMode")).toString() != QLatin1String("light");
    return r;
}

namespace {
// The mode of the roles, as Phosphor.Design's Theme.dark reads it: the
// "dark" key, else the luminance of the background.
bool darkRoles(const QVariantMap& roles)
{
    if (roles.contains(QStringLiteral("dark"))) {
        return roles.value(QStringLiteral("dark")).toBool();
    }
    const QColor background = firstRole(roles, {"background", "surface"});
    return !background.isValid() || luminance(background) < 0.5;
}

// The smallest opacity from `least` with which the text keeps 4.5 to 1 over
// each wallpaper: over a white one and over a black one.
double readableOpacity(const ShellPalette& p, double least)
{
    constexpr int kSteps = 20;
    for (int i = 0; i < kSteps; ++i) {
        const double opacity = least + (1 - least) * i / kSteps;
        const auto readableOver = [&](const QColor& wallpaper) {
            const QColor shown = blend(wallpaper, p.surface, opacity);
            return ShellPalette::contrast(p.text, shown) >= 4.5 && ShellPalette::contrast(p.muted, shown) >= 4.5;
        };
        if (readableOver(Qt::white) && readableOver(Qt::black)) {
            return opacity;
        }
    }
    return 1;
}
} // namespace

ShellPalette ShellPalette::fromRoles(const QVariantMap& roles, const QString& palette, const QString& material)
{
    // fromRoles() knows no wallpaper: its glass is the surface at the opacity.
    ShellPalette p;
    const bool dark = darkRoles(roles);
    // The same roles as the grounds of Phosphor.Design's Theme: surface,
    // card and desktop (here the recess).
    if (dark) {
        p.surface = firstRole(roles, {"surface_container_high", "surface_container", "surface"});
        p.card = firstRole(roles, {"surface_container_highest", "surface_container_high", "surface_container"});
        p.recess = firstRole(roles, {"surface_container_low", "background", "surface"});
    } else {
        p.surface = firstRole(roles, {"surface_container", "surface", "background"});
        p.card = firstRole(roles, {"surface", "surface_container_lowest"});
        p.recess = firstRole(roles, {"surface_dim", "background"});
    }
    p.text = roleColor(roles, QStringLiteral("on_surface"));
    p.muted = roleColor(roles, QStringLiteral("on_surface_variant"));
    p.accent = roleColor(roles, QStringLiteral("primary"));
    p.outline = roleColor(roles, QStringLiteral("outline"));
    if (palette == QLatin1String("library")) {
        p.outline.setAlphaF(dark ? 0.2f : 0.24f);
    } else if (palette == QLatin1String("wallpaper")) {
        p.outline.setAlpha(dark ? 43 : 48);
    } else if (palette == QLatin1String("spectrum")) {
        // The line of the design.
        p.outline.setAlpha(dark ? 0x24 : 0x21);
    } else {
        p.outline.setAlpha(dark ? 0x1C : 0x28);
    }
    if (palette == QLatin1String("spectrum")) {
        // The spectrum of the brand is the same bright one in both modes, for
        // an edge and the visualizer. The shell also marks text and icons with
        // a stop, so its stops are the brand colors of the mode, as Theme.cyan,
        // blue, purple and rose are.
        p.stops = {roleColor(roles, QStringLiteral("secondary")), p.accent,
                   roleColor(roles, QStringLiteral("tertiary")), roleColor(roles, QStringLiteral("error"))};
    } else if (includedPalette(palette)) {
        // The brand stops of an included palette are the same in both modes
        // too. Its accents are the ones of the mode.
        p.stops = {roleColor(roles, QStringLiteral("secondary")), p.accent,
                   roleColor(roles, QStringLiteral("tertiary")),
                   nearestReadable(roleColor(roles, brandStopName(3)), {p.surface, p.card, p.recess}, !dark)};
    } else {
        for (int i = 0; i < 4; ++i) {
            const QColor stop = roleColor(roles, brandStopName(i));
            p.stops.append(stop.isValid() ? stop : p.accent);
        }
    }
    const QColor secondary = roleColor(roles, QStringLiteral("secondary"));
    const QColor tertiary = roleColor(roles, QStringLiteral("tertiary"));
    p.accents = {p.accent, secondary.isValid() ? secondary : p.accent, tertiary.isValid() ? tertiary : p.accent,
                 p.stops.at(3)};
    // The glass of the wallpaper palette lets the wallpaper show through:
    // fromSettings() keeps the text readable over it. The other palettes have
    // the opacity of the design (Theme.glassOpacity), and more when their text
    // needs it. They know nothing of the wallpaper. Light glass is almost
    // opaque: a dark wallpaper or window behind it makes it gray, and a resting
    // button then has almost the color of the panel.
    if (material == QLatin1String("solid")) {
        p.opacity = 1.0;
    } else if (palette == QLatin1String("wallpaper")) {
        p.opacity = 0.78;
    } else {
        p.opacity = readableOpacity(p, dark ? 0.93 : 0.99);
    }
    p.glass = p.surface;
    p.glass.setAlphaF(static_cast<float>(p.opacity));
    return p;
}

ShellPalette ShellPalette::fromSettings(const QVariantMap& settings)
{
    return fromSettings(settings, roles(settings));
}

ShellPalette ShellPalette::fromSettings(const QVariantMap& settings, const QVariantMap& roles)
{
    ShellPalette p = fromRoles(roles, settings.value(QStringLiteral("palette")).toString(),
                               settings.value(QStringLiteral("material")).toString());
    // The four colors keep their places, whichever of them is the accent now.
    if (accentNames().indexOf(settings.value(QStringLiteral("accent")).toString()) > 0) {
        const ShellPalette own = fromRoles(colorRoles(settings), settings.value(QStringLiteral("palette")).toString(),
                                           settings.value(QStringLiteral("material")).toString());
        p.stops = own.stops;
        p.accents = own.accents;
    }
    if (!followsWallpaper(settings)) {
        return p;
    }
    // A translucent surface keeps its lightness over the wallpaper. It
    // moves toward the wallpaper as far as the text stays readable over the
    // lightest (dark mode) or the darkest (light mode) part of it. The mode
    // is the mode of the roles, as Phosphor.Design's Theme.dark reads it, so
    // that the two give the same glass.
    const bool light = !darkRoles(roles);
    const double worst =
        light ? WallpaperScheme::backdropLuminanceLow(settings) : WallpaperScheme::backdropLuminanceHigh(settings);
    if (worst < 0 && p.opacity < 1) {
        // Until the darkest and the lightest part are known, the glass of
        // the wallpaper palette lets less of the wallpaper through.
        p.opacity = light ? 0.96 : 0.95;
    }
    p.glass = WallpaperScheme::openGlassSurface(p.surface, p.opacity, WallpaperScheme::backdropLuminance(settings),
                                                worst, p.text, p.muted, light ? 0.12 : 0.6);
    return p;
}

QVariantMap ShellPalette::toVariant() const
{
    QVariantList colors;
    colors.reserve(stops.size());
    for (const auto& color : stops) {
        colors.append(color);
    }
    const QVariantList choices(accents.cbegin(), accents.cend());
    return {{QStringLiteral("surface"), surface}, {QStringLiteral("card"), card},
            {QStringLiteral("recess"), recess},   {QStringLiteral("text"), text},
            {QStringLiteral("muted"), muted},     {QStringLiteral("outline"), outline},
            {QStringLiteral("accent"), accent},   {QStringLiteral("opacity"), opacity},
            {QStringLiteral("glass"), glass},     {QStringLiteral("stops"), colors},
            {QStringLiteral("accents"), choices}};
}

QColor ShellPalette::windowColor(int index) const
{
    constexpr std::array<int, 4> order{0, 2, 3, 1};
    return stops.at(order.at(static_cast<std::size_t>(std::max(0, index)) % order.size()));
}

} // namespace PhosphorTheme
