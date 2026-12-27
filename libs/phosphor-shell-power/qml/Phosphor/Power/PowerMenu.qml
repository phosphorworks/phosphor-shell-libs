// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Power.PowerMenu, the chip-anchored session panel.
//
// An action that stops work (Log out, Restart, Shut down) needs two presses.
// The first press gives its row the accent fill, and the second press runs the
// action. Pressing a different row disarms it. The panel shows no question, no
// second button, no warning sentence and no countdown. When an app or a program
// holds the action, the host shows SessionHold in place of the panel.
//
// Availability comes from logind through SessionHost. An action the system
// cannot perform is hidden. An action that a program blocks shows when the host
// can tell who blocks it.

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Service.Session

FocusScope {
    id: root

    required property SessionHost session
    property Item _popoutHost: null

    signal closeRequested
    // The user chose the action with this ID, "logout", "reboot" or "poweroff", and `hostEnds` is true.
    signal endRequested(id: string)
    // The same for "suspend" and "hibernate".
    signal sleepRequested(id: string)

    // The host does each action except Lock, so that it can ask the apps first and tell who blocks the action.
    property bool hostEnds: false
    // Action IDs the host hides from the menu, such as "lock" or "logout" before login.
    property list<string> excludedActions: []

    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Power")

    width: 200
    implicitWidth: 200
    implicitHeight: column.implicitHeight

    // True while the keyboard drives the menu. The selected row has the focus and its fill only then.
    // A host sets it to false when a pointer opens the menu. The first key then shows the selection.
    property bool keyboard: true
    // The row that the keyboard is on. It is one value, so that the focus of a row does not change for a moment
    // when Tab sets the selection and then the keyboard.
    readonly property string _litId: root.keyboard ? root.selectedId : ""

    // Id of the selected action and the id awaiting its second press.
    property string selectedId: ""
    property string armed: ""

    function resetArming(): void {
        root.armed = "";
        root.selectedId = root._firstVisibleId();
    }

    function _offered(availability: int): bool {
        return availability === SessionHost.Yes || availability === SessionHost.Challenge || (root.hostEnds && availability === SessionHost.Blocked);
    }

    function _runAndClose(thunk: var): void {
        thunk();
        root.closeRequested();
        if (root._popoutHost)
            root._popoutHost.dismiss();
    }

    readonly property var actions: [
        {
            "id": "lock",
            "icon": "lock",
            "label": qsTr("Lock"),
            "code": Qt.Key_L,
            "destructive": false,
            "isDefault": true,
            "available": () => true,
            "run": s => s.lock()
        },
        {
            "id": "suspend",
            "icon": "sleep",
            "label": qsTr("Sleep"),
            "code": Qt.Key_S,
            "destructive": false,
            "available": s => root._offered(s.canSuspend),
            "run": s => s.suspend()
        },
        {
            "id": "hibernate",
            "icon": "hibernate",
            "label": qsTr("Hibernate"),
            "code": Qt.Key_H,
            "destructive": false,
            "available": s => root._offered(s.canHibernate),
            "run": s => s.hibernate()
        },
        {
            "id": "logout",
            "icon": "logout",
            "label": qsTr("Log out"),
            "code": Qt.Key_O,
            "destructive": true,
            "available": () => true,
            "run": s => s.logout()
        },
        {
            "id": "reboot",
            "icon": "restart",
            "label": qsTr("Restart"),
            "code": Qt.Key_R,
            "destructive": true,
            "available": s => root._offered(s.canReboot),
            "run": s => s.reboot()
        },
        {
            "id": "poweroff",
            "icon": "power",
            "label": qsTr("Shut down"),
            "code": Qt.Key_P,
            "destructive": true,
            "available": s => root._offered(s.canPowerOff),
            "run": s => s.powerOff()
        }
    ]

    function _isExcluded(id: string): bool {
        return root.excludedActions.indexOf(id) >= 0;
    }

    function _isAvailable(action: var): bool {
        if (root._isExcluded(action.id))
            return false;
        const s = root.session;
        return s ? action.available(s) : false;
    }

    function _visibleIds(): var {
        return root.actions.filter(a => root._isAvailable(a)).map(a => a.id);
    }

    function _firstVisibleId(): string {
        const ids = root._visibleIds();
        return ids.length > 0 ? ids[0] : "";
    }

    function _reconcileSelection(): void {
        const visible = root._visibleIds();
        if (root.armed !== "" && visible.indexOf(root.armed) < 0)
            root.armed = "";
        if (root.selectedId === "" || visible.indexOf(root.selectedId) < 0)
            root.selectedId = visible.length > 0 ? visible[0] : "";
    }

    function _invoke(action: var): void {
        const s = root.session;
        if (!s || !root._isAvailable(action))
            return;
        if (action.destructive && root.armed !== action.id) {
            root.armed = action.id;
            return;
        }
        root.armed = "";
        if (action.destructive && root.hostEnds)
            root._runAndClose(() => root.endRequested(action.id));
        else if (root.hostEnds && action.id !== "lock")
            root._runAndClose(() => root.sleepRequested(action.id));
        else
            root._runAndClose(() => action.run(s));
    }

    function _select(id: string): void {
        if (id === "")
            return;
        root.selectedId = id;
        if (root.armed !== "" && root.armed !== id)
            root.armed = "";
    }

    function _step(delta: int): void {
        const ids = root._visibleIds();
        if (ids.length === 0)
            return;
        const at = Math.max(0, ids.indexOf(root.selectedId));
        root._select(ids[Math.max(0, Math.min(ids.length - 1, at + delta))]);
    }

    function _selectedAction(): var {
        return root.actions.find(a => a.id === root.selectedId) ?? null;
    }

    onExcludedActionsChanged: root._reconcileSelection()
    onHostEndsChanged: root._reconcileSelection()
    onSessionChanged: root._reconcileSelection()

    Component.onCompleted: {
        if (root.session)
            root.session.refreshCapabilities();
        root.selectedId = root._firstVisibleId();
        root.forceActiveFocus();
    }

    Connections {
        target: root.session

        function onCapabilitiesChanged(): void {
            root._reconcileSelection();
        }
    }

    Connections {
        target: root._popoutHost

        function onOpenChanged(): void {
            if (!root._popoutHost.open) {
                root.resetArming();
                return;
            }
            if (root.session)
                root.session.refreshCapabilities();
            root.resetArming();
            root.forceActiveFocus();
        }
    }

    focus: true
    // A menu that loses the keyboard, for example because it closes, does not keep an armed row.
    onActiveFocusChanged: {
        if (!root.activeFocus)
            root.resetArming();
    }

    Keys.onPressed: event => {
        if (event.isAutoRepeat)
            return;
        if (event.key === Qt.Key_Escape) {
            root.resetArming();
            root.closeRequested();
            if (root._popoutHost)
                root._popoutHost.dismiss();
            event.accepted = true;
            return;
        }
        if (!root.keyboard && root.armed === "" && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) {
            root.keyboard = true;
            event.accepted = true;
            return;
        }
        if (root.armed !== "")
            root.keyboard = true;
        if (event.key === Qt.Key_Up) {
            root._step(-1);
            event.accepted = true;
            return;
        }
        if (event.key === Qt.Key_Down) {
            root._step(1);
            event.accepted = true;
            return;
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            const a = root._selectedAction();
            if (a)
                root._invoke(a);
            event.accepted = true;
            return;
        }
        if ((event.modifiers & ~Qt.ShiftModifier) !== Qt.NoModifier)
            return;
        const hit = root.actions.find(a => a.code === event.key);
        if (hit === undefined || !root._isAvailable(hit))
            return;
        event.accepted = true;
        root._select(hit.id);
        root._invoke(hit);
    }

    Column {
        id: column

        objectName: "powerColumn"

        width: root.width
        padding: Design.Metrics.space8
        topPadding: Design.Metrics.space6

        Repeater {
            model: root.actions

            delegate: PowerRow {}
        }
    }

    component PowerRow: T.AbstractButton {
        id: row

        required property var modelData
        required property int index

        objectName: "powerRow"

        signal activated

        onActivated: {
            if (!root._isAvailable(row.modelData))
                return;
            if (!root.activeFocus)
                root.forceActiveFocus();
            root._select(row.modelData.id);
            root._invoke(row.modelData);
        }

        readonly property string label: row.modelData.label
        readonly property bool primary: row.modelData.isDefault === true
        readonly property bool isLit: root._litId === row.modelData.id
        readonly property bool isArmed: root.armed === row.modelData.id

        width: column.width - 2 * Design.Metrics.space8
        implicitHeight: Design.Metrics.listRowHeight
        visible: root._isAvailable(row.modelData)
        focus: row.isLit
        // A press does not take the focus, or Space would run a row that is not lit.
        focusPolicy: Qt.TabFocus
        hoverEnabled: true
        onClicked: row.activated()
        // Tab moves the selection too, so that Enter runs the row with the ring.
        onVisualFocusChanged: {
            if (!row.visualFocus)
                return;
            root._select(row.modelData.id);
            root.keyboard = true;
        }
        // A held key is one press. The button would take each repeat as a click of its own.
        Keys.onPressed: event => {
            event.accepted = event.isAutoRepeat;
        }
        Keys.onReleased: event => {
            event.accepted = event.isAutoRepeat;
        }

        Accessible.role: Accessible.Button
        Accessible.name: row.label
        Accessible.description: row.isArmed ? qsTr("The second press runs the action") : ""
        Accessible.onPressAction: row.activated()

        background: Rectangle {
            objectName: row.isArmed ? "armedFill" : "rowFill"
            radius: Design.Metrics.radiusControl
            color: row.isArmed ? Design.Theme.accent : ((row.enabled && row.hovered) || (row.isLit && root.activeFocus) ? Design.Theme.hover : "transparent")

            Behavior on color {
                Design.Tint {}
            }

            Design.FocusRing {
                target: row
            }
        }

        contentItem: Item {
            Design.Icon {
                id: glyph

                x: Design.Metrics.padRow
                anchors.verticalCenter: parent.verticalCenter
                name: row.modelData.icon
                color: row.isArmed ? Design.Theme.ink : Design.Theme.text
            }

            Text {
                anchors.left: glyph.right
                anchors.leftMargin: Design.Metrics.iconGap
                anchors.right: parent.right
                anchors.rightMargin: Design.Metrics.padRow
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.label
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: row.isArmed ? Design.Theme.ink : Design.Theme.text
                font.family: Design.Metrics.fontUi
                font.pixelSize: Design.Metrics.textRow
                font.weight: row.isArmed ? Design.Metrics.weightStrong : Design.Metrics.weightBody
            }
        }
    }
}
