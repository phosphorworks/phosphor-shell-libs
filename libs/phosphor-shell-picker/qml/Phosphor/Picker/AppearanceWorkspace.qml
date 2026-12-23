// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Widgets

FocusScope {
    id: root
    required property var controller
    property var availableWidgets: []
    // The apps in the tray, for the Bar page (see AppearanceBar.trayApps).
    property var trayApps: []
    property Component decoration: null
    // The color mode of the shell, for the Style page (see AppearanceStyle.colorMode).
    property var colorMode: null
    // The bar with its widgets, for the Bar page (see AppearanceBar.barPreview).
    property Component barPreview: null
    // The picture that the shell draws while the user chose no wallpaper, for the previews.
    property Component fallbackWallpaper: null
    // The host keeps the setting "gap" and the gap between windows of the compositor the same.
    property bool windowGapAvailable: false
    readonly property bool compact: width < 760
    readonly property real sidebarWidth: compact ? 64 : 188
    readonly property var pages: [
        {
            id: "style",
            text: qsTr("Style"),
            description: qsTr("Color mode, surface material, density and motion."),
            icon: "tune"
        },
        {
            id: "palettes",
            text: qsTr("Palettes"),
            description: qsTr("Browse included and saved color palettes."),
            icon: "palette"
        },
        {
            id: "dock",
            text: qsTr("Dock and apps"),
            description: qsTr("The dock, and the apps in the bar and in the dock."),
            icon: "more"
        },
        {
            id: "presets",
            text: qsTr("Presets"),
            description: qsTr("Apply or save complete shell look presets."),
            icon: "layers"
        },
        {
            id: "wallpaper",
            text: qsTr("Wallpaper"),
            description: qsTr("The picture of each screen."),
            icon: "image"
        },
        {
            id: "bar",
            text: qsTr("Bar"),
            description: qsTr("Widgets and position of the bar."),
            icon: "bar"
        }
    ]
    readonly property var page: pages.find(p => p.id === controller.page) || pages[0]
    property string exportId: ""
    // The palettes that the Palettes page shows when it opens.
    property string paletteFilter: "all"
    property bool restoringScroll: true
    // The size of the window: as high as its page and the footer. The host gives it less height when the
    // screen has no room, and the page scrolls.
    readonly property real minimumHeight: 540
    implicitWidth: 920
    implicitHeight: Math.max(minimumHeight, header.y + header.height + Design.Metrics.gapLoose + pageLoader.height + Design.Metrics.pageMargin) + (footer.visible ? footer.height : messages.visible ? Design.Metrics.space8 : 0) + (messages.visible ? messages.height + 2 * Design.Metrics.space8 : 0)
    Accessible.name: qsTr("Appearance")
    Accessible.role: Accessible.Pane
    focus: true
    Keys.onEscapePressed: controller.hide()
    // Keep Tab within the workspace; Basic.Popup contains its own dialog focus.
    Keys.onTabPressed: event => cycleFocus(event.modifiers & Qt.ShiftModifier)
    Keys.onBacktabPressed: cycleFocus(true)
    function cycleFocus(backward) {
        let next = root.Window.window?.activeFocusItem || root;
        for (let i = 0; i < 500; ++i) {
            next = next.nextItemInFocusChain(!backward);
            let ancestor = next;
            while (ancestor && ancestor !== root)
                ancestor = ancestor.parent;
            if (ancestor === root && next !== root && next.visible && next.enabled && next.activeFocusOnTab) {
                next.forceActiveFocus(Qt.TabFocusReason);
                return;
            }
        }
    }
    function restoreScroll() {
        restoringScroll = true;
        Qt.callLater(() => {
            viewport.contentY = Math.max(0, Math.min(controller.scrollPositions[controller.page] || 0, viewport.contentHeight - viewport.height));
            restoringScroll = false;
        });
    }
    Component.onCompleted: {
        AppearanceLibrary.rescan();
        restoreScroll();
    }
    Connections {
        target: root.controller
        function onPageChanged() {
            root.restoreScroll();
        }
    }
    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() {
            const item = root.Window.window.activeFocusItem;
            let ancestor = item;
            while (ancestor && ancestor !== viewport.contentItem)
                ancestor = ancestor.parent;
            if (!ancestor || !item)
                return;
            const point = item.mapToItem(viewport.contentItem, 0, 0);
            if (point.y < viewport.contentY)
                viewport.contentY = Math.max(0, point.y - 8);
            else if (point.y + item.height > viewport.contentY + viewport.height)
                viewport.contentY = Math.min(viewport.contentHeight - viewport.height, point.y + item.height - viewport.height + 8);
        }
    }
    ShellSurface {
        id: ground
        property bool shaderAnchor: true
        anchors.fill: parent
    }
    DecorationSlot {
        anchors.fill: parent
        component: root.decoration
        contentItem: ground
        surfacePath: "shell.phosphor.picker"
        focused: root.activeFocus
        layeredStages: true
    }
    MouseArea {
        anchors.fill: parent
    }
    Item {
        id: sidebar
        width: root.sidebarWidth
        height: parent.height
        // The ground has round corners at the left only.
        Rectangle {
            anchors.fill: parent
            anchors.margins: Design.Metrics.lineWidth
            anchors.rightMargin: 0
            topLeftRadius: Appearance.radius - Design.Metrics.lineWidth
            bottomLeftRadius: topLeftRadius
            color: Design.Theme.sidebar
        }
        Rectangle {
            anchors.right: parent.right
            width: Design.Metrics.lineWidth
            height: parent.height
            color: Design.Theme.line
        }
        LookText {
            id: heading
            x: Design.Metrics.space10 + Design.Metrics.space8
            y: Design.Metrics.pad
            visible: !root.compact
            text: qsTr("Appearance")
            size: Design.Metrics.textHeading
            strong: true
        }
        LookNav {
            id: nav
            objectName: "appearanceNav"
            x: Design.Metrics.space10
            y: root.compact ? Design.Metrics.pad : heading.y + heading.height + 3 * Design.Metrics.space6
            width: parent.width - 2 * Design.Metrics.space10
            compact: root.compact
            model: root.pages
            current: root.page.id
            onPicked: id => root.controller.page = id
        }
    }
    Item {
        id: header
        x: root.sidebarWidth + Design.Metrics.pageMargin
        y: Design.Metrics.pageMargin
        width: parent.width - root.sidebarWidth - 2 * Design.Metrics.pageMargin
        height: title.height + Design.Metrics.space4 + description.height
        LookText {
            id: title
            objectName: "appearanceTitle"
            width: actions.x - Design.Metrics.gap
            text: root.page.text
            size: Design.Metrics.textTitle
            strong: true
            Accessible.role: Accessible.Heading
        }
        LookText {
            id: description
            anchors.top: title.bottom
            anchors.topMargin: Design.Metrics.space4
            width: title.width
            text: root.page.description
            muted: true
        }
        Row {
            id: actions
            anchors.right: parent.right
            spacing: Design.Metrics.space8
            Design.PushButton {
                visible: root.page.id === "presets"
                text: qsTr("Import preset")
                enabled: !AppearanceLibrary.busy
                onClicked: importDialog.open()
            }
            Design.PushButton {
                visible: root.page.id === "presets"
                highlighted: true
                text: qsTr("Save current look")
                onClicked: dialogs.show("save", {})
            }
            Design.IconButton {
                objectName: "paletteFolderButton"
                visible: root.page.id === "palettes"
                iconName: "folder"
                text: qsTr("Folder of your palettes")
                LookTip {}
                onClicked: pageLoader.item.showFolder()
            }
            Design.IconButton {
                iconName: "close"
                text: qsTr("Close Appearance")
                onClicked: root.controller.hide()
            }
        }
    }
    Flickable {
        id: viewport
        // The clip reaches past the page by the room of a focus ring, so the
        // ring of a tile at the edge of a page shows whole.
        readonly property real ringRoom: Design.Metrics.focusOffset
        x: header.x - ringRoom
        y: header.y + header.height + Design.Metrics.gapLoose - ringRoom
        width: header.width + 2 * ringRoom
        height: (messages.visible ? messages.y - Design.Metrics.space8 : footer.visible ? footer.y : parent.height - Design.Metrics.lineWidth) - y
        contentWidth: width
        contentHeight: pageLoader.height + Design.Metrics.pageMargin + ringRoom - Design.Metrics.lineWidth
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Basic.ScrollBar.vertical: Style.ScrollBar {}
        onContentYChanged: if (!root.restoringScroll) {
            const positions = Object.assign({}, root.controller.scrollPositions);
            positions[root.controller.page] = contentY;
            root.controller.scrollPositions = positions;
        }
        Loader {
            id: pageLoader
            x: viewport.ringRoom
            y: viewport.ringRoom
            width: viewport.width - 2 * viewport.ringRoom
            height: item ? item.implicitHeight : 0
            sourceComponent: ({
                    style: stylePage,
                    palettes: palettesPage,
                    presets: presetsPage,
                    wallpaper: wallpaperPage,
                    bar: barPage,
                    dock: dockPage
                })[root.page.id]
            onLoaded: root.restoreScroll()
        }
    }
    Component {
        id: wallpaperPage
        AppearanceWallpaper {
            controller: root.controller
            fallbackWallpaper: root.fallbackWallpaper
            onImagesRequested: imagesDialog.open()
        }
    }
    Component {
        id: stylePage
        AppearanceStyle {
            controller: root.controller
            colorMode: root.colorMode
            windowGapAvailable: root.windowGapAvailable
            onSavedPalettesRequested: {
                root.paletteFilter = "saved";
                root.controller.page = "palettes";
            }
        }
    }
    Component {
        id: palettesPage
        AppearancePalettes {
            Component.onCompleted: {
                filter = root.paletteFilter;
                root.paletteFilter = "all";
            }
        }
    }
    Component {
        id: barPage
        AppearanceBar {
            controller: root.controller
            availableWidgets: root.availableWidgets
            trayApps: root.trayApps
            barPreview: root.barPreview
        }
    }
    Component {
        id: dockPage
        AppearanceDock {}
    }
    Component {
        id: presetsPage
        AppearancePresets {
            controller: root.controller
            onDialogRequested: (mode, preset) => dialogs.show(mode, preset)
            onExportRequested: id => {
                root.exportId = id;
                exportDialog.open();
            }
        }
    }
    // An error, and a notice of the load in full: it names the settings or looks and the copy of the
    // file. They show also when no preview is open.
    Column {
        id: messages
        x: header.x
        y: (footer.visible ? footer.y : parent.height - Design.Metrics.space8) - height - Design.Metrics.space8
        width: header.width
        spacing: Design.Metrics.space4
        visible: errorLine.text !== "" || noticeLine.text !== ""
        LookText {
            id: errorLine
            objectName: "appearanceError"
            width: parent.width
            visible: text !== ""
            text: AppearanceLibrary.error || AppearanceStore.error
            color: Design.Theme.danger
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            Accessible.role: Accessible.AlertMessage
        }
        LookText {
            id: noticeLine
            width: parent.width
            visible: text !== ""
            text: [AppearanceStore.notice, AppearanceLibrary.notice].filter(line => line !== "").join(" ")
            size: Design.Metrics.textLabel
            muted: true
            // A path of a copy has no spaces: it breaks anywhere.
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        }
    }
    // The footer shows only while there is something to apply, to go back from or to stop.
    FocusScope {
        id: footer
        objectName: "appearanceFooter"
        x: root.sidebarWidth
        anchors.bottom: parent.bottom
        width: parent.width - x - Design.Metrics.lineWidth
        height: Design.Metrics.controlHeight + 2 * Design.Metrics.space12
        visible: AppearanceStore.dirty || AppearanceLibrary.busy
        // An item that is not visible keeps its focus in the window. The preview can also end from
        // the desktop or at the end of an import.
        onVisibleChanged: if (!visible && focus)
            nav.focus = true
        // The buttons go with the preview, so the keyboard focus goes to the pages first.
        function leave(): void {
            nav.forceActiveFocus(Qt.OtherFocusReason);
        }
        Rectangle {
            width: parent.width
            height: Design.Metrics.lineWidth
            color: Design.Theme.line
        }
        LookText {
            anchors.left: parent.left
            anchors.leftMargin: Design.Metrics.pageMargin
            anchors.right: footerActions.left
            anchors.rightMargin: Design.Metrics.gap
            anchors.verticalCenter: parent.verticalCenter
            text: AppearanceLibrary.busy ? qsTr("Reading your image") : qsTr("Previewing unsaved changes")
            muted: true
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
        }
        Row {
            id: footerActions
            anchors.right: parent.right
            anchors.rightMargin: Design.Metrics.pageMargin
            anchors.verticalCenter: parent.verticalCenter
            spacing: Design.Metrics.space8
            Design.PushButton {
                flat: true
                text: qsTr("View desktop")
                onClicked: root.controller.desktopPreview = true
            }
            Design.PushButton {
                flat: true
                text: qsTr("Revert")
                onClicked: {
                    footer.leave();
                    AppearanceLibrary.cancel();
                    AppearanceStore.revertPreview();
                }
            }
            Design.PushButton {
                highlighted: true
                text: qsTr("Apply")
                enabled: AppearanceStore.dirty && !AppearanceLibrary.busy
                onClicked: {
                    footer.leave();
                    root.controller.apply();
                }
            }
        }
    }
    AppearanceDialogs {
        id: dialogs
        controller: root.controller
    }
    FileDialog {
        id: imagesDialog
        // Keep dialogs inside the overlay layer; regular windows sit below it.
        options: FileDialog.DontUseNativeDialog
        popupType: Basic.Popup.Item
        title: qsTr("Add wallpapers")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.avif *.jxl *.bmp *.svg)")]
        onAccepted: AppearanceLibrary.importImages(selectedFiles)
    }
    FileDialog {
        id: importDialog
        options: FileDialog.DontUseNativeDialog
        popupType: Basic.Popup.Item
        title: qsTr("Import a preset")
        nameFilters: [qsTr("Presets (*.json)")]
        onAccepted: if (AppearanceLibrary.inspectImport(selectedFile))
            dialogs.show("import", AppearanceLibrary.imported)
    }
    FileDialog {
        id: exportDialog
        options: FileDialog.DontUseNativeDialog
        popupType: Basic.Popup.Item
        title: qsTr("Export a preset")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Presets (*.json)")]
        onAccepted: AppearanceLibrary.exportPreset(root.exportId, selectedFile)
    }
}
