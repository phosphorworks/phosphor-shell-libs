<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# PhosphorShellWidgets

The `Phosphor.Widgets` atom library supplies the spectrum primitives and interactive atoms for shell surfaces. It also
includes the shared `AudioSpectrum` singleton backed by `AudioSpectrumStore`. The `Theme`, `Tokens`, `Motion` and
`Spectrum` singletons of [`phosphor-theme`](../phosphor-theme/README.md) supply all of its theming. Thus a palette or
motion change reaches each widget with no change to the widget.

## Responsibility

The library supplies the primitives of the visual identity: the rail, the stroke, the underline, the tabular value,
the placement miniature, the settle spring and the decoration slot. It also supplies the shared surface, buttons,
icons and focus ring. Higher-level surfaces (the bar, launcher, control center, OSDs, toasts)
are built from these atoms. They do not restyle each surface again.

The library owns presentation only. It holds no business logic and no service bindings. A host connects the
`clicked` signal of an atom to the controller that drives it.

## Key types

| Component | Role |
|---|---|
| `SpectrumRail` | The 2 px gradient rail on a screen edge. It samples the spectrum by position. `gleam` runs the idle sweep. `sliceStart`/`sliceEnd` show the lens of a scrolling strip. |
| `SpectrumStroke` | The 1 px inset stroke that gives chrome its edge. Rest opacity, full when `active`, the focus role when `focused`. The hue comes from `t`. |
| `SpectrumUnderline` | A 2 px underline. Its length is a value and its hue is the state axis. `tick()` flashes it. |
| `TabularText` | A value in the mono face with tabular figures. `tickOnChange` underlines a changed digit. |
| `PlacementMiniature` | The placement map of a screen (zones, tiles or strip columns) as a miniature. `MiniatureEdges.js` morphs matched edges between modes. |
| `SettleAnimation` | The positional spring (`shell.settle`) for a `Behavior`. It retargets from the current velocity. |
| `DecorationSlot` | The place where a surface pack goes on chrome. It names the frame item and the surface path, and makes the host's decoration Component. |
| `ShellSurface` | The ground of a shell surface, with its border and its shadow. The host gives the size. |
| `ShellIcon` | Icon by name or URL. `isMask` draws it in `color`. |
| `NotificationIcon` | The icon of the sender in the tile of a notification. Each icon looks as large as the icons of `Phosphor.Design`. |
| `IconNames` | QML singleton. `ofDesign()` gives the icon of `Phosphor.Design` for a name of freedesktop. |
| `NameOrder` | QML singleton. `compare(a, b)` sorts names as a person expects, also with no locale. |
| `FocusRing` | The keyboard focus of a filled control: a ring outside it, with a gap of the ground. |
| `SliderLink` | Links a slider to a host that can answer late. The slider shows the newest value of the user until the host answers it, refuses it, or gives no answer. |
| `KeyedRepeater` | Rows for a JavaScript list that a service makes again at each change. Each row has a key, and keeps its open parts and its focus. |
| `ListRows` | `sync(rows, role, wanted)` makes a `ListModel` show a list, and leaves the rows of the objects that stay. |
| `RoundClip` | Cuts its content to a rounded rectangle with a smooth edge. With the software renderer, the corners are square. |
| `PhosphorRipple` | Shared interaction layer: the hover / press tint and the press ripple. |
| `AudioSpectrum` | Shared QML singleton for audio spectrum capture. Thin adapter over `AudioSpectrumStore`. |
| `AudioSpectrumStore` | QObject-free store with a fixed inline sample buffer and a generational consumer slot map. |
| `ThemeIcon` | Native Qt Quick XDG icon item with theme lookup, SVG rendering, tinting, and HiDPI scaling. |
| `ShadowMaterialOwner` | Deletes the default material of a `RectangularShadow` with the shadow, which Qt 6.11 and 6.12 do not do. |
| `SvgImages` | `SvgImages.url(svg)` is the `source` of an `Image` that shows an SVG text. The image loads at once. |
| `WindowThumbnail` | Live Wayland window and output thumbnail item backed by `ext-image-copy-capture-v1` and a shared `LiveCaptureCoordinator`. |

## Use

```qml
import Phosphor.Design as Design
import Phosphor.Widgets

ShellSurface {
    width: 240
    height: 80

    Design.PushButton {
        anchors.centerIn: parent
        text: i18n("Apply")
        onClicked: controller.apply()
    }
}
```

For the disabled state of an atom, set `enabled: false`. The atom then shows at a lower opacity.

For a slider, a text field or a card, use `BigSlider`, `InputField` and `Surface` of `Phosphor.Design`.

## Tests

`tests/` holds C++ tests (`test_audiospectrum.cpp`, `test_audiospectrumstore.cpp`, `test_audiospectrum_benchmark.cpp`,
`test_themeicon.cpp`, `test_windowthumbnail.cpp`). It also holds QtQuickTest suites for the atoms, the decoration slot,
the navigator, the ripple clip, the icon wrapper, and the spectrum lifetime. `examples/phosphor-widgets-kitchen-sink/`
shows the widgets.

## Design notes

- **Tokens, not literals.** Each color reads `Theme.*` or `Spectrum.*`, each animation reads `Motion.*`, and each
  state opacity reads `StateLayer.*`. Live retinting works because the atoms index the `palette` map of the `Theme`
  singleton (a `NOTIFY`-backed property).
- **Color is a coordinate.** The hue of a stroke comes from `t`. Anything on the bar uses the rail axis (x over the
  screen width). Anything that shows a level uses the state axis (a value 0..1). The cells of a miniature use the
  structure axis. Focus, a drop target and urgency are not sampled. Focus is `Appearance.focus`, a drop target
  `Spectrum.target`, and urgency `Appearance.danger`. The focused window is `Appearance.text`: it is a state of the
  window, not keyboard focus, and it shows on a cell of any hue. The cursor of the arrow keys and the urgent edge
  start with an inset of the ground (`ground`), so they show on a hue that is the focus or the danger color.
- **Depth is a stroke, not a shadow.** Chrome has no drop shadow and no radius above 10 px
  (`Tokens.radius_edge/container/mini`).
- **Enter fast, release slow.** A stroke goes to full in 90 ms with a very small overshoot, and releases over
  360 ms. Positions and sizes settle on the spring. Reduced motion halves the tails and removes the overshoot and
  the gleam.
- **No style of the desktop.** The atoms draw their own background and content, so the theme controls all of their
  appearance.
- **Keyboard and focus.** Each interactive atom takes Tab focus when it is enabled.
- **The host owns the decoration.** `DecorationSlot` is a seam. The library names the frame item
  (`shaderAnchor: true`) and the surface path. The composition root supplies the Component that draws the pack
  chain. Thus the library never depends on the rendering stack of the shell process.

## Dependencies

- Qt6 >= 6.11 Core / Gui / Qml / Quick / Svg / WaylandClient. `PhosphorRipple` uses `QtQuick.Shapes`
  (`Qt6::QuickShapes`). `ThemeIcon` uses `Qt6::Svg` (`QSvgRenderer`) and native XDG icon lookup. `SettleAnimation` uses
  `org.phosphor.animation` (`PhosphorMotionAnimation`). `WindowThumbnail` uses `phosphor-wayland` and
  `phosphor-identity`.
- `phosphor-theme` (`Phosphor.Theme` QML module) for the singletons. In-tree builds link the theme QML plugin
  automatically. The module is static and in-tree only.
- [`phosphor-name-order`](../phosphor-name-order/README.md), an internal header: the order of the names.
