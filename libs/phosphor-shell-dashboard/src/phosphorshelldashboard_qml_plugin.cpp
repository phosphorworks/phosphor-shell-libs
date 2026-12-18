// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Glue translation unit for qt_add_qml_module. Phosphor.Dashboard is QML
// (StageOverview, Cheatsheet and their helpers) plus the one C++ type
// the sheet reads its chords through (ShortcutCatalog, registered by its
// own QML_ELEMENT); qt_add_qml_module needs a compilation unit for the
// generated plugin and type registrar regardless, and this is it.
