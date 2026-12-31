// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Widgets as Widgets

// The bar. The picture at the top is the bar itself, which the host draws. The user selects a part,
// and the list below has the widgets of that part in their order.
Column {
    id: root
    required property var controller
    property var availableWidgets: []
    // The apps that are in the tray now, each { key, text }. The host gives them.
    property var trayApps: []
    // The bar with its widgets, which the page gives its size. The item can have a property `part`, the
    // part that the list shows.
    property Component barPreview: null
    property string part: "left"
    readonly property var layout: Appearance.settings.barLayout
    readonly property var parts: ["left", "center", "right"]
    readonly property var used: parts.reduce((result, part) => result.concat(widgetsOf(part)), [])
    readonly property var hiddenWidgets: availableWidgets.filter(id => !used.includes(id))
    readonly property var names: ({
            launcher: qsTr("Launcher"),
            appstrip: qsTr("Apps"),
            focusedapp: qsTr("App that has the focus"),
            media: qsTr("Media"),
            placementmap: qsTr("Map of the windows"),
            workspaces: qsTr("Workspaces"),
            clock: qsTr("Clock"),
            compositor: qsTr("Layout of the windows"),
            notification: qsTr("Notifications"),
            tray: qsTr("Tray"),
            controlcenter: qsTr("Status"),
            appearance: qsTr("Appearance"),
            power: qsTr("Power"),
            systemmetrics: qsTr("System numbers"),
            spacer: qsTr("Space")
        })
    readonly property var icons: ({
            launcher: "phosphor",
            appstrip: "more",
            focusedapp: "window",
            media: "music",
            placementmap: "tiling",
            workspaces: "layers",
            clock: "clock",
            compositor: "tiling",
            notification: "bell",
            tray: "tray",
            controlcenter: "wifi",
            appearance: "palette",
            power: "power",
            systemmetrics: "chip",
            spacer: "minus"
        })
    spacing: Design.Metrics.gapLoose
    Component.onCompleted: part = _partOf(controller.chosenWidget) || "left"

    function widgetsOf(part: string): var {
        return Array.from(layout[part] || []).reduce((result, group) => result.concat(Array.from(group).map(String)), []);
    }
    // Changes how one icon of the tray or of the status widget shows.
    function setPolicy(setting: string, key: string, policy: string): void {
        AppearanceStore.setValue(setting, Object.assign({}, Appearance.settings[setting], {
            [key]: policy
        }));
    }
    function nameOf(id: string): string {
        return names[id] || id;
    }
    function partName(part: string): string {
        return part === "left" ? qsTr("Left") : part === "center" ? qsTr("Center") : qsTr("Right");
    }
    function showPart(part: string): void {
        if (menu.activeFocus)
            partChoice.forceActiveFocus(Qt.OtherFocusReason);
        menu.shown = false;
        root.part = part;
        // The page opens on this part the next time.
        controller.chosenWidget = widgetsOf(part)[0] || "";
    }
    function removeWidget(id: string, ring: bool): void {
        AppearanceStore.moveWidget(id, "", -1);
        // With no row left, the button that brings a widget back has the focus.
        Qt.callLater(() => {
            if (removeRows.count === 0)
                focusHeader(ring ? Qt.TabFocusReason : Qt.OtherFocusReason);
        });
    }
    function focusHeader(reason: int): void {
        (addButton.enabled ? addButton : partChoice).forceActiveFocus(reason);
    }
    function _partOf(id: string): string {
        return parts.find(part => widgetsOf(part).includes(id)) || "";
    }

    Rectangle {
        objectName: "barPreview"
        width: parent.width
        height: Math.round(Design.Metrics.barHeight * preview.scale) + 2 * Design.Metrics.space16
        visible: root.barPreview !== null
        radius: Design.Metrics.radiusCard
        color: Design.Theme.desktop
        clip: true
        Loader {
            id: preview
            // The bar is as wide as the page and a little smaller than on the screen, so that its
            // widgets stay readable. Widgets with no room fold, as they do on a small screen.
            anchors.centerIn: parent
            width: (parent.width - 2 * Design.Metrics.space12) / scale
            height: Design.Metrics.barHeight
            scale: 0.8
            // The picture takes no input: the page changes the bar.
            enabled: false
            sourceComponent: root.barPreview
            Binding {
                target: preview.item
                when: preview.item !== null && preview.item.part !== undefined
                property: "part"
                value: root.part
            }
        }
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("The bar")
    }

    Column {
        width: parent.width
        spacing: Design.Metrics.gapLoose
        Row {
            spacing: Design.Metrics.gap
            LookSegmented {
                id: partChoice
                objectName: "barPart"
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("Part of the bar")
                options: root.parts.map(part => ({
                            value: part,
                            text: root.partName(part)
                        }))
                current: root.part
                onChosen: part => root.showPart(part)
            }
            Design.PushButton {
                id: addButton
                objectName: "addWidget"
                anchors.verticalCenter: parent.verticalCenter
                enabled: root.hiddenWidgets.length > 0
                text: qsTr("Add a widget")
                onClicked: menu.openAt(addButton, partChoice.width + Design.Metrics.gap, 0, "", root.hiddenWidgets.map(id => ({
                            id: id,
                            label: root.nameOf(id),
                            icon: root.icons[id] || "box"
                        })))
            }
        }
        Item {
            width: parent.width
            // The menu goes over the list, and the page is as high as the higher one of the two.
            height: Math.max(list.implicitHeight, empty.visible ? empty.implicitHeight : 0, menu.shown ? menu.anchorY + menu.items.length * (Design.Metrics.controlHeight + Design.Metrics.space6) + 2 * Design.Metrics.space6 : 0)
            Design.ReorderList {
                id: list
                objectName: "barWidgets"
                width: parent.width - remove.width - Design.Metrics.space8
                model: root.widgetsOf(root.part).map(id => ({
                            id: id,
                            text: root.nameOf(id),
                            icon: root.icons[id] || "box"
                        }))
                onMoved: (from, to) => {
                    const id = model[to].id;
                    // The move replaced the binding, and the store can refuse the change.
                    model = Qt.binding(() => root.widgetsOf(root.part).map(widget => ({
                                    id: widget,
                                    text: root.nameOf(widget),
                                    icon: root.icons[widget] || "box"
                                })));
                    AppearanceStore.moveWidget(id, root.part, to);
                }
            }
            Column {
                id: remove
                anchors.right: parent.right
                Widgets.KeyedRepeater {
                    id: removeRows
                    entries: root.widgetsOf(root.part)
                    keyOf: id => id
                    subjectOf: () => root.part
                    fallback: partChoice
                    Row {
                        id: removeCell
                        required property string key
                        readonly property string modelData: removeRows.entryOf(key)
                        readonly property Item control: removeButton
                        height: Design.Metrics.listRowHeight
                        Design.IconButton {
                            id: moveButton
                            objectName: "move-" + removeCell.modelData
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "more"
                            text: qsTr("Move %1 to another part").arg(root.nameOf(removeCell.modelData))
                            onClicked: menu.openAt(moveButton, remove.x, removeCell.y + removeCell.height, removeCell.modelData, root.parts.filter(part => part !== root.part).map(part => ({
                                        id: "to-" + part,
                                        label: qsTr("Move to: %1").arg(root.partName(part)),
                                        icon: "bar"
                                    })))
                        }
                        Design.IconButton {
                            id: removeButton
                            objectName: "remove-" + removeCell.modelData
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "close"
                            text: qsTr("Remove %1 from the bar").arg(root.nameOf(removeCell.modelData))
                            onClicked: root.removeWidget(removeCell.modelData, removeButton.visualFocus)
                        }
                    }
                }
            }
            Design.EmptyState {
                id: empty
                width: parent.width
                visible: list.model.length === 0
                iconName: "bar"
                text: qsTr("No widgets in this part")
            }
            Design.ContextMenu {
                id: menu
                objectName: "addWidgetMenu"
                anchors.fill: parent
                z: 1
                // The widget that the menu moves. Empty while the menu adds one.
                property string widget: ""
                // The button that opened the menu, while it is still there.
                property Item opener: null
                property int reason: Qt.OtherFocusReason
                accessibleName: widget ? qsTr("Move %1 to another part").arg(root.nameOf(widget)) : qsTr("Add a widget")
                function openAt(source: Item, x: real, y: real, id: string, entries: var): void {
                    opener = source;
                    reason = source.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason;
                    widget = id;
                    open(x, y, entries);
                    currentIndex = 0;
                    forceActiveFocus();
                }
                onTriggered: id => {
                    if (id.startsWith("to-")) {
                        opener = null;
                        AppearanceStore.moveWidget(widget, id.slice(3), -1);
                    } else
                        AppearanceStore.moveWidget(id, root.part, -1);
                }
                onActiveFocusChanged: if (!activeFocus)
                    shown = false
                // The change of the row comes after this signal.
                onClosed: Qt.callLater(() => {
                    if (opener && opener.enabled)
                        opener.forceActiveFocus(reason);
                    else
                        root.focusHeader(reason);
                })
            }
        }
    }

    LookCard {
        text: qsTr("Position")
        LookChoice {
            text: qsTr("Edge of the screen")
            setting: "edge"
            options: [
                {
                    value: "top",
                    text: qsTr("Top")
                },
                {
                    value: "bottom",
                    text: qsTr("Bottom")
                }
            ]
        }
        LookRange {
            text: qsTr("Distance from the edge")
            setting: "barInset"
        }
        LookToggle {
            text: qsTr("Panels join the bar")
            setting: "drawerFused"
        }
        LookToggle {
            text: qsTr("Media")
            setting: "media"
        }
        Design.SettingRow {
            text: qsTr("Default widgets")
            Design.PushButton {
                text: qsTr("Restore")
                Accessible.name: qsTr("Restore the default widgets")
                onClicked: AppearanceStore.resetBarLayout()
            }
        }
    }

    // The settings of a widget show with the part that has the widget.
    LookCard {
        objectName: "trayCard"
        visible: root.trayApps.length > 0 && root.widgetsOf(root.part).includes("tray")
        text: qsTr("Tray")
        Widgets.KeyedRepeater {
            id: trayRows
            entries: root.trayApps
            keyOf: app => app.key
            fallback: partChoice
            LookToggle {
                required property string key
                readonly property var modelData: trayRows.entryOf(key)
                objectName: "tray-" + modelData.key
                text: modelData.text
                checked: Appearance.settings.trayVisibility[modelData.key] !== "hidden"
                onToggled: on => root.setPolicy("trayVisibility", modelData.key, on ? "auto" : "hidden")
            }
        }
    }

    LookCard {
        objectName: "statusCard"
        visible: root.widgetsOf(root.part).includes("controlcenter")
        text: qsTr("Status")
        Repeater {
            model: [["wifi", qsTr("Network")], ["bluetooth", qsTr("Bluetooth")], ["audio", qsTr("Sound")], ["battery", qsTr("Battery")]]
            LookToggle {
                required property var modelData
                objectName: "status-" + modelData[0]
                text: modelData[1]
                checked: Appearance.settings.statusVisibility[modelData[0]] !== "hidden"
                // The defaults: the battery icon comes only on a computer that has one, and the
                // Bluetooth icon only with a connected device.
                onToggled: on => root.setPolicy("statusVisibility", modelData[0], !on ? "hidden" : ["battery", "bluetooth"].includes(modelData[0]) ? "auto" : "always")
            }
        }
        LookToggle {
            text: qsTr("Percent of the battery")
            setting: "statusBatteryPercent"
        }
        Design.SettingRow {
            text: qsTr("Other icons and their order")
            Design.PushButton {
                text: qsTr("Arrange")
                Accessible.name: qsTr("Arrange the status icons")
                onClicked: root.controller.requestPanel("status-icons")
            }
        }
    }

    LookCard {
        objectName: "numbersCard"
        visible: root.widgetsOf(root.part).includes("systemmetrics")
        text: qsTr("System numbers")
        LookField {
            objectName: "numbersRow"
            text: qsTr("Numbers")
            readonly property string chosen: Array.from(Appearance.settings.statsMetrics).join()
            // The one or the three numbers of the bar. Another set, from the panel of the numbers, shows as
            // it is.
            options: [["cpu", qsTr("Processor")], ["memory", qsTr("Memory")], ["gpu", qsTr("Graphics card")], ["cpu,gpu,memory", qsTr("All three")]].concat(["cpu", "memory", "gpu", "cpu,gpu,memory"].includes(chosen) ? [] : [[chosen, qsTr("Your selection")]]).map(entry => ({
                        value: entry[0],
                        text: entry[1]
                    }))
            value: chosen
            onPicked: metrics => AppearanceStore.setValue("statsMetrics", metrics.split(","))
        }
        LookRange {
            text: qsTr("Time between two values")
            setting: "statsInterval"
            minimum: 1
            maximum: 10
            unit: "s"
        }
    }
}
