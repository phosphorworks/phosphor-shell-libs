// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

QuickDetailFrame {
    id: root
    required property var controller
    signal appearanceRequested(string page)
    title: i18n("Dark mode")
    readonly property var choices: [
        {
            mode: "light",
            title: i18n("Light"),
            icon: "sun"
        },
        {
            mode: "dark",
            title: i18n("Dark"),
            icon: "moon"
        },
        {
            mode: "system",
            title: i18n("Follow system"),
            icon: "screen"
        }
    ]
    function choose(index): void {
        const choice = root.choices[index];
        if (choice.mode !== "system" || root.controller.systemAvailable) {
            rows.itemAt(index).forceActiveFocus(Qt.TabFocusReason);
            root.controller.setMode(choice.mode);
        }
    }
    PanelMessage {
        objectName: "darkModeError"
        kind: "error"
        text: root.controller.error
    }
    PanelMessage {
        objectName: "darkModePreview"
        text: root.controller.previewActive ? i18n("Appearance is open. Apply the preview there to save it.") : ""
    }
    Column {
        width: parent.width
        Accessible.role: Accessible.Grouping
        Accessible.name: i18n("Color mode")
        Repeater {
            id: rows
            model: root.choices
            delegate: PanelRow {
                required property int index
                required property var modelData
                objectName: "colorMode_" + modelData.mode
                radio: true
                text: modelData.title
                // The panel shows the mode of the system only while the controller knows it. While the
                // shell has a mode of its own, the controller can read the mode of the shell.
                value: modelData.mode !== "system" || !root.controller.systemAvailable || !root.controller.systemKnown ? "" : root.controller.systemDark ? i18n("Dark") : i18n("Light")
                description: modelData.mode === "system" && !root.controller.systemAvailable ? i18n("The system preference is unavailable.") : ""
                icon: modelData.icon
                selected: root.controller.mode === modelData.mode
                enabled: modelData.mode !== "system" || root.controller.systemAvailable
                onClicked: root.choose(index)
                Keys.onDownPressed: event => {
                    root.choose((index + 1) % (root.controller.systemAvailable ? 3 : 2));
                    event.accepted = true;
                }
                Keys.onUpPressed: event => {
                    const count = root.controller.systemAvailable ? 3 : 2;
                    root.choose((index + count - 1) % count);
                    event.accepted = true;
                }
            }
        }
    }
    PanelExtra {
        shown: !root.controller.systemAvailable
        bottomPadding: 0
        PanelProblem {
            objectName: "darkModeNoSystem"
            text: i18n("The system gives no color preference.")
            action: i18n("Try again")
            onActivated: root.controller.refresh()
        }
    }
    PanelRow {
        objectName: "darkModeStyle"
        text: i18n("Style settings")
        icon: "palette"
        onClicked: root.appearanceRequested("style")
    }
}
