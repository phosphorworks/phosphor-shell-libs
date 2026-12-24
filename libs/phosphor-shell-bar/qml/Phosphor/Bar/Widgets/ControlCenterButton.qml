// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import "StatusGlyphs.js" as StatusGlyphs

// The status of the system: one chip with the icons that the user chose. A click
// opens quick settings from the whole chip. A press of the right button on an
// icon opens the controls of that indicator.
FocusScope {
    id: root

    property var controller: typeof StatusIcons !== "undefined" ? StatusIcons : null
    property string requestedStatusPage: ""
    // A panel opens from the whole chip. The host clears it after use.
    property Item requestAnchor: null
    // The focus reason for the panel that the last press opens.
    property int openReason: Qt.OtherFocusReason
    property string expandedStatusPage: ""
    property bool quickSettingsOpen: false
    // Where the bell of the notification chip is. The host sets it. `chipIcons` tells the values.
    property string bell: "shown"
    readonly property var _icons: StatusGlyphs.chipIcons(controller, bell)
    readonly property var shownIcons: _icons.shown
    readonly property var overflowIcons: _icons.overflow
    readonly property bool showsPercentage: controller ? controller.showBatteryPercentage === true : false
    // What the icons tell, one line for each indicator.
    readonly property var summaries: _icons.told.map(entry => entry.summary ? i18n("%1: %2").arg(entry.title).arg(entry.summary) : entry.title)

    signal activated

    implicitWidth: chip.implicitWidth
    implicitHeight: chip.implicitHeight

    function request(page: string): void {
        openReason = watch.reason;
        requestedStatusPage = page;
        requestAnchor = chip;
        activated();
    }

    // The panel gives the focus back to its chip.
    function focusIcon(id: string): void {
        chip.forceActiveFocus();
    }

    // The controls that a press of the right button opens at `x`: those of the
    // icon there. Next to the icons, the list of the hidden indicators, or the
    // choice of the icons.
    function pageAt(x: real): string {
        for (let index = 0; index < icons.count; ++index) {
            const item = icons.itemAt(index);
            const from = item.mapToItem(chip, 0, 0).x;
            if (x >= from - Design.Metrics.iconGap / 2 && x < from + item.width + Design.Metrics.iconGap / 2)
                return item.modelData.id;
        }
        return overflowIcons.length > 0 ? "overflow" : "settings";
    }

    Design.BarChip {
        id: chip

        objectName: "statusChip"
        anchors.centerIn: parent
        focus: true
        text: i18n("Quick settings")
        // Not in `text`: the name of a network with an ampersand would become a shortcut.
        Accessible.name: root.summaries.length > 0 ? i18n("Quick settings. %1").arg(root.summaries.join(". ")) : i18n("Quick settings")
        icons: root.shownIcons.length === 0 && root.overflowIcons.length === 0 ? ["tune"] : []
        alert: root._icons.told.some(entry => entry.attention === true)
        active: root.quickSettingsOpen || root.expandedStatusPage !== ""
        onClicked: root.request("")

        Accessible.description: i18n("Right-click or press Shift+F10 for controls.")

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                root.request(root.overflowIcons.length > 0 ? "overflow" : "settings");
                event.accepted = true;
            }
        }

        Repeater {
            id: icons

            model: root.shownIcons

            Row {
                id: indicator

                required property var modelData
                // The room of the text of a battery that gave its place.
                readonly property real _held: root.showsPercentage && modelData.heldPercent >= 0 ? percentage.implicitWidth + spacing : 0

                objectName: "statusIcon-" + modelData.id
                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                spacing: Design.Metrics.space4
                leftPadding: _held / 2
                rightPadding: _held / 2

                Design.Icon {
                    objectName: "statusGlyph"
                    anchors.verticalCenter: parent.verticalCenter
                    name: StatusGlyphs.glyph(indicator.modelData)
                    color: chip.ink
                    opacity: StatusGlyphs.dim(indicator.modelData) ? 0.4 : 1
                }
                Text {
                    id: percentage

                    objectName: "statusPercentage"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.showsPercentage && indicator.modelData.id === "battery" && indicator.modelData.percent >= 0
                    text: i18n("%1%").arg(Math.round(indicator.modelData.heldPercent ?? indicator.modelData.percent))
                    color: chip.ink
                    font.family: Design.Metrics.fontUi
                    font.pixelSize: Design.Metrics.textBody
                    font.weight: Design.Metrics.weightStrong
                }
            }
        }
        // More indicators are on than the chip shows.
        Design.Icon {
            objectName: "statusOverflow"
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            visible: root.overflowIcons.length > 0
            name: "more"
            color: chip.ink
        }
    }

    // On the root: a chip takes the left button only.
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => root.request(root.pageAt(chip.mapFromItem(root, eventPoint.position.x, 0).x))
    }

    BarTip {
        parent: chip
        shown: chip.hovered && !chip.active
        text: root.summaries.length > 0 ? root.summaries.join("\n") : chip.text
    }
    PointerWatch {
        id: watch
    }
}
