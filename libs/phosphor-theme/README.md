<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-theme

The active design-token store for Phosphor shells, with M3, ANSI 16 and brand-gradient extensions. It provides a
hot-reloadable `PaletteStore`, an in-process `PaletteGenerator`, a `{{token[.field]}}` template engine, a
`TemplateFanout` runner, a `MatugenRunner` compatibility wrapper and the `Phosphor.Theme` QML module.

## Responsibility

The shell binds to colors through tokens, not literals. `phosphor-theme` owns the live token map. It keeps that map
in sync with in-process wallpaper generation, user-edited JSON and external producers.

- **One token map for each engine.** `PaletteStore` is registered as a `QML_SINGLETON`. Its built-in default is the
  canonical Phosphor dark palette. QML reads it through the `Theme` singleton of `Phosphor.Theme`. C++ reads it
  through `IThemeService::palette()`.
- **Multiple input paths write the same map.** JSON loads through `loadFromFile` and `QFileSystemWatcher`. In-process
  producers push through `applyTokens(QVariantMap)`. `PaletteGenerator::paletteReady` feeds `applyTokens` without an
  external binary. `MatugenRunner` remains available for external JSON import. You can test each path in isolation.
- **Safe for atomic renames.** The store handles editors that save through a temp file and a rename. The watcher
  re-arms on each `fileChanged`, so vim and emacs both cause exactly one reload for each save.
- **Token name contract.** `TokenNames::*` are the canonical strings. Consumers use these constants, not literal map
  keys. Thus a renamed token causes a compile error at each call site.

## Key types

| Type | Purpose |
|------|---------|
| `PhosphorTheme::IThemeService`    | Abstract service. Methods are `palette()`, `token()`, `loadFromJson()`, `loadFromFile()`, `applyTokens()`, `resetToDefaults()` |
| `PhosphorTheme::TokenNames`       | `constexpr` token name strings. Covers the 50 Material 3 roles (`MaterialRoles` lists them), the status ramp and the brand-gradient stops |
| `PhosphorTheme::PaletteStore`     | Concrete `IThemeService` with built-in dark defaults, JSON parsing, file watching, and QML singleton registration |
| `PhosphorTheme::PaletteGenerator` | In-process wallpaper palette generator using a 3D Wu quantizer and OKLCH scoring. Emits `schemeReady(modes, wallpaper)`, `paletteReady(tokens, wallpaper)` and `failed(wp, reason)` |
| `PhosphorTheme::MatugenRunner`    | Optional `QProcess` compatibility wrapper around `matugen` and JSON parser (`parseMatugenJson`, `parseMatugenModes`) |
| `PhosphorTheme::AppearanceStore`  | The appearance settings of the shell. `roles` is the one source of the shell colors: the Material roles of the palette and the four stops. `backdropLuminance` is the mean luminance of the wallpaper, and `backdropLuminanceLow` and `backdropLuminanceHigh` the luminance of its darkest and its lightest part. They are -1 unless the palette is `wallpaper`, the only one that follows the wallpaper. After `followFile()`, the store follows the edits of the user in its file |
| `PhosphorTheme::WallpaperScheme`  | The scheme of a wallpaper: the colorfulness, chroma and luminance of an image, the `auto` choice of the scheme type, the surface tint of the grounds at a fixed tone, and the glass color that lets the wallpaper show through and keeps the text readable |
| `PhosphorTheme::TemplateEngine`   | Static renderer for `{{token[.field]}}` substitution. Supports the `hex`, `hexa`, `r`, `g`, `b`, `alpha`, `rgb`, and `rgba` field variants |
| `PhosphorTheme::TemplateFanout`   | Reads a `templates.json` manifest, renders enabled templates through `TemplateEngine`, writes outputs atomically and returns a `FanoutResult` |
| `Phosphor.Theme.Theme`            | QML singleton. Color tokens by name such as `Theme.primary`, `Theme.on_surface`, `Theme.brand_stop_0`. The roles of `AppearanceStore` replace the tokens of the same name. Bindings re-evaluate on `paletteChanged` |
| `Phosphor.Theme.Appearance`       | QML singleton. The resolved look: the grounds, the accent, `glassSurface`, and the status colors `danger`, `success` and `warning` |
| `Phosphor.Theme.Tokens`           | Non-color tokens. Spacing, radius, typography |
| `Phosphor.Theme.Motion`           | M3 duration tokens plus bezier easing curves named `standard`, `emphasized`, `decelerated`, `accelerated` |
| `Phosphor.Theme.StateLayer`       | Interactive-state opacities. Properties are `hover`, `focus`, `pressed`, `dragged`, `disabled_content`, `disabled_container` |

## Tokens

The built-in palette holds 61 tokens. `Theme` has one accessor for each, with the same name.

**The 50 Material 3 roles.** These are the role names of matugen 4.2, so a template that is written for matugen can
render from the built-in palette. `TokenNames::MaterialRoles` lists them.

| Group | Tokens |
|-------|--------|
| Surfaces | `background`, `on_background`, `surface`, `surface_dim`, `surface_bright`, `surface_container_lowest`, `surface_container_low`, `surface_container`, `surface_container_high`, `surface_container_highest`, `surface_variant`, `on_surface`, `on_surface_variant`, `surface_tint`, `inverse_surface`, `inverse_on_surface` |
| Primary | `primary`, `on_primary`, `primary_container`, `on_primary_container`, `inverse_primary` |
| Secondary | `secondary`, `on_secondary`, `secondary_container`, `on_secondary_container` |
| Tertiary | `tertiary`, `on_tertiary`, `tertiary_container`, `on_tertiary_container` |
| Fixed accents | `primary_fixed`, `primary_fixed_dim`, `on_primary_fixed`, `on_primary_fixed_variant`, and the same four for `secondary` and `tertiary` |
| Error | `error`, `on_error`, `error_container`, `on_error_container` |
| Outline, shadow and scrim | `outline`, `outline_variant`, `shadow`, `scrim` |
| Seed | `source_color` |

**The Phosphor extensions.** matugen does not give these.

| Group | Tokens |
|-------|--------|
| Status | `success`, `success_bright`, `warning`, `warning_bright`, `error_bright`, `info`, `info_bright` |
| Brand gradient | `brand_stop_0`, `brand_stop_1`, `brand_stop_2`, `brand_stop_3` |

The values of the built-in palette are `[roles.dark]` of `palette/phosphor.toml` in the branding repository. A
palette can hold `MaxPaletteTokens` tokens at most.

## The role map

`AppearanceStore.roles` is the one source of the shell colors. It is a map from a role name to a color, in the mode
of the setting `colorMode` (dark or light). `ShellPalette::roles()` makes it from the settings. A host gives the same
map to `Theme.palette` of Phosphor.Design, and the `Theme` and `Appearance` singletons of this module read it.

| Group | Roles |
|-------|-------|
| Grounds | `background`, `surface_dim`, `surface`, `surface_bright`, `surface_container_lowest`, `surface_container_low`, `surface_container`, `surface_container_high`, `surface_container_highest`, `surface_variant` |
| Text | `on_background`, `on_surface`, `on_surface_variant`, `outline` |
| Accents | `primary`, `on_primary`, `secondary`, `tertiary`, `source_color`, and `error` when the palette has it |
| Spectrum | `brand_stop_0`, `brand_stop_1`, `brand_stop_2`, `brand_stop_3` |
| Mode | `dark`, a bool: the mode of the roles. A library palette has no mode, so its background decides it |

The names are the role names of matugen. A palette of matugen keeps all its roles. Phosphor.Design reads the grounds
for each mode, so that each ground in front is lighter. It makes the focus from `secondary`, the drop target from
`tertiary` and the status colors from `error` and `primary`. A palette can also give the Phosphor.Design names
`focus`, `target`, `danger`, `success`, `warning`, `line`, `hover` and `shade`, which replace a role as they
are. When a palette has no stops, `ShellPalette::withSpectrum()` makes them from `primary`, `secondary`,
`tertiary` and `source_color`.

The default palette `spectrum` gives each role and each Phosphor.Design name the color that Phosphor.Design has with no
palette, in both modes. A test of phosphor-shell-widgets compares the two.

In both modes each ground reads the role one step higher than its name. In the light mode the desktop is
`surface_dim`, the sidebar `surface_container_high`, the window `surface_container`, the card `surface`, the field
`surface_container_highest`. Phosphor.Design shows the track as `surface_variant`, or as `surface_dim` when
`surface_variant` is almost the color of the field.

A library palette has a format. Format 2 (`ShellPalette::LibraryPaletteFormat`) has the light grounds above. The
setting `libraryPaletteFormat` gives the format of `libraryPalette`, and a palette file gives it in a top-level
`"format"` key. A palette without the key is format 1. `ShellPalette::migrateLightLadder()` moves its light grounds
to the roles of format 2, with the same colors, when the store or the picker reads it. A palette file of another
program must add `"format": 2`, or the picker moves its light grounds.

`Theme.dark` of Phosphor.Design follows the `dark` key, so that a mid-gray ground keeps the role names of its mode.
`AppearanceStore.light` is the opposite of the key. The map changes, and `rolesChanged` comes, only when a role
changes. The roles of matugen count only for the wallpaper (`primaryWallpaper`) and the scheme setting that made
them. While matugen runs for another wallpaper or setting, the shell uses its own ramp of the wallpaper colors.

## Use

**C++: load a palette and react to changes.**

```cpp
#include <PhosphorTheme/PaletteStore.h>

using namespace PhosphorTheme;

PaletteStore store;                              // built-in dark defaults active
const QString palettePath = "/path/to/palette.json";
store.loadFromFile(palettePath);                 // arms QFileSystemWatcher

QObject::connect(&store, &PaletteStore::paletteChanged, [&]() {
    qDebug() << "palette reloaded:" << store.palette().size() << "tokens";
});

QObject::connect(&store, &PaletteStore::loadError,
                 [](const QString &path, const QString &reason) {
                     qWarning() << "load failed:" << path << reason;
                 });
```

**QML: bind to tokens.** The named accessors read the tracked `palette` map, so bindings update live when the store
reloads. "Design notes" explains the binding-tracking model.

```qml
import QtQuick
import Phosphor.Theme

Rectangle {
    color: Theme.surface_container
    border.color: Theme.outline_variant
    radius: Tokens.radius_m

    Text {
        text: "Themed"
        color: Theme.on_surface
        font.pixelSize: Tokens.font_size_label_l
        font.family: Tokens.font_family
    }

    Behavior on color {
        ColorAnimation {
            duration: Motion.duration_medium_2
            easing: Motion.standard
        }
    }
}
```

**Retint from a wallpaper in-process.**

```cpp
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/PaletteStore.h>

PaletteGenerator generator;
PaletteStore store;

QObject::connect(&generator, &PaletteGenerator::paletteReady,
                 &store, [&](const QVariantMap &tokens, const QString &) {
                     store.applyTokens(tokens);   // same merge semantics as loadFromJson
                 });

generator.run(QStringLiteral("/path/to/wallpaper.jpg"));
```

**Render templates for external apps.**

```cpp
#include <PhosphorTheme/TemplateEngine.h>
#include <PhosphorTheme/TemplateFanout.h>

// gtk-3.0.css.template contains: @define-color accent {{primary.rgb}};
PhosphorTheme::TemplateEngine::renderFile(
    QStringLiteral("/path/to/gtk-3.0.css.template"),
    QStringLiteral("/path/to/gtk-3.0/gtk.css"),
    store.palette());

// Fan out every enabled entry in templates.json atomically.
const PhosphorTheme::FanoutResult result =
    PhosphorTheme::TemplateFanout::run(store.palette());
```

## Design notes

- **QML bindings track property reads, not method calls.** The `Theme.*` accessors index into the `palette`
  Q_PROPERTY, which has `NOTIFY paletteChanged`. They never call `PaletteStore.token("...")`. That overload is a
  `Q_INVOKABLE`, which QML's dependency tracker cannot see. A binding on it does not re-evaluate when the palette
  reloads. The same rule applies in all QML that uses this module. Use `Theme.<name>`, not `paletteStore.token(name)`.
- **One singleton for each engine, not a process global.** `PaletteStore` is a `QML_SINGLETON`. The engine owns one
  instance for each `QQmlEngine`. If a test or a shell needs a different service, it registers an `IThemeService`
  instance with `qmlRegisterSingletonInstance` before it imports the `Phosphor.Theme` module.
- **Merge, not replace.** `loadFromJson` and `applyTokens` insert the supplied tokens over the active map. A token
  that the new payload does not have keeps its previous value. Matugen does not give brand-gradient and ANSI status
  colors. Thus those Phosphor extensions keep their previous values when the wallpaper changes.
- **A partial palette mixes two schemes.** The merge keeps each role that a payload leaves out. The built-in palette
  and the built-in presets set all 50 Material 3 roles for this reason. A palette file with fewer roles keeps the
  other roles of the palette that was active before it. This includes `surface_tint`: the built-in palette has that
  token, so `Theme.surface_tint` follows `primary` only when no palette gave a tint.
- **Two JSON shapes.** The wrapped form is `{ "tokens": { ... } }`. The flat form is `{ "primary": "...", ... }` at
  the top level. The wrapper leaves room for sibling metadata. If both forms could match, the wrapper wins.
- **Matugen schema variants.** The parser reads wrapped `colors.{dark,light}`, single-mode `colors.{token}` and bare
  mode-at-root layouts. Thus the runner works with the matugen versions that are in use.
- **Unknown tokens in templates stay visible.** `TemplateEngine` keeps the `{{...}}` placeholder in the output and
  logs to `qWarning`. An unknown `.field` value falls back to hex with a warning. It does not stop the render.

## Dependencies

- `QtCore`, `QtGui`, `QtQml`.
- `phosphor-fsloader` for the settings file of `AppearanceStore`.
- An optional runtime dependency is the external `matugen` binary on `$PATH`. Only `MatugenRunner` needs it. The
  library never starts matugen on its own.

## See also

- `examples/phosphor-theme-demo/`, a GUI swatch sheet that hot-reloads from disk and from in-memory pushes.
- `examples/phosphor-theme-cli/`, a headless driver with the `set-wallpaper`, `dump`, `render-template` and `cycle`
  subcommands.
