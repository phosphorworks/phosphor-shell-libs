// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design
import "droptexts.js" as DropTexts

// What a release of the dragged files does, on a plate beside the pointer. It goes to the other side of the pointer
// where the desktop ends. A long name ends with an ellipsis, so that the verb and the number stay readable.
Rectangle {
    id: root

    // A value of DropAction.
    required property int action
    required property int count
    // The name of the only file, and the one of the target. They must be safe to show.
    required property string label
    required property string targetLabel
    // The pointer, and the part of the desktop that the plate stays in, both in the parent.
    required property point pointer
    required property rect bounds

    readonly property string text: {
        const sentence = DropTexts.template(action, DropAction);
        if (sentence === "")
            return "";
        const what = count === 1 ? label : DropTexts.items(count);
        const free = Math.min(_widest, _room - 2 * Metrics.space10) - Math.ceil(metrics.advanceWidth(DropTexts.fill(sentence, "", "")));
        const whatWidth = metrics.advanceWidth(what);
        const whereWidth = sentence.includes("%2") ? metrics.advanceWidth(targetLabel) : 0;
        // A short name leaves its rest to the other one. The number is never shorter.
        const whatSpace = count === 1 ? Math.max(free / 2, free - whereWidth) : whatWidth;
        const whereSpace = Math.max(count === 1 ? free / 2 : 0, free - whatWidth);
        return DropTexts.fill(sentence, _fitted(what, whatWidth, whatSpace), _fitted(targetLabel, whereWidth, whereSpace));
    }
    // The text is not wider than this on a wide monitor.
    readonly property real _widest: 600
    readonly property real _right: pointer.x + Metrics.space48 + Metrics.space4
    readonly property real _left: Math.min(pointer.x - Metrics.space8, bounds.right)
    // The picture of our own drag never covers the text, so the longer side of the pointer is the limit.
    readonly property real _room: Math.floor(Math.min(bounds.width, Math.max(bounds.right - _right, _left - bounds.left))) - 1
    readonly property real _below: pointer.y + Metrics.space12

    function _fitted(name: string, width: real, space: real): string {
        return width <= space ? name : metrics.elidedText(name, Qt.ElideRight, Math.max(0, space));
    }

    objectName: "dropText"
    visible: text !== ""
    x: Math.max(bounds.left, _right + width <= bounds.right ? _right : _left - width)
    y: Math.max(bounds.top, _below + height <= bounds.bottom ? _below : Math.min(pointer.y - Metrics.space8, bounds.bottom) - height)
    width: title.width + 2 * Metrics.space10
    height: Metrics.controlHeight
    radius: Metrics.radiusControl
    color: Theme.surface
    border.width: Metrics.lineWidth
    border.color: Theme.line

    FontMetrics {
        id: metrics

        font: title.font
    }

    Text {
        id: title

        anchors.centerIn: parent
        // The measured width of a name can be a little different from the real one.
        width: Math.max(0, Math.min(implicitWidth, root._room - 2 * Metrics.space10))
        elide: Text.ElideRight
        text: root.text
        textFormat: Text.PlainText
        color: Theme.text
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textLabel
        font.weight: Metrics.weightStrong
    }
}
