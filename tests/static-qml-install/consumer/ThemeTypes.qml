// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Uses each C++ type of Phosphor.Theme: the two singletons, the two types that
// QML creates and the value type.
import QtQuick
import Phosphor.Theme

Item {
    readonly property bool work: Object.keys(PaletteStore.palette).length > 0 && AppearanceStore.values !== undefined && runner instanceof MatugenRunner && generator instanceof PaletteGenerator
    property templateEngine engine

    MatugenRunner {
        id: runner
    }

    PaletteGenerator {
        id: generator
    }
}
