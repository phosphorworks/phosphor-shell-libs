<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

<!-- BEGIN shared: tools/sync writes this block from workspace/sync/claude-header.md. Change it there. -->
# phosphor-shell-libs

This file has two parts. The rules that every phosphor-works repository follows come first, from the conventions of
the workspace repository, imported below. The sections after them belong to this repository only: what it is, its
layout, how to build and test it, and its own rules, code, skills and agents, and links to the other repositories.
A section here does not repeat a convention. When a section and the conventions disagree, change one of them so
that they agree.

The Claude Code tooling comes from the plugins that `.claude/settings.json` enables and `workspace/tools/setup`
installs. The `phosphor-works` plugin has the command guard, the shared skills (`phosphor-works:build`, `debug`,
`code-audit`, `record-lesson`, `new-repo`), the shared reviewers, and the lesson index, which adds the lessons that
fit each prompt.

@../workspace/claude/conventions.md
<!-- END shared -->

## Overview

The Phosphor shell libraries: Qt 6, C++23 and QML. The theme and popout foundation, the `Phosphor.*` QML surfaces
(bar, control center, launcher, OSD, notifications, lock, picker, dashboard, polkit, power) and the
`phosphor-service-*` system service libraries a Wayland desktop shell is built from. A shell app consumes them. The
tree builds on phosphor-libs and phosphor-components (`Phosphor.Design` and `Phosphor.Style`).

## Layout

- Each library is `libs/<name>/`, added from the root CMakeLists.txt in dependency order. Public headers are in
  `libs/<name>/include/<Namespace>/` and are included as `<Namespace/Header.h>` (`<PhosphorTheme/PaletteStore.h>`).
  The C++ namespace matches the include folder (`PhosphorTheme`, `PhosphorServiceNightLight`, `PhosphorShellLauncher`).
- A shared library has CMake target `<Namespace>` with the alias `<Namespace>::<Namespace>` and an export header
  from `generate_export_header`, `<Namespace>/<lowercase>_export.h` with the macro `<UPPERCASE>_EXPORT`
  (`PHOSPHORTHEME_EXPORT`). `phosphor-shell-launcher` differs: its header is generated under `include/` and the
  macro comes from `BASE_NAME PHOSPHORSHELLLAUNCHER`. Copy a neighbor's block when you add a library.
- `phosphor-desktop-launch` is an internal OBJECT library. `phosphor-shell-launcher` and `phosphor-service-files`
  compile it into themselves. It has no package and no installed header.
- `phosphor-name-order` is one internal header, the order of names that a person reads. `NameOrder` of
  `Phosphor.Widgets` gives it to QML. It has no package, and the header is not installed.
- A QML module is a STATIC `<Namespace>Qml` target (alias `<Namespace>::<Namespace>Qml`) with QML in
  `libs/<name>/qml/Phosphor/<Module>/`. The surfaces (`phosphor-shell-bar` and the other `phosphor-shell-*`
  surface libraries) are QML modules only. `phosphor-shell-launcher`, `phosphor-shell-notifications` and
  `phosphor-shell-filepicker` also have a shared library, with their models.
- Every STATIC QML module is installed and exported with its plugin, as in phosphor-libs
  (`phosphor_install_static_qml_module()`): in the export set of its library's package, or for a surface in a
  package of its own, which `phosphor_shell_libs_install_qml_package()` (`cmake/PhosphorShellLibsQml.cmake`)
  writes. Each package config makes the Qt name of the plugin (`PhosphorShellBarQmlplugin`) an alias, so a consumer
  links the same names as with the tree. A new module gets the same rules, and its package config finds what the
  module links. The test `phosphor_shell_libs_static_qml_install` (`tests/static-qml-install/`) builds a program
  against an install of the tree.
- `examples/` holds demos and command-line acceptance harnesses. The Nix flake strips it from its source tree. Its
  files are `GPL-3.0-or-later`.
- `cmake/PhosphorShellLibsDependencies.cmake` pins phosphor-libs and phosphor-components. `nix/package.nix` repeats
  both pins.
- The Nix package builds the pinned phosphor-libs (`nix/phosphor-libs.nix`) and phosphor-components
  (`nix/phosphor-components.nix`) as separate derivations. It links them with `-DPHOSPHOR_LIBS_INSTALLED=ON` and
  `-DPHOSPHOR_COMPONENTS_INSTALLED=ON`, and propagates both. The phosphor-libs tree is then only unpacked, for its
  CMake modules, and the root finds the packages that `PHOSPHOR_SHELL_LIBS_PHOSPHOR_PACKAGES` lists
  (`cmake/PhosphorShellLibsDependencies.cmake`). A library here that links a new phosphor-libs package adds it to
  that list, or only the Nix build fails.

## Build and test

```sh
cmake --workflow --preset dev            # configure into build/, build, test
ctest --test-dir build -R <name>         # one test
```

`phosphor-works:build` has the rest: the memory cap, the non-unity and no-PCH gate, the warning check and the offline
archives. The first configure downloads the pinned phosphor-libs and phosphor-components into `.cache/cpm`. CI is the
shared C++ CI of the workspace repository (`cpp-ci.yml`): the `dev` preset on Arch and on Fedora 44 (Qt 6.11), with
`QT_QPA_PLATFORM=offscreen`, and the Nix flake.

## Rules

### Layers

- Suite dependencies are phosphor-libs and phosphor-components (`Phosphor.Design` and `Phosphor.Style` for `phosphor-shell-*` surfaces).
  Nothing here links phosphor-engine-libs or an app, and no tracked file names an app. A setting or path that belongs
  to the app comes in from the app (`phosphor-service-nightlight` takes its settings through setters).
- Foundation: `phosphor-theme`, then `phosphor-popout`, then `phosphor-shell`, then `phosphor-shell-widgets`.
  The surfaces build on `Phosphor.Design`, the theme and widgets (some also on `phosphor-shell` or
  `phosphor-wayland`).
- A service library links phosphor-libs and Qt only. It never links phosphor-components. `phosphor-service-icontheme`
  is the one exception inside the services: `phosphor-service-sni` and `phosphor-service-notifications` link it, so it
  configures first.
- Services and surfaces do not link each other. The app connects a service to the surface that shows it.
- Keep the `add_subdirectory` order in the root CMakeLists.txt in step with these links.
- `tools/check-app-names.py` fails CI when a tracked file names an app. The release history in `CHANGELOG.md` is the
  only exception. `workspace/tools/sync` writes the script, so change it in the workspace repository.

### Compositor neutrality

The libraries assume no particular compositor. They use standard and
wlroots-family Wayland protocols, and report a missing global as a normal state (`supported` or `available` false),
never a crash.

- Workspaces are ext-workspace-v1 (`libs/phosphor-shell/protocols/`). Toplevels are wlr-foreign-toplevel. Night light
  is wlr-gamma-control (`libs/phosphor-service-nightlight/protocols/`). Lock is ext-session-lock-v1 through
  phosphor-wayland. Clipboard history is ext-data-control-v1 through phosphor-wayland, which falls back to
  wlr-data-control on a compositor that has only that one.
- These libraries target standard and wlroots-family Wayland compositors only. They never target KWin or KDE Plasma,
  and nothing talks to `org.kde.KWin`, reads `kwinrc` or uses a KWin-only protocol.
- A vendored protocol XML keeps its own license. Add each one to the third-party table in `README.md`.

### License

Every library file, tests included, is `LGPL-2.1-or-later`. The demos under `examples/` are `GPL-3.0-or-later`. Code
that moves in from an app or an example is a relicense (see the conventions).

## Code

### QML

- Each `qt_add_qml_module` file list sets `QT_RESOURCE_ALIAS` to the basename, so the resource path matches the
  URI. Without it, a module's QML singletons do not resolve inside the same module.
- Put a module the QML needs under `DEPENDENCIES`, not `IMPORTS`. An `IMPORTS` entry injects that module's
  unqualified names into every file, which can shadow the `Phosphor.Theme` singleton.
- Colors, motion and state layers come from `Phosphor.Theme` (`Theme`, `Tokens`, `Motion`, `StateLayer`).
- Only `phosphor-theme` also builds a SHARED plugin, which a program loads at run time (`PhosphorThemeQmlShared`,
  option `PHOSPHOR_THEME_QML_INSTALL`, default ON). The other modules are STATIC only and link into the app.

## Other repositories

### How apps consume it

- An app pins one commit in its `cmake/<Project>Dependencies.cmake` and adds this tree with CPM after phosphor-libs.
  The app's phosphor-libs pin is then the one in use: `phosphor_shell_libs_add_phosphor_libs()` sees `PhosphorIpc` and
  fetches nothing.
- Build an app against a local checkout with `-DCPM_phosphor-shell-libs_SOURCE=<dir>`, or use the workspace
  superbuild (the preset of the app in `../workspace`), which sets that for every library.
- After a change merges here, move the pin of each app (VERSION, URL, FILE and SHA256 together, in its dependencies
  file and its Nix recipe). When this tree needs a newer phosphor-libs, move this repository's pin and the app's
  phosphor-libs pin together.
- An app links each STATIC module with its generated plugin target (`PhosphorShellBar::PhosphorShellBarQml` and
  `PhosphorShellBarQmlplugin`). A new module needs both in the app. The Nix package of an app builds this tree as a
  derivation of its own and links the installed packages (`PHOSPHOR_SHELL_LIBS_INSTALLED`), so a new package also
  goes into the package list of that recipe.

### As a subproject

- The root CMakeLists.txt sets `PHOSPHOR_SHELL_LIBS_TOP_LEVEL`. Only the top level sets the C++ standard, ccache,
  ECM and the KDE settings, `QT_NO_CAST_FROM_ASCII`, `CMAKE_UNITY_BUILD`, `ENABLE_PCH`, `BUILD_TESTING` and the
  feature summary. As a subproject the app's values are in force. An `option()` outside that block (such as
  `PHOSPHOR_THEME_QML_INSTALL`) is a cache entry in the app's tree too.
- The Qt lookups (private modules included) run at this scope before phosphor-libs is added, so its IMPORTED
  targets are visible to every library here. Keep new `find_package` calls for shared targets in that block.
- Test helpers come from phosphor-libs through `PHOSPHOR_LIBS_CMAKE_DIR` (`PhosphorTestIsolation`,
  `PhosphorTestPch`). Each tests `CMakeLists.txt` includes `PhosphorTestIsolation.cmake` with
  an `EXISTS` guard on that variable. Keep that form, not a relative path.
- The top level calls `phosphor_share_test_pch()` once, for this tree's tests and phosphor-libs'. An app that adds
  this tree makes the same call itself.
- A library's tests build when `BUILD_TESTING` is on, also in an app's tree.

## Where things are

| Library | What it is |
| --- | --- |
| `phosphor-theme` | Palette and appearance stores, in-process palette generator, template fan-out, `Phosphor.Theme` singletons |
| `phosphor-popout` | Popout coordinator: lifetime, focus and exclusivity, `Phosphor.Popout` |
| `phosphor-shell` | Shell infrastructure and `Phosphor.Shell` (`PerScreen`, popup and floating windows, toplevels, workspaces) |
| `phosphor-shell-widgets` | `Phosphor.Widgets`, the M3 atom library |
| `phosphor-shell-bar` | `Phosphor.Bar`, the connected-corner bar |
| `phosphor-shell-control-center` | `Phosphor.ControlCenter` tile surface |
| `phosphor-shell-dashboard` | `Phosphor.Dashboard`, the keybind cheatsheet |
| `phosphor-shell-desktop` | `Phosphor.Desktop`, the desktop icons and their places on each monitor |
| `phosphor-shell-launcher` | Launcher providers, matcher, `.desktop` scanner, `Phosphor.Launcher` |
| `phosphor-shell-lock` | `Phosphor.Lock` lockscreen surface |
| `phosphor-shell-notifications` | `Phosphor.Notifications` notification center, cards and rules |
| `phosphor-shell-picker` | `Phosphor.Picker` appearance workspace and wallpaper surface |
| `phosphor-shell-filepicker` | Filesystem, places and filter model (`FilePickerModel`, `Phosphor.FilePicker`) |
| `phosphor-shell-polkit` | `Phosphor.Polkit` authentication prompt |
| `phosphor-shell-power` | `Phosphor.Power` session menu, and the dialog when an app holds the end of the session |
| `phosphor-service-*` | One system service each: bluetooth, brightness, clipboard, files, icontheme, lock, mpris, network, nightlight, notifications, pipewire, polkit, session, sni, upower |
| Demos and CLIs | `examples/` |
| Dependency pins | `cmake/PhosphorShellLibsDependencies.cmake`, `nix/package.nix` |
