// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design
import Phosphor.Shell

// A list of entries as a menu at a position. The menu and its submenu are popup windows, so they show in front of the
// windows although the desktop is behind them.
//
// `entries` are the ones of ContextMenu. The item takes no input itself. It fills the item that the positions belong
// to. That item keeps its focus, and its keys go to the menu while it is open.
//
// A press outside, Escape, and another window of this program that takes the keyboard close the menu. So does its
// window when it goes away. The app calls close() when the session locks and when the overview opens.
//
//   PopupMenu {
//       id: menu
//       anchors.fill: parent
//       entries: [{ id: "open", label: qsTr("Open") }]
//       onTriggered: id => root.run(id)
//   }
Item {
    id: root

    property var entries: []
    // The name for a screen reader.
    property string accessibleName: qsTr("Context menu")
    readonly property bool shown: menu.shown

    // Comes after closed().
    signal triggered(string id, var entry)
    signal closed

    // `position` is in this item. An open menu goes there.
    function open(position: point): void {
        // The anchor must be inside the window.
        spot.x = Math.max(0, Math.min(Math.round(position.x), width - 1));
        spot.y = Math.max(0, Math.min(Math.round(position.y) - 1, height - 1));
        menu.open(0, 0);
        popup.popupVisible = true;
        if (popup.popupVisible)
            menu.forceActiveFocus();
        else
            menu.close();
    }

    function close(): void {
        menu.close();
    }

    // The windows stay until the menu faded out. The submenu goes first, because its window is on the one of the menu.
    function _follow(): void {
        // A submenu that closed has no entry. It fades out at its last place.
        if (menu.openSubmenuIndex >= 0)
            opener.entryY = menu.submenuAnchor.y;
        // The panel of a submenu that closed can still fade while the menu is open again. It gets no new window.
        const hasWindow = submenu.popupVisible || menu.openSubmenuIndex >= 0;
        submenu.popupVisible = popup.popupVisible && menu.submenuVisible && hasWindow;
        if (submenu.popupVisible)
            host.forceActiveFocus();
        if (!menu.visible)
            popup.popupVisible = false;
    }

    // The menu goes below this point, with its left edge at it.
    Item {
        id: spot

        width: 1
        height: 1
    }

    PopupWindow {
        id: popup

        objectName: "menuWindow"
        anchor: spot
        popupEdge: PopupWindow.Below
        popupAlignment: PopupWindow.AlignStart
        gap: 0
        popupWidth: Math.ceil(menu.implicitWidth)
        popupHeight: Math.ceil(menu.implicitHeight)
        autoDismiss: true
        onPopupVisibleChanged: if (!popupVisible) {
            submenu.popupVisible = false;
            menu.close();
        }

        ContextMenu {
            id: menu

            items: root.entries
            accessibleName: root.accessibleName
            // The menu scrolls when it is higher than the monitor.
            boundsWidth: root.Window.width
            boundsHeight: root.Window.height
            dismissOnOutsideClick: false
            submenuHost: host
            onVisibleChanged: Qt.callLater(root._follow)
            onSubmenuVisibleChanged: Qt.callLater(root._follow)
            // submenuVisible stays true when the next submenu opens during that fade.
            onOpenSubmenuIndexChanged: Qt.callLater(root._follow)
            onSubmenuAnchorChanged: Qt.callLater(root._follow)
            // A submenu that closed has no size, and its window keeps the last one until it hides.
            onSubmenuSizeChanged: if (submenuSize.width > 0 && submenuSize.height > 0) {
                submenu.popupWidth = Math.ceil(submenuSize.width);
                submenu.popupHeight = Math.ceil(submenuSize.height);
            }
            onClosed: root.closed()
            onTriggered: (id, item) => root.triggered(id, item)

            // The entry of the open submenu.
            Item {
                id: opener

                property real entryY: 0

                // A part of it stays in the window when the menu scrolls, because a popup needs its anchor there.
                x: menu.submenuAnchor.x
                y: Math.max(1 - height, Math.min(entryY, popup.popupHeight - 1))
                width: menu.submenuAnchor.width
                height: menu.submenuAnchor.height
            }
        }
    }

    PopupWindow {
        id: submenu

        objectName: "submenuWindow"
        anchor: opener
        popupEdge: PopupWindow.RightOf
        popupAlignment: PopupWindow.AlignStart
        gap: 0
        // The compositor can close this window alone. The signal can come late, when the menu is open again without a
        // submenu.
        onPopupVisibleChanged: if (!popupVisible && menu.openSubmenuIndex >= 0)
            menu.close()

        Item {
            id: host

            anchors.fill: parent
            Keys.forwardTo: [menu]
        }
    }
}
