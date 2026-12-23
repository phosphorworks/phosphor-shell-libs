// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import Phosphor.Design as Design
import Phosphor.Theme

// The tooltip of a chip in the bar. The chips draw no text for what a picture
// or an icon shows, so the tooltip has it. It opens on the side of the bar that
// has the screen.
//
//   BarTip {
//       shown: chip.hovered && !chip.active
//       text: chip.text
//   }
T.ToolTip {
    id: tip

    property bool shown: false
    // A drawer of the bar is in the same window, and a tooltip would cover it.
    readonly property bool _drawerOpen: {
        let item = parent;
        while (item && item.barBodyOpen === undefined)
            item = item.parent;
        return item ? item.barBodyOpen : false;
    }

    visible: shown && !_drawerOpen && text !== ""
    delay: 700
    x: parent ? Math.round((parent.width - implicitWidth) / 2) : 0
    y: Appearance.bottom ? -implicitHeight - Design.Metrics.space10 : (parent ? parent.height : 0) + Design.Metrics.space10
    implicitWidth: Math.min(360, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    margins: Design.Metrics.space6
    padding: Design.Metrics.space6
    horizontalPadding: Design.Metrics.space10
    closePolicy: T.Popup.NoAutoClose

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Design.Motion.fadeFast
        }
    }
    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: Design.Motion.fadeFast
        }
    }

    contentItem: Text {
        text: tip.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Design.Metrics.textLabel
        font.weight: Design.Metrics.weightBody
    }

    background: Rectangle {
        radius: Design.Metrics.radiusControl - 2
        color: Design.Theme.track
    }
}
