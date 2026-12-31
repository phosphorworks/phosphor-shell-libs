<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# PhosphorShellControlCenter

The `Phosphor.ControlCenter` tile surface: the quick-settings panel that a shell opens from the bar. It holds
eight tiles, the volume and the brightness, the media player and the battery. A ninth tile, for keep awake, shows when
the host has the page `awake` in `detailPanels`. It is pure QML, built from the parts of Phosphor.Design and the [`phosphor-shell-widgets`](../phosphor-shell-widgets/README.md) atoms.

## Responsibility

The surface owns the main page, the detail pages and the routing between them. It knows how a control tile
*behaves*. It does not know what a given tile controls.

A `provider` backed by a `Registry<IControlCenterTileFactory>` supplies the tiles. In the factory contract, a null
return means "unavailable in this environment" (no service, no hardware). It is not an error.

The built-in tiles are in this library, and they import `Phosphor.Service.*` modules. But the library **links** no
service. The host process registers those modules before it loads QML, so they resolve at runtime. Each service
has a hand-written `registerQmlTypes()`, which the host calls in its `main()`.
The service-bound widgets of the bar use the same arrangement. If a host registers only some services, the tiles
for those services work and the other tiles are inert.

## Key types

| Component       | Role                                                                                          |
|-----------------|-----------------------------------------------------------------------------------------------|
| `ControlCenter` | Main page and detail routing. Makes tiles from a provider, owns their teardown, and enforces the rule of one detail page at a time. A page has the width of the panel, so only the height changes. |
| `Tile`          | Chrome for a **toggle**: the `Tile` of Phosphor.Design. It shows its name or a `value`, for example the name of the network. The state is a color, and its text (`sublabel`) is in the tooltip and for a screen reader. A chevron opens the details. |
| `SliderTile`    | Chrome for a **range** (volume, brightness): the `BigSlider` of Phosphor.Design with an optional details button. |
| `TrackCard`     | The track that plays, with its artwork, its title and its buttons. |
| `DetailPanel`   | The page of a tile that supplies its own content: a titled surface with a back control. |

### Built-in tiles

| Tile | Binds to | Shape |
|---|---|---|
| `NetworkTile`    | `NetworkHost.wirelessEnabled` (the radio, never NM's global switch) | toggle |
| `BluetoothTile`  | `BluetoothAdapter.powered` of all adapters. One that is on counts   | toggle |
| `AudioTile`      | the default `PwNode` sink's volume and mute                         | slider |
| `BrightnessTile` | the first Display-kind `BrightnessDevice`                           | slider |

With `ControlCenter.hostTileIds`, the host changes the setting of these tiles itself. The tile then asks with
`tileChangeRequested()`. So the host can tell the user why a change did not happen, also after the panel closed.
`NetworkTile` and `BluetoothTile` support it.

The host does the layout. `controlGroup` puts a tile in the grid of two columns or a range below the grid.

A tile whose service or adapter is missing is dim, and its tooltip says that it is not available. Its page says what is missing. The host sets `batteryAvailable`, and a
computer with no battery has no battery row.

The button at the bottom right asks for the settings with `settingsRequested()`. The host opens its settings app.

No built-in tile supplies a detail view (`detailTitle` and `detailContent`). The network, Bluetooth and audio tiles
name a panel of the bar in `detailPanelId`, and `ControlCenter` shows that panel as a page.

## Use

```qml
import Phosphor.ControlCenter

ControlCenter {
    anchors.fill: parent
    provider: controlCenterController   // Registry-backed, from the shell
    tileIds: ["network", "bluetooth", "audio", "brightness"]
}
```

A tile uses the shared chrome. In this example, `NetworkList` is a view that the tile author supplies. The library
does not have it.

```qml
Tile {
    id: root

    // NetworkHost is registered as a creatable type, not a singleton, so
    // the tile declares its own.
    NetworkHost {
        id: host
    }

    iconName: host.wirelessEnabled ? "wifi" : "wifiOff"
    label: qsTr("Wi-Fi")
    sublabel: host.connectivity === NetworkHost.Full ? qsTr("Connected") : qsTr("Not connected")
    active: host.wirelessEnabled
    // The chevron appears because there is a detail view behind it.
    // `hasDetail` is derived from this, not set.
    detailTitle: qsTr("Wi-Fi")
    detailContent: Component {
        NetworkList {
            host: host
        }
    }
    // No local latch: write the property and let the service's own change
    // signal drive `active` back.
    onToggled: host.wirelessEnabled = !host.wirelessEnabled
}
```

## Presentation is the host's choice

`ControlCenter` draws into the item that is its parent and owns no surface. The
shell decides how it appears:

- As an engine-placed pane: a real toplevel that the placement engine positions, tethered to the chip of the bar
  (the app supplies the placement engine).
- Painted into the surface of the bar, as the floating fallback on an output with no placement engine.
- In a standalone layer-shell popout that `PopoutController` opens.

No choice changes this module. To change the presentation, change the wiring in the shell.

The choice does decide whether the keyboard works. In the bar socket, this surface has no window. The bar asks for
no keyboard interactivity (`keyboardFocus: PanelWindow.None`, which is normal for a panel). Thus the compositor
sends no key to it. The Tab order of the tiles, the Escape of the detail panel and all key handlers of this module
are inert there. In a standalone popout, all of them work. Pointer interaction is the same in each case, and the
keyboard is not the only path to any function here.

## Tiles do not self-latch

The service that the tile binds to drives `Tile.active`. `toggled` only *asks* the service to change. A tile that
latched locally would show a state that the system never reached when a request failed or another client changed
the state. Thus `active` follows the echo of the service.

## Tests

`tests/` is a QtQuickTest harness for the registry-agnostic contract of the host: the order in which tiles are made,
a provider that returns null, the detail-view routing and the rebuild path. The provider in those tests is a plain
QML object with `createTile(id, parent)`. This is the same seam that the shell fills with a registry-backed
controller.

The acceptance demo is `../../examples/phosphor-control-center-demo/`. It is a plain window that hosts the panel
over the real services. A tile whose service is missing on the machine is dim, and does not disappear.

## Dependencies

- Qt6 >= 6.11 Core / Gui / Qml / Quick. This module is QML only. It builds no C++ library.
- Phosphor.Design of phosphor-components for the tiles, the sliders, the icons, the colors and the motion.
- `phosphor-theme` (`Phosphor.Theme`) for the appearance settings. `phosphor-shell-widgets` (`Phosphor.Widgets`) for
  the surface. In-tree builds link their QML plugins automatically.
- No service dependency. The tiles bind the `Phosphor.Service.*` types that their host registered, so this module
  never links them.
