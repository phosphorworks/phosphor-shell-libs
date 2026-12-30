// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import "StatusGlyphs.js" as StatusGlyphs

// The panel of the status icons: the settings of the icons ("settings"), the
// indicators that the bar does not show ("overflow"), and the controls of one
// indicator (its id).
FocusScope {
    id: root

    property var controller: typeof StatusIcons !== "undefined" ? StatusIcons : null
    property string page: "settings"
    property real railT: 0.93
    property bool inDrawer: false
    // Where the bell of the bar is. The bar that shows the panel sets it.
    property string bell: "shown"
    property Component decoration: null
    property real maximumHeight: Math.max(220, (Screen.height || 900) - Appearance.barHeight - Design.Metrics.space48)
    property var history: []
    property string preferredFocusId: ""
    // The focus reason of the page that shows. The host gives the reason of the
    // press that opens the panel (`openReason` of the status widget).
    property int focusReason: Qt.OtherFocusReason
    readonly property bool settingsPage: page === "settings"
    readonly property bool overflowPage: page === "overflow"
    readonly property var entry: controller ? controller.icons.find(item => item.id === page) || ({}) : ({})
    readonly property string heading: settingsPage ? i18n("Status icons") : overflowPage ? i18n("More status") : entry.title || i18n("Indicator unavailable")
    signal detailRequested(string panelId)
    signal closeRequested

    implicitWidth: Math.min(settingsPage ? 508 : 316, Math.max(1, (Screen.width || 1440) - Design.Metrics.space48))
    implicitHeight: Math.min(maximumHeight, header.y + header.height + Design.Metrics.space12 + scroller.implicitHeight + footer.height + footer.anchors.bottomMargin)
    focus: true
    Accessible.role: Accessible.Dialog
    Accessible.name: heading
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function showPage(value: string): void {
        if (value === page)
            return;
        focusReason = watch.reason;
        preferredFocusId = "";
        history = history.concat([page]);
        page = value;
    }
    function back(): void {
        if (!history.length) {
            closeRequested();
            return;
        }
        const previous = history.slice();
        focusReason = watch.reason;
        preferredFocusId = page;
        page = previous.pop();
        history = previous;
    }
    function focusPage(): void {
        if (body.status === Loader.Ready && preferredFocusId && typeof body.item.focusEntry === "function")
            body.item.focusEntry(preferredFocusId);
        else if (body.status === Loader.Ready && typeof body.item.focusFirst === "function")
            body.item.focusFirst(root.focusReason);
        else
            root.forceActiveFocus(root.focusReason);
    }
    onPageChanged: {
        scroller.contentY = 0;
        Qt.callLater(root.focusPage);
    }
    Keys.onEscapePressed: event => {
        root.closeRequested();
        event.accepted = true;
    }

    ShellSurface {
        id: ground

        anchors.fill: parent
        visible: !root.inDrawer
        railT: root.railT
    }
    DecorationSlot {
        anchors.fill: parent
        visible: !root.inDrawer
        component: root.decoration
        contentItem: ground
        surfacePath: "shell.phosphor.popout"
        layeredStages: true
    }

    Item {
        id: header

        x: Design.Metrics.pad
        y: Design.Metrics.space12
        width: root.width - 2 * x
        height: Math.max(Design.Metrics.controlHeight, names.implicitHeight)

        Design.IconButton {
            id: back

            objectName: "statusBack"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.history.length > 0
            iconName: "back"
            text: i18n("Back")
            onClicked: root.back()
        }
        Column {
            id: names

            anchors.left: back.visible ? back.right : parent.left
            anchors.leftMargin: back.visible ? Design.Metrics.space8 : Design.Metrics.space4
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Design.Metrics.space2

            DetailText {
                width: parent.width
                text: root.heading
                size: Design.Metrics.textHeading
                font.weight: Design.Metrics.weightStrong
                maximumLineCount: 1
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
            }
            // The state of one indicator, for example the name of the network.
            DetailText {
                objectName: "statusSummary"
                width: parent.width
                visible: text !== ""
                text: root.entry.summary || ""
                muted: true
                size: Design.Metrics.textLabel
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }

    PanelScroll {
        id: scroller

        objectName: "statusScroll"
        anchors.top: header.bottom
        anchors.topMargin: Design.Metrics.space12
        anchors.bottom: footer.top
        width: parent.width
        topPad: 0
        // The button of the settings page has the distance of a row.
        bottomPad: root.settingsPage ? Design.Metrics.gap : pad

        Loader {
            id: body

            width: parent.width
            sourceComponent: root.settingsPage ? settingsComponent : root.overflowPage ? overflowComponent : menuComponent
            onLoaded: Qt.callLater(root.focusPage)
        }
    }

    Item {
        id: footer

        x: Design.Metrics.pad
        width: root.width - 2 * x
        height: Design.Metrics.controlHeight + (root.settingsPage ? 0 : Design.Metrics.space8)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.settingsPage ? Design.Metrics.pad : Design.Metrics.space8

        Rectangle {
            visible: !root.settingsPage
            width: parent.width
            height: Design.Metrics.lineWidth
            color: Design.Theme.line
        }
        Design.PushButton {
            objectName: "statusReset"
            anchors.bottom: parent.bottom
            visible: root.settingsPage
            enabled: root.controller !== null
            flat: true
            text: i18n("Reset icons")
            onClicked: root.controller.resetIcons()
        }
        Design.PushButton {
            objectName: "statusArrange"
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !root.settingsPage
            flat: true
            icon.name: "tune"
            text: i18n("Arrange status icons")
            onClicked: root.showPage("settings")
        }
    }

    PointerWatch {
        id: watch
    }

    Component {
        id: settingsComponent

        StatusIconsSettings {
            controller: root.controller
            bell: root.bell
        }
    }
    Component {
        id: menuComponent

        StatusIconMenu {
            controller: root.controller
            entry: root.entry
            onDetailRequested: panelId => root.detailRequested(panelId)
        }
    }
    Component {
        id: overflowComponent

        Column {
            function focusFirst(reason: int): void {
                focusEntry("");
            }
            function focusEntry(id: string): void {
                let target = rows.count > 0 ? rows.itemAt(0) : root;
                for (let index = 0; index < rows.count; ++index) {
                    if (rows.itemAt(index).modelData.id === id)
                        target = rows.itemAt(index);
                }
                target.forceActiveFocus(root.focusReason);
            }
            Keys.onPressed: event => {
                if (![Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End].includes(event.key) || !rows.count)
                    return;
                let current = 0;
                for (let i = 0; i < rows.count; ++i)
                    if (rows.itemAt(i).activeFocus)
                        current = i;
                const next = event.key === Qt.Key_Home ? 0 : event.key === Qt.Key_End ? rows.count - 1 : (current + (event.key === Qt.Key_Up ? -1 : 1) + rows.count) % rows.count;
                rows.itemAt(next).forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }

            KeyedRepeater {
                id: rows

                entries: StatusGlyphs.chipIcons(root.controller, root.bell).overflow

                PanelRow {
                    id: indicator

                    required property string key
                    readonly property var modelData: rows.entryOf(key)

                    objectName: "statusOverflow-" + modelData.id
                    icon: StatusGlyphs.glyph(modelData)
                    text: modelData.title
                    // A long name of a device leaves room for the title.
                    value: summary.elidedText
                    spokenValue: modelData.summary
                    onClicked: root.showPage(modelData.id)

                    PlainToolTip {
                        parent: indicator
                        shown: indicator.control.hovered && indicator.value !== indicator.spokenValue
                        text: indicator.spokenValue
                    }
                    TextMetrics {
                        id: summary

                        font.family: Design.Metrics.fontMono
                        font.pixelSize: Design.Metrics.textLabel
                        font.weight: Design.Metrics.weightBody
                        text: indicator.modelData.summary
                        elide: Text.ElideRight
                        elideWidth: indicator.width / 2
                    }
                }
            }
            Design.EmptyState {
                objectName: "statusOverflowEmpty"
                visible: rows.count === 0
                width: parent.width
                iconName: "check"
                text: i18n("All visible icons fit in the bar.")
            }
        }
    }
}
