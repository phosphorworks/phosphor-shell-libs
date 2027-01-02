<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# PhosphorShellLauncher

The launcher: a spotlight-style search over installed applications, open windows, clipboard history, arithmetic
and shell commands. The singletons of `phosphor-theme` supply its look.

## Responsibility

The directory has two targets. The C++ core library (`PhosphorShellLauncher`) finds and ranks results, and any host
can link it without the UI. The `Phosphor.Launcher` QML module draws the surface. It is themed through
[`phosphor-theme`](../phosphor-theme/README.md) and built on the
[`phosphor-shell-widgets`](../phosphor-shell-widgets/README.md) atoms.

`PhosphorRegistry::ILauncherProvider` (in
[`phosphor-registry`](https://github.com/phosphorworks/phosphor-libs/blob/main/libs/phosphor-registry/README.md))
is the seam. A provider is a pure data source and owns no UI:

| Member | What it does |
| --- | --- |
| `setQuery()` | Gives the text to the provider. |
| `resultsChanged()` | Tells that `results()` now gives a different answer. |
| `activate(id, Primary \| Alternate)` | Does the action of a row. |

`ILauncherProviderFactory` makes the providers. Its `createProvider()` returns an `ILauncherProvider*`, not a bare
`QObject*`.

## Key types

| Component             | Role                                                                                                   |
|-----------------------|--------------------------------------------------------------------------------------------------------|
| `FuzzyMatcher`        | A port of fzf's default `FuzzyMatchV2` scorer, with fzf's constants and bonus table. `matchScore()` computes the score without building match positions, and `perfectScore()` lets an exact-answer provider rank above fuzzy hits. |
| `AppCatalog`          | A QObject-free index of scanned desktop entries with generational `AppHandle` values and precomputed hot tables. Queries scan contiguous arrays into a caller-supplied `std::pmr` buffer. Stack memory covers up to 128 pattern code units and 6400 bytes of DP scratch before falling back to the heap. |
| `DesktopEntry`        | Hand-written parser for a Desktop Entry group: locale fallback, list values, `\s` escapes, `TryExec`, `Exec` with its quotes and field codes. `DesktopEntryScanner` walks the applications directories. For each id, the first directory wins. |
| `LauncherModel`       | The one model that the surface binds. It caches per-provider metadata, ranks rows within each provider, orders providers by their best row, and filters to one provider. It owns no providers. The host calls `addProvider()` for each. |
| `ActionsProvider`     | The actions of the shell. The host gives the list, and the provider reports the activated one through `triggered()`. The user finds an action by its name. |
| `AppsProvider`        | Installed applications backed by `AppCatalog`, scanned again when an applications directory changes. `entriesOf()` gives those of a category. `start()` starts one app, `prepare()` looks it up in another thread first, and `setLaunchCallback()` gives the start of a row to the host. For the same text, name matches rank above keyword and generic-name matches. |
| `PreparedStart`       | An app that `prepare()` found. Its `start()` takes an activation token and starts the app, or gives the reason of a failure. |
| `CalculatorProvider`  | A recursive-descent evaluator (`+ - * / % ^`, parentheses, `sqrt`, `abs`), not a JS engine. A bare number is not a calculation. Enter copies the answer. |
| `CommandProvider`     | Runs the typed line through `/bin/sh -c`. It offers a row only when the first word resolves on `PATH`. Its score is the floor, so an app always ranks above it. Alt+Enter runs it in a terminal. |
| `ClipboardProvider`   | History from `phosphor-service-clipboard`. It reaches the `history` model and `copy`/`remove` by name, so this library does not link the service. Rows are addressed by timestamp, not index. |
| `EmojiProvider`       | Searches the bundled Unicode CLDR RGI base emoji catalog by name, shortcode and keywords. Generates Fitzpatrick skin-tone sequences dynamically, keeps recent picks and copies through a configurable writer. |
| `WindowsProvider`     | Open windows. It is duck-typed over any model with a `toplevel` role whose objects have `title`, `appId` and `activate()`. This keeps the Wayland stack out of this library. It is inert on a compositor without foreign-toplevel. |
| `AppStripModel`       | Combines pinned desktop entries and live toplevels (or native window lists) into one QML-ready model for bar app strips and docks. Supports workspace filtering, per-app or per-window grouping, notification counts, and window actions. |

## Use

The host adds the providers to a `LauncherModel` and gives the model to QML:

```cpp
#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/CalculatorProvider.h>
#include <PhosphorShellLauncher/LauncherModel.h>

using namespace PhosphorShellLauncher;

LauncherModel model;
model.addProvider(new AppsProvider(&model));        // the order of addProvider() is the pill order
model.addProvider(new CalculatorProvider(&model));
engine.rootContext()->setContextProperty(QStringLiteral("LauncherResults"), &model);
```

The surface binds the model:

```qml
import Phosphor.Launcher

Launcher {
    anchors.centerIn: parent
    results: LauncherResults   // the host's LauncherModel
    onActivated: close()
    onDismissed: close()
}
```

## Start of an app

The launcher starts only installed apps, and it asks the user nothing. `AppsProvider::start()` gives the reason when a
start fails. `launch()` writes it to the log.

- **Command.** The reader is the same as for the app links of `phosphor-service-files`
  ([`phosphor-desktop-launch`](../phosphor-desktop-launch/README.md)). `%c`, `%i` and `%k` have their values. A line
  that breaks the Desktop Entry Specification still starts, and the log names the fault. There, these codes have their
  values only as arguments of their own.
- **Activation token.** `LaunchOptions::activationToken` gets to the app, so that the compositor can focus its window.
  To get a token for a row, set `setLaunchCallback()`, ask the compositor, and then call `start()`. `AppStripModel` has
  the same callback. The app never gets the token that the shell got for its own start.
- **Look-up.** `start()` looks for the program, the terminal and the folder on the disk, and a disk that does not answer
  holds the interface. `AppsProvider::prepare()` does this look-up in another thread. Its future has a `PreparedStart`,
  and `PreparedStart::start()` takes the token and starts the app. It gives the reason when the program is gone by then.
  A `StartFailure` tells if the program, the terminal or the working folder is missing, and has a reason for the log.
  The future also ends with one when the application quits first. After 16 look-ups that hang, each other one fails at
  once. `PreparedStart::start()` still waits for the disk when the system opens the program and the working folder.
- **Environment.** The app does not get the variables that `LaunchOptions::removedVariables` names. It also does not get
  `WAYLAND_SOCKET` or the variables of the service manager.
- **Terminal.** `Terminal=true` uses `LaunchOptions::terminalCommand`, or else `xdg-terminal-exec`, or else
  `$TERMINAL -e`. Some terminals of `$TERMINAL` divide the command after `-e` again or give it to a shell. So an unknown
  one gets a value of `%c`, `%i` and `%k` only when it is a plain word. For an exact command, use one of the first two.
  `CommandProvider` has `setTerminalCommand()` and `setRemovedVariables()` for the typed commands.
- **D-Bus.** An app with `DBusActivatable=true` and no `Exec` starts with `org.freedesktop.Application.Activate`. An app
  that has both starts with its command. The call is in `phosphor-desktop-launch`. A file with no `Exec` and no valid
  D-Bus name is not in the list.

## The surface

`Launcher` draws into the item that is its parent and owns no window, like the other surfaces. The shell opens it as
a popout in the center of the screen. The demo puts it in a plain window. It needs only a `results` model. The
other properties are optional.

All keys go to the search field, except while a menu is open:

| Key | Action |
| --- | --- |
| Up/Down | Move the selection. |
| Return | Run the primary action. |
| Alt+Return | Run the alternate action, if the row has one. |
| Tab and Shift+Tab | Cycle the provider filter. |
| Escape | Emit `dismissed`. |

If the provider refuses an activation, the surface stays open.

With a `catalog`, a right-click on an app opens its menu. The menu asks the shell for each action:

- **Pin.** The first entry calls `catalog.togglePinned(id)`.
- **Desktop.** With `hasDesktop`, the second entry is "Add to desktop", or "Remove from desktop" for an app in
  `desktopApps`. It emits `addToDesktopRequested(appId)` or `removeFromDesktopRequested(appId)`. The launcher touches no
  file. `hasDesktop` is false by default, and the shell sets it only while it shows a desktop folder.

The request is the entry that the user read, also when the desktop changed while the menu was open. Each id is that of
the result (`DesktopEntry::id`): the id of the Desktop Entry Specification with one `.desktop` less at the end.

## Tests

`tests/` has fifteen Qt Test suites over the core:

- The matcher orderings, score-only parity, and the exact perfect score.
- The `AppCatalog` generational handle lifecycle, deterministic ranking, and zero-allocation query checks.
- The `AppStripModel` grouping, workspace filtering, notification counts, pin/unpin, and window actions.
- The parser and the scanner over a fixture tree.
- The start of an app, with a small program of the tests in place of each app.
- The gates and the ranking of the pure-logic providers (apps, calculator, command).
- `EmojiProvider` catalog integrity, fuzzy ranking, Fitzpatrick skin-tone synthesis, MRU state persistence and clipboard copy.
- The two model-backed providers against fakes of the sources that they duck-type (clipboard, windows).
- The grouping, ordering, filter and activation of the model.
- A benchmark suite for fuzzy matching, desktop scanning, providers, and model reads.

A QtQuickTest harness tests the keyboard contract of the surface against a fake model. Each claim with a
mutation-shaped failure mode has a test that fails under that mutation. The mutations are: no run-bonus inheritance
in the matcher, no first-directory-wins in the scanner, no best-row ordering in the model, no bare-number gate in
the calculator, no PATH gate for commands and no secondary-field penalty for apps.

The acceptance demo is `../../examples/phosphor-launcher-demo/`. It is a plain window that hosts the surface over
the real providers. Thus it lists the applications, the clipboard and the PATH of the running session.

## Dependencies

- Qt6 >= 6.11 Core for the core library. Gui is a private dependency for the calculator and emoji clipboard calls and
  the `AppStripModel` theme-icon lookup. DBus is a private dependency for the apps that start over D-Bus. Qml /
  Quick / `QtQuick.Shapes` (`Qt6::QuickShapes`) for the QML module.
- [`phosphor-desktop-launch`](../phosphor-desktop-launch/README.md), compiled into this library.
- `phosphor-registry` (`ILauncherProvider`, `ILauncherProviderFactory`) as a public dependency, because the provider
  contract is in the public headers of this library.
- `phosphor-theme` (`Phosphor.Theme`) for the tokens and Motion. `phosphor-shell-widgets` (`Phosphor.Widgets`) for the
  field, pill and row chrome. In-tree builds link their QML plugins automatically.
- At runtime, `xdg-terminal-exec` (or `$TERMINAL`) for the terminal actions of the apps and command providers. If it
  is not there, those activations warn and refuse. The launcher does not fail.
- [`phosphor-name-order`](../phosphor-name-order/README.md), an internal header: the order of the names.
