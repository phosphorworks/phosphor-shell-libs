// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme

Item {
    id: root
    property var session: null
    property bool open: false
    property string pending: ""
    readonly property var actions: [
        {
            id: "suspend",
            label: qsTr("Sleep"),
            icon: "sleep",
            capability: "canSuspend"
        },
        {
            id: "hibernate",
            label: qsTr("Hibernate"),
            icon: "hibernate",
            capability: "canHibernate"
        },
        {
            id: "reboot",
            label: qsTr("Restart"),
            icon: "restart",
            capability: "canReboot"
        },
        {
            id: "powerOff",
            label: qsTr("Shut down"),
            icon: "power",
            capability: "canPowerOff"
        }
    ]
    // Only Yes (1) is usable here. Challenge needs a polkit surface outside
    // ext-session-lock, which cannot be displayed above the locked session.
    function available(action) {
        return !!session && session[action.capability] === 1;
    }
    function close() {
        open = false;
        pending = "";
        closed();
    }
    function invoke(action, confirmed) {
        if (!available(action))
            return;
        // Sleep and hibernate keep the work of the user. The other two stop it.
        if ((action.id === "reboot" || action.id === "powerOff") && !confirmed) {
            pending = action.id;
            cancel.forceActiveFocus();
            return;
        }
        session[action.id]();
        close();
    }
    signal closed
    implicitWidth: trigger.implicitWidth
    implicitHeight: trigger.implicitHeight
    onEnabledChanged: if (!enabled)
        close()
    Design.IconButton {
        id: trigger
        objectName: "lockPowerButton"
        iconName: "power"
        iconSize: Design.Metrics.iconSize
        text: qsTr("Power")
        onClicked: {
            if (root.open) {
                root.close();
            } else {
                if (root.session)
                    root.session.refreshCapabilities();
                root.open = true;
            }
        }
    }
    component Line: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Design.Theme.muted
        font.family: Design.Metrics.fontUi
        font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
        font.weight: Design.Metrics.weightBody
    }
    Design.Surface {
        anchors.right: parent.right
        anchors.bottom: parent.top
        anchors.bottomMargin: Design.Metrics.space8
        visible: root.open
        width: root.pending ? 254 : 210
        height: body.implicitHeight + 2 * Design.Metrics.pad
        ColumnLayout {
            id: body
            width: parent.width
            spacing: root.pending ? Design.Metrics.gap : 0
            Line {
                visible: root.pending !== ""
                text: root.pending === "reboot" ? qsTr("Restart your computer?") : qsTr("Shut down your computer?")
                color: Design.Theme.text
                font.weight: Design.Metrics.weightStrong
            }
            Repeater {
                model: root.actions
                Design.ListRow {
                    required property var modelData
                    objectName: "lockAction-" + modelData.id
                    Layout.fillWidth: true
                    visible: !root.pending && root.available(modelData)
                    text: modelData.label
                    icon: modelData.icon
                    onClicked: root.invoke(modelData, false)
                }
            }
            Line {
                visible: !root.pending && !root.actions.some(a => root.available(a))
                text: qsTr("No power actions are available while locked.")
            }
            Line {
                visible: root.pending !== ""
                text: qsTr("Unsaved work may be lost.")
            }
            RowLayout {
                visible: root.pending !== ""
                Layout.fillWidth: true
                spacing: Design.Metrics.space6
                Item {
                    Layout.fillWidth: true
                }
                Design.PushButton {
                    id: cancel
                    objectName: "lockPowerCancel"
                    flat: true
                    text: qsTr("Cancel")
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    onClicked: root.close()
                }
                Design.PushButton {
                    objectName: "lockPowerConfirm"
                    highlighted: true
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    text: root.pending === "reboot" ? qsTr("Restart") : qsTr("Shut down")
                    onClicked: {
                        const action = root.actions.find(a => a.id === root.pending);
                        if (action)
                            root.invoke(action, true);
                    }
                }
            }
        }
    }
}
