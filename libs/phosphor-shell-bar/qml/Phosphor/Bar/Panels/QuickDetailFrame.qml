// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

// One page of quick settings: a back button, the name of the page, its main
// control, and rows. The page has no line above the name and no sentence that
// explains the page.
FocusScope {
    id: root
    property string title: ""
    property real railT: 0.5
    property bool inDrawer: false
    property real panelWidth: 400
    property real maxBodyHeight: 660
    // Quick settings shows the page on its own surface.
    property bool embedded: false
    property Component headerAction: null
    property var cancelTask: null
    // False for a page that has no page above it.
    property bool canGoBack: true
    default property alias content: scroller.content
    signal backRequested
    // The focus reason of the last back request: Qt.TabFocusReason after a
    // key, else Qt.OtherFocusReason. The host gives the focus back with it,
    // so a ring shows only after a key.
    property int backReason: Qt.OtherFocusReason
    signal closeRequested
    readonly property real _pad: Design.Metrics.pad
    implicitWidth: panelWidth
    implicitHeight: header.y + header.height + Design.Metrics.gap + Math.min(scroller.body.implicitHeight, maxBodyHeight) + root._pad
    focus: true
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function goBack(reason: int): void {
        if (root.cancelTask)
            root.cancelTask();
        root.backReason = reason;
        root.backRequested();
    }
    Keys.onEscapePressed: event => {
        if (!root.cancelTask || !root.cancelTask()) {
            root.backReason = Qt.TabFocusReason;
            root.backRequested();
        }
        event.accepted = true;
    }
    Component.onCompleted: {
        // PanelHeader has no name for its button.
        header.backButton = Array.from(title.children).find(item => item.iconName === "back");
        header.backButton.objectName = "detailBack";
        if (root.canGoBack)
            header.backButton.forceActiveFocus();
        else
            root.forceActiveFocus();
    }
    ShellSurface {
        anchors.fill: parent
        visible: !root.inDrawer && !root.embedded
        railT: root.railT
    }
    Item {
        id: header

        property Item backButton: null
        // True when the pointer pressed the back button last. The reason of
        // the back request comes from the press, not from the reason of the
        // focus: the page gives the button its focus with no key, and Tab can
        // give it the focus before a click.
        property bool byPointer: false

        x: root._pad
        y: Design.Metrics.space8
        width: root.width - 2 * root._pad
        height: title.implicitHeight

        // A Button clicks for Space only. Return and Enter go back too.
        Keys.onReturnPressed: event => header.backFromKey(event)
        Keys.onEnterPressed: event => header.backFromKey(event)
        function backFromKey(event: var): void {
            if (!header.backButton.activeFocus) {
                event.accepted = false;
                return;
            }
            if (!event.isAutoRepeat)
                root.goBack(Qt.TabFocusReason);
            event.accepted = true;
        }
        Connections {
            target: header.backButton
            function onPressed(): void {
                header.byPointer = pointer.active;
            }
        }
        Design.PanelHeader {
            id: title
            width: parent.width
            text: root.title
            canGoBack: root.canGoBack
            onBack: root.goBack(header.byPointer ? Qt.OtherFocusReason : Qt.TabFocusReason)
            Loader {
                anchors.verticalCenter: parent.verticalCenter
                active: root.headerAction !== null
                sourceComponent: root.headerAction
            }
        }
        // Above the header, so that it sees a press before the button does. It
        // takes no grab, so the button still gets the press.
        Item {
            anchors.fill: parent
            PointHandler {
                id: pointer
            }
        }
    }
    PanelScroll {
        id: scroller
        objectName: "detailScroll"
        anchors.fill: parent
        anchors.topMargin: header.y + header.height
        pad: root._pad
    }
}
