// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// A quick setting with an optional details button. State follows the service.

import QtQuick
import Phosphor.Design as Design
import Phosphor.Widgets

// Phosphor.Design's Tile with what the control center needs: a tile whose
// service is missing, the details that it opens, and the state as text for a
// screen reader and the tooltip. The two parts of the tile, its body and its
// details button, are Tab stops with a ring for the keyboard only.
FocusScope {
    id: root

    // An icon of Phosphor.Design.
    property string iconName: ""
    // The name of the setting.
    property string label: ""
    // What the tile shows in place of its name, for example the name of the
    // network. Empty shows the name.
    property string value: ""
    // The state as text. The tile does not draw it: it is in the tooltip, and
    // a screen reader says it.
    property string sublabel: ""
    property bool active: false
    property bool available: true
    // The body opens the details in place of a change of the setting.
    property bool opensDetails: false
    property string detailTitle: ""
    property Component detailContent: null
    property bool detailEnabled: true
    /// The bar panel this card drills into, by the bar-widget id that
    /// opens it ("network", "bluetooth", "audio"). Set instead of
    /// `detailContent` when the full view already exists as a panel: the
    /// chip on the bar and the card in here then open the SAME surface
    /// rather than two views of the same service drifting apart.
    property string detailPanelId: ""
    // The name of the details button.
    property string detailLabel: qsTr("%1 details").arg(root.label)

    readonly property bool hasDetail: root.detailEnabled && (root.detailContent !== null || root.detailPanelId !== "")
    property string controlGroup: "connections"

    /// The host changes the setting, so that it can tell the user about a refusal that comes after the panel closed.
    /// The tile writes nothing then, and asks with changeRequested().
    property bool isHostSwitched: false

    signal toggled
    signal detailRequested
    signal changeRequested(bool enable)

    implicitWidth: 180
    implicitHeight: tile.implicitHeight
    opacity: root.available ? 1 : Design.Theme.disabled

    Accessible.role: Accessible.Grouping
    Accessible.name: root.label
    Accessible.description: [root.value, root.available ? root.sublabel : qsTr("Unavailable")].filter(part => part !== "").join(", ")

    // Design.Tile is a plate, its body and its details button.
    readonly property Item _body: tile.children[1]
    readonly property Item _more: tile.children[2]

    // An AbstractButton takes Space only.
    function _press(event): void {
        // A held key changes the setting one time.
        if (event.isAutoRepeat) {
            event.accepted = true;
            return;
        }
        const button = [root._body, root._more].find(item => item.activeFocus);
        if (button)
            button.clicked();
        event.accepted = !!button;
    }
    Keys.onReturnPressed: event => root._press(event)
    Keys.onEnterPressed: event => root._press(event)

    Component.onCompleted: {
        const body = root._body;
        // Without a service and a details page, a click does nothing.
        body.hoverEnabled = Qt.binding(() => root.available || root.hasDetail);
        body.Accessible.name = Qt.binding(() => root.label);
        body.Accessible.description = Qt.binding(() => root.Accessible.description);
        body.Accessible.role = Qt.binding(() => root.opensDetails ? Accessible.Button : Accessible.CheckBox);
    }

    HoverHandler {
        id: hover
    }
    PlainToolTip {
        objectName: "tileToolTip"
        shown: hover.hovered
        text: [root.label, root.sublabel.includes(root.value) ? "" : root.value, root.available ? root.sublabel : qsTr("Unavailable")].filter(part => part !== "").join(", ")
    }

    Design.Tile {
        id: tile

        objectName: "tileBody"
        width: root.width
        icon: root.iconName
        text: root.value || root.label
        checked: root.active && root.available
        hasMore: root.hasDetail
        moreLabel: root.detailLabel
        // With no service there is nothing to change. The details say what is
        // missing.
        onToggled: {
            if (root.available)
                root.toggled();
            else if (root.hasDetail)
                root.detailRequested();
        }
        onMoreClicked: root.detailRequested()
    }
}
