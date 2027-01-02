<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# Changelog

This file records each release of phosphor-shell-libs, the desktop shell service and surface libraries.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). The versions follow
[Semantic Versioning](https://semver.org/spec/v2.0.0.html), as the phosphor-works conventions say.

## [Unreleased]

### Fixed

- phosphor-shell: `PerScreen` makes no delegate for a monitor that is gone. (phosphorworks/workspace#504)
- phosphor-shell: `ScreenModel` no longer reads the screen of a primary monitor that went away, and
  `PerScreenPanels` makes no panel for such a row. Before, the shell crashed when the primary monitor went away.
  (phosphorworks/workspace#486)
- phosphor-service-sni: a tray app that starts after the host took over `org.kde.StatusNotifierWatcher` from a different
  shell shows its item. The host did not register with its own watcher then. Thus the watcher told that there is no
  host, and some apps, such as Chromium, waited for one.
- phosphor-service-brightness: a `BrightnessHost` that goes away no longer waits for the thread that talks to the
  external monitors. A call of libddcutil can hang, and the close of the control center then stopped the shell for 15 s
  and more. All hosts of a process now share one thread, which initializes libddcutil one time. A brightness that a
  host asked for before it went away still reaches the monitor.
- phosphor-service-brightness: the second `BrightnessHost` of a process finds the external monitors. Before, its
  initialization of libddcutil failed, because the first host had done it already.
- phosphor-shell-lock: with two monitors, each `LockSurface` covers the monitor of its `screen`. Before, both lock
  surfaces went to one monitor, and the compositor ended the shell while the session was locked.
- phosphor-shell-polkit, phosphor-shell-bar: Undo no longer brings a password back after the authentication dialog or the
  Wi-Fi page cleared its field, or the code of a Bluetooth device. Before, the button that shows the password could then
  show it.
- phosphor-shell-bar: the code that the user types for a Bluetooth device no longer goes to the accessibility bus in plain
  text when the page changes.
- phosphor-shell-bar: the Return key no longer accepts the pairing of a Bluetooth device from the hidden field of its PIN.
  Before, a key that stayed down after the PIN also answered the next question of the device.
- phosphor-shell-bar: `PanelFrame` shows its scroll bar only when the content is taller than the frame.
- A configure tries the download of CPM.cmake again after a network fault, and the fetch script
  (`-DPHOSPHOR_DEPS_FETCH=<dir>`) does the same for each archive. Each makes three tries at most. A 404 or a wrong
  hash still stops it at once.

## [0.2.0] - 2026-12-04

### Added

- The STATIC QML modules are installed and exported with their plugins, as in phosphor-libs 0.2.0. A program that
  links an installed phosphor-shell-libs links `<Package>::<Package>Qml` and `<Package>Qmlplugin`, as with the tree.
  The surface libraries, which had no install rules, each install a package of their own (`PhosphorShellBar`,
  `PhosphorShellWidgets` and the others), with the headers of `phosphor-shell-lock` and `phosphor-shell-picker`. The
  qmldir files are in `<libdir>/phosphor-libs/qml`, and `<Package>_STATIC_QML_IMPORT_PATH` names that directory for
  `qt_import_qml_plugins()`.
- An app can embed the libraries (phosphor-libs' `PHOSPHOR_EMBED_APP`): the install then holds only the shared
  libraries that the app's programs link, in the app's own directory. Every install rule goes through the functions of
  phosphor-libs' `cmake/PhosphorSuite.cmake`.
- `phosphor-theme` names all 50 Material 3 color roles that matugen 4.2 gives. `TokenNames` had 22 of them. The
  built-in palette has a value for each role, and `Theme` has an accessor for each. `TokenNames::MaterialRoles` lists
  the roles, and `MaxPaletteTokens` is the largest number of tokens in a palette.

### Changed

- The libraries build against phosphor-libs 0.2.0 (commit `f07072a3`), whose phosphor-ipc API changed.
- The Light preset of the picker sets every Material 3 role. Before, a role that it left out kept the value of the
  palette that was active before it.
- A palette can hold 96 tokens. The limit was 48, which is less than the 50 roles of a matugen palette.
- The libraries' tests build only in this repository's own build, or in a library configured on its own. An app or
  the workspace superbuild that adds the tree with `BUILD_TESTING` on no longer builds them.
- The clipboard history service watches the clipboard through `ext-data-control-v1` when the compositor has it
  (phosphor-libs `bcad89a2`), and through `wlr-data-control` only when it does not. On KWin, which has only the ext
  protocol, clipboard history now works.

### Fixed

- `phosphor-shell` installs `PhosphorShell/QmlRegistration.h`, which declares `registerQmlTypes()`. A program that
  linked the installed library could not register the `Phosphor.Shell` types.

## [0.1.0] - 2026-11-26

The first release. It has 28 libraries: `phosphor-popout`, `phosphor-service-bluetooth`, `phosphor-service-brightness`, `phosphor-service-clipboard`, `phosphor-service-icontheme`, `phosphor-service-lock`, `phosphor-service-mpris`, `phosphor-service-network`, `phosphor-service-nightlight`, `phosphor-service-notifications`, `phosphor-service-pipewire`, `phosphor-service-polkit`, `phosphor-service-session`, `phosphor-service-sni`, `phosphor-service-upower`, `phosphor-shell-bar`, `phosphor-shell-control-center`, `phosphor-shell-dashboard`, `phosphor-shell-launcher`, `phosphor-shell-lock`, `phosphor-shell-notifications`, `phosphor-shell-osd`, `phosphor-shell-picker`, `phosphor-shell-polkit`, `phosphor-shell-power`, `phosphor-shell-widgets`, `phosphor-shell`, `phosphor-theme`. The tag `v0.1.0` is commit `5bfa3764`, which Lambent pins.

[Unreleased]: https://github.com/phosphor-works/phosphor-shell-libs/compare/v0.2.0...HEAD
[0.2.0]: https://github.com/phosphor-works/phosphor-shell-libs/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/phosphor-works/phosphor-shell-libs/releases/tag/v0.1.0
