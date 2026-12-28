// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Glue translation unit for qt_add_qml_module. PaletteStore and its
// siblings carry the QML_ELEMENT / QML_SINGLETON macros on the class
// declaration, and qt_generate_foreign_qml_types() in CMakeLists.txt
// registers them. This file is the conventional "plugin main" entry
// point and exists so the module always has at least one C++ source.
