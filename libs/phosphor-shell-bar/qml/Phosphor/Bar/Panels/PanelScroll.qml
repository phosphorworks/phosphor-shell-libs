// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic as Basic
import Phosphor.Design as Design
import Phosphor.Style as Style

// The rows of a panel. They scroll only when the screen is too low for them,
// and an item that gets the focus comes into view. The scroll bar is in the
// margin, so it covers no row.
Flickable {
    id: root

    property real pad: Design.Metrics.pad
    property real topPad: Design.Metrics.gap
    // The space below the last row.
    property real bottomPad: pad
    property real spacing: Design.Metrics.gap
    // The rows stay where they are, for example while a drag goes on. No item comes into view.
    property bool still: false
    default property alias content: body.data
    readonly property alias body: body

    implicitHeight: topPad + body.implicitHeight + bottomPad
    contentWidth: width
    contentHeight: implicitHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: contentHeight > height + 2

    Basic.ScrollBar.vertical: Style.ScrollBar {
        width: root.pad - Design.Metrics.space2
        padding: Design.Metrics.space2
        policy: root.interactive ? Basic.ScrollBar.AlwaysOn : Basic.ScrollBar.AlwaysOff
    }

    Column {
        id: body

        x: root.pad
        y: root.topPad
        width: Math.max(0, root.width - 2 * root.pad)
        spacing: root.spacing
    }

    // Rows that are new, and rows below a list that closes, have their position
    // only after the next frame. The inner columns come first, because the
    // outer ones need their height.
    function place(item: Item): void {
        for (const child of item.children)
            root.place(child);
        if (item instanceof Column)
            item.forceLayout();
    }

    // Scrolls the smallest way that shows the item.
    function reveal(item: Item): void {
        if (still)
            return;
        root.place(body);
        const position = item.mapToItem(root, 0, 0);
        const offset = position.y < 8 ? position.y - 8 : Math.max(0, position.y + item.height - root.height + 8);
        root.contentY = Math.max(0, Math.min(Math.max(0, root.contentHeight - root.height), root.contentY + offset));
    }

    Connections {
        target: root.Window.window

        function onActiveFocusItemChanged(): void {
            // The window gives up its focus also while this panel goes away.
            const item = root?.Window.window?.activeFocusItem;
            let ancestor = item;
            while (ancestor && ancestor !== body)
                ancestor = ancestor.parent;
            if (!ancestor || !item)
                return;
            root.reveal(item);
        }
    }
}
