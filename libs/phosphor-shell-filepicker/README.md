<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-shell-filepicker

The filesystem and places model for a desktop shell file picker dialog. It enumerates directories, matches glob and
MIME filters, resolves thumbnail URLs for raster images, detects save overwrites and validates folder creation.

## Responsibility

The library keeps filesystem traversal, filter evaluation and path validation out of QML and out of portal D-Bus code.

- **Places and volumes.** Reports existing XDG standard directories, user bookmarks from
  `$XDG_CONFIG_HOME/gtk-3.0/bookmarks`, and non-pseudo mounted storage volumes with capacity and UDisks2 eject support.
- **Directory entries.** Sorts folders before files and formats sizes and timestamps. Files are marked unselectable
  when they fail the active filter or when folder mode is active.
- **Safe writes.** Validates new folder names and save filenames against path separators, traversal and control
  characters.

## Key types

| Type | Purpose |
|------|---------|
| `FilePickerModel` | `QObject` model exposing `places`, `breadcrumbs`, `entries`, `filters`, `fileExists`, `saveFiles`, `conflictingSaveFiles`, `navigateTo()`, `createFolder()`, `conflictingFiles()` and `ejectDevice()` |
| `FileFilter`, `FilterRule` | Structured glob and MIME filter definitions matching the `xdg-desktop-portal` filter wire format |
| `registerQmlTypes()` | Registers `FilePickerModel` into `Phosphor.FilePicker` 1.0 |

## Use

Link `PhosphorShellFilePicker::PhosphorShellFilePicker` and call `PhosphorShellFilePicker::registerQmlTypes()` before
loading QML that imports `Phosphor.FilePicker`.

## Dependencies

- `Qt6::Core`, `Qt6::DBus`, `Qt6::Qml`
- [`phosphor-name-order`](../phosphor-name-order/README.md), an internal header: the order of the names.
