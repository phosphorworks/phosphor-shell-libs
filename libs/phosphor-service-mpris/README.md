<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-mpris

This library finds and controls MPRIS2 (`org.mpris.MediaPlayer2.*`) media players for Phosphor-based desktop shells.

## Responsibility

The library watches the session bus for MPRIS players. It shows their metadata and playback state, and sends
transport controls to them. It has no UI. The shell decides how to show a now-playing card, a transport bar or a
media pop-out.

## Key types

| Type | Role |
| --- | --- |
| `MprisStore` | QObject-free player state store backed by a generational slot map (`MprisPlayerHandle`) and dense hot/cold arrays. Runs property sanitization, metadata updates, coalesced position ticks, and artwork retries using caller-provided `std::pmr` scratch buffers. |
| `MprisPlayer` | Thin QObject facade for one player. Reads identity, track metadata, playback state, position, volume, loop, shuffle, and capabilities from `MprisStore`. Sends transport controls over D-Bus. |
| `MprisHost` | Watches the session bus with global `NameOwnerChanged`, `PropertiesChanged`, and `Seeked` subscriptions. Owns `MprisStore`, runs coalesced timers, materializes `MprisPlayer` facades lazily, and exposes `store()`. `currentPlayer` is the player that the shell shows and that a command without a name means. Use one host for each program, so that all surfaces show the same player. |
| `MprisPlayerModel` | `QAbstractListModel` reading directly from `MprisStore` through `MprisPlayerHandle` entries. Roles `player`, `identity`, `playbackState`, `trackTitle`, `trackArtist`, `artUrl`. |

## Use

In the C++ composition root of the shell:

```cpp
#include <PhosphorServiceMpris/QmlRegistration.h>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    PhosphorServiceMpris::registerQmlTypes();
    // ... load shell.qml
}
```

A QML consumer:

```qml
import Phosphor.Service.Mpris 1.0

MprisHost { id: mpris }
MprisPlayerModel { id: players; host: mpris }

Label { text: mpris.currentPlayer?.trackTitle ?? "" }

Repeater {
    model: players
    delegate: Label {
        text: identity + " · " + trackTitle + " · " + trackArtist
    }
}
```

## Design notes

- **Async D-Bus.** All property fetches go through `QDBusPendingCallWatcher`. A player that is slow to respond never
  blocks the GUI thread.
- **PropertiesChanged + NameOwnerChanged.** `NameOwnerChanged` for `org.mpris.MediaPlayer2.*` services finds the
  players. `PropertiesChanged` brings the property updates. Both connect through `QDBusConnection::connect` with a
  SLOT() string, because the Qt D-Bus API has no overload for these signals that takes a lambda.
- **Data-oriented store and lazy facades.** `MprisHost` stores all discovered player state in the QObject-free
  `MprisStore` and runs one coalesced position timer and one coalesced artwork retry timer for all players.
  `MprisHost` creates `MprisPlayer` QObject facades on demand when callers read `playerAt()`, `players()`, or
  `PlayerRole`, or connect to `playerAdded` or `playerRemoved`.
- **Handle mirror.** `MprisPlayerModel` stores its own vector of `MprisPlayerHandle` values and reads model roles
  directly from `MprisStore`. Thus the `beginInsertRows` and `endRemoveRows` boundaries of the model always enclose
  the real change without per-player signal connections.

## Dependencies

- Qt6 ≥ 6.6 (Core, Qml, DBus)
- A running session bus with one or more `org.mpris.MediaPlayer2.*` players
