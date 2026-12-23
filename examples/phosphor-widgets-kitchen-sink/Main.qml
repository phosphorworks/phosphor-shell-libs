// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// phosphor-widgets-kitchen-sink, the showcase for active Phosphor.Widgets.
//
// Exercises surfaces, buttons, combo boxes, icons, focus rings, keycaps, the
// brand mark, tabular text, decoration slots, and spring animations. Also
// shows spectrum primitives, media cards, window cards, placement miniatures,
// workspace navigation, and live thumbnail fallbacks. Header controls switch
// light and dark polarity, built-in palettes, and focus stops live through
// ThemeSync.

import Phosphor.Theme
import Phosphor.Widgets
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root

    property int tabularTickCount: 0
    readonly property int focusStopChoice: Math.max(-1, Math.min(3, Appearance.settings.focusStop ?? -1))
    property bool decorationActive: true
    property bool spectrumPlaying: true
    property real settleProgress: 0.5
    property string lastMiniatureAction: qsTr("Click any cell to select it")
    property string lastNavigatorAction: qsTr("Select or activate a window")

    readonly property list<string> paletteKeys: ["spectrum", "ember"]
    readonly property list<string> focusStopLabels: [qsTr("Theme"), qsTr("Stop 0"), qsTr("Stop 1"), qsTr("Stop 2"), qsTr("Stop 3")]

    width: 1080
    height: 960
    visible: true
    title: qsTr("Phosphor.Widgets Showcase")
    color: Appearance.surface

    ThemeSync {}

    function cycleFocusStop(): void {
        const next = focusStopChoice >= 3 ? -1 : focusStopChoice + 1;
        AppearanceStore.setValue("focusStop", next);
    }

    function resetAppearance(): void {
        AppearanceStore.applyPreset("phosphor");
        AppearanceStore.setValue("focusStop", -1);
    }

    function thumbnailStatusLabel(status: int): string {
        switch (status) {
        case WindowThumbnail.Loading:
            return qsTr("Loading");
        case WindowThumbnail.Ready:
            return qsTr("Ready");
        case WindowThumbnail.Unavailable:
            return qsTr("Unavailable");
        default:
            return qsTr("Null");
        }
    }

    component SectionBlock: ColumnLayout {
        id: sectionRoot

        required property string title
        property string subtitle: ""
        default property alias body: bodyHost.data

        Layout.fillWidth: true
        spacing: Tokens.spacing_m

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Tokens.spacing_xxs

            Text {
                text: sectionRoot.title
                color: Appearance.text
                font.family: Tokens.font_family_ui
                font.pixelSize: Tokens.font_size_title_m
                font.weight: Tokens.font_weight_demibold
            }

            Text {
                Layout.fillWidth: true
                visible: sectionRoot.subtitle !== ""
                text: sectionRoot.subtitle
                color: Appearance.muted
                font.family: Tokens.font_family_ui
                font.pixelSize: Tokens.font_size_body_s
                wrapMode: Text.WordWrap
            }
        }

        ColumnLayout {
            id: bodyHost

            Layout.fillWidth: true
            spacing: Tokens.spacing_m
        }
    }

    component SpecimenTile: Rectangle {
        id: tileRoot

        required property string caption
        default property alias content: slotHost.data

        implicitWidth: Math.max(120, tileColumn.implicitWidth + Tokens.spacing_l * 2)
        implicitHeight: tileColumn.implicitHeight + Tokens.spacing_m * 2
        radius: Math.min(Tokens.radius_m, Appearance.radius)
        color: Appearance.card
        border.width: 1
        border.color: Appearance.outline

        ColumnLayout {
            id: tileColumn

            anchors.fill: parent
            anchors.margins: Tokens.spacing_m
            spacing: Tokens.spacing_s

            Item {
                id: slotHost

                Layout.alignment: Qt.AlignHCenter
                implicitWidth: childrenRect.width
                implicitHeight: childrenRect.height
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: tileRoot.caption
                color: Appearance.muted
                font.family: Tokens.font_family_mono
                font.pixelSize: Tokens.font_size_label_s
            }
        }
    }

    // Mock spectrum object implementing AudioSpectrum's QML contract without
    // opening a live audio capture backend during demos or offscreen runs.
    QtObject {
        id: mockSpectrum

        readonly property list<real> samples: [0.18, 0.34, 0.56, 0.72, 0.88, 0.64, 0.48, 0.76, 0.92, 0.81, 0.58, 0.42, 0.67, 0.84, 0.73, 0.51, 0.39, 0.62, 0.78, 0.66, 0.44, 0.31, 0.53, 0.37, 0.25, 0.19, 0.28, 0.21, 0.16, 0.14, 0.12, 0.10]

        function setActive(consumer: QtObject, active: bool): void {
            void consumer;
            void active;
        }
    }

    QtObject {
        id: mockPlayer

        property bool isPlaying: true
        readonly property bool canControl: true
        readonly property bool canPlay: true
        readonly property bool canPause: true
        readonly property string identity: qsTr("Sample Player")
        readonly property string trackTitle: qsTr("Midnight Telemetry")
        readonly property string trackArtist: qsTr("Signal Ensemble")
        readonly property string trackAlbum: qsTr("Surface Study")
        readonly property string trackArtUrl: ""

        function togglePlaying(): void {
            isPlaying = !isPlaying;
        }
    }

    QtObject {
        id: mockMiniatureModel

        property int mode: 1
        property real aspect: 16 / 9
        property var cells: tilingCells
        property var lens: ({})
        property int overflowLeft: 0
        property int overflowRight: 0
        property int stripExtentPx: 1920
        property int desktopCount: 3
        property int currentDesktop: 0

        readonly property var snappingCells: [
            {
                "id": "zone-1",
                "x": 0.0,
                "y": 0.0,
                "w": 0.5,
                "h": 1.0,
                "t": 0.1,
                "colorIndex": 0,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "1",
                "appId": "utilities-terminal",
                "iconName": "utilities-terminal",
                "title": "Terminal",
                "windowId": "win-term",
                "columnIndex": -1
            },
            {
                "id": "zone-2",
                "x": 0.5,
                "y": 0.0,
                "w": 0.5,
                "h": 0.5,
                "t": 0.5,
                "colorIndex": 1,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "2",
                "appId": "internet-web-browser",
                "iconName": "internet-web-browser",
                "title": "Documentation",
                "windowId": "win-web",
                "columnIndex": -1
            },
            {
                "id": "zone-3",
                "x": 0.5,
                "y": 0.5,
                "w": 0.5,
                "h": 0.5,
                "t": 0.85,
                "colorIndex": 2,
                "occupied": false,
                "focused": false,
                "urgent": false,
                "label": "3",
                "appId": "",
                "iconName": "",
                "title": "",
                "windowId": "",
                "columnIndex": -1
            }
        ]

        readonly property var tilingCells: [
            {
                "id": "tile-1",
                "x": 0.0,
                "y": 0.0,
                "w": 0.58,
                "h": 1.0,
                "t": 0.15,
                "colorIndex": 0,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "T1",
                "appId": "utilities-terminal",
                "iconName": "utilities-terminal",
                "title": "Terminal (build)",
                "windowId": "win-term",
                "columnIndex": -1
            },
            {
                "id": "tile-2",
                "x": 0.58,
                "y": 0.0,
                "w": 0.42,
                "h": 0.52,
                "t": 0.55,
                "colorIndex": 1,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "T2",
                "appId": "internet-web-browser",
                "iconName": "internet-web-browser",
                "title": "API Reference",
                "windowId": "win-web",
                "columnIndex": -1
            },
            {
                "id": "tile-3",
                "x": 0.58,
                "y": 0.52,
                "w": 0.42,
                "h": 0.48,
                "t": 0.9,
                "colorIndex": 2,
                "occupied": true,
                "focused": false,
                "urgent": true,
                "label": "T3",
                "appId": "folder",
                "iconName": "folder",
                "title": "Project Files",
                "windowId": "win-files",
                "columnIndex": -1
            }
        ]

        readonly property var scrollingCells: [
            {
                "id": "col-1",
                "x": 0.0,
                "y": 0.0,
                "w": 0.34,
                "h": 1.0,
                "t": 0.1,
                "colorIndex": 0,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "C1",
                "appId": "utilities-terminal",
                "iconName": "utilities-terminal",
                "title": "Terminal",
                "windowId": "win-term",
                "columnIndex": 0
            },
            {
                "id": "col-2",
                "x": 0.34,
                "y": 0.0,
                "w": 0.36,
                "h": 1.0,
                "t": 0.5,
                "colorIndex": 1,
                "occupied": true,
                "focused": true,
                "urgent": false,
                "label": "C2",
                "appId": "internet-web-browser",
                "iconName": "internet-web-browser",
                "title": "Browser",
                "windowId": "win-web",
                "columnIndex": 1
            },
            {
                "id": "col-3",
                "x": 0.70,
                "y": 0.0,
                "w": 0.30,
                "h": 1.0,
                "t": 0.9,
                "colorIndex": 2,
                "occupied": true,
                "focused": false,
                "urgent": false,
                "label": "C3",
                "appId": "folder",
                "iconName": "folder",
                "title": "Files",
                "windowId": "win-files",
                "columnIndex": 2
            }
        ]

        signal changed

        function setMode(nextMode: int): void {
            mode = nextMode;
            if (nextMode === 0) {
                cells = snappingCells;
                lens = {};
                overflowLeft = 0;
                overflowRight = 0;
            } else if (nextMode === 2) {
                cells = scrollingCells;
                lens = {
                    "x": 0.16,
                    "w": 0.64,
                    "vertical": false
                };
                overflowLeft = 1;
                overflowRight = 2;
            } else {
                cells = tilingCells;
                lens = {};
                overflowLeft = 0;
                overflowRight = 0;
            }
            changed();
        }
    }

    QtObject {
        id: mockNavigatorMap

        property int mode: 1
        readonly property var cells: mockMiniatureModel.tilingCells
        readonly property var windows: [
            {
                "id": "tile-1",
                "windowId": "win-term",
                "appId": "utilities-terminal",
                "iconName": "utilities-terminal",
                "title": "Terminal (workspace build)",
                "occupied": true,
                "focused": true,
                "urgent": false,
                "offscreen": false,
                "minimized": false,
                "colorIndex": 0,
                "columnIndex": 0
            },
            {
                "id": "tile-2",
                "windowId": "win-web",
                "appId": "internet-web-browser",
                "iconName": "internet-web-browser",
                "title": "Qt Quick Documentation",
                "occupied": true,
                "focused": false,
                "urgent": false,
                "offscreen": false,
                "minimized": false,
                "colorIndex": 1,
                "columnIndex": 1
            },
            {
                "id": "tile-3",
                "windowId": "win-files",
                "appId": "folder",
                "iconName": "folder",
                "title": "Project Assets",
                "occupied": true,
                "focused": false,
                "urgent": true,
                "offscreen": false,
                "minimized": false,
                "colorIndex": 2,
                "columnIndex": 2
            },
            {
                "id": "tile-4",
                "windowId": "win-audio",
                "appId": "audio-x-generic",
                "iconName": "audio-x-generic",
                "title": "Audio Mixer",
                "occupied": true,
                "focused": false,
                "urgent": false,
                "offscreen": true,
                "minimized": false,
                "colorIndex": 3,
                "columnIndex": 3
            }
        ]
        readonly property var lens: mode === 2 ? ({
                "x": 0.1,
                "w": 0.65,
                "vertical": false
            }) : ({})

        function activate(id: string): void {
            root.lastNavigatorAction = qsTr("Activated cell %1").arg(id);
        }

        function activateNavigationWindow(windowId: string): void {
            root.lastNavigatorAction = qsTr("Activated window %1").arg(windowId);
        }

        function moveCell(fromId: string, toId: string): void {
            root.lastNavigatorAction = qsTr("Moved %1 to %2").arg(fromId).arg(toId);
        }

        function placeNavigationWindowInZone(windowId: string, zoneId: string): void {
            root.lastNavigatorAction = qsTr("Placed %1 into %2").arg(windowId).arg(zoneId);
        }

        function tabCell(fromId: string, toId: string): void {
            root.lastNavigatorAction = qsTr("Tabbed %1 onto %2").arg(fromId).arg(toId);
        }
    }

    Component {
        id: sampleDecorationComponent

        Item {
            id: decoHost

            property Item contentItem: null
            property string surfacePath: ""
            property bool focused: true
            property bool layeredStages: false
            property real surfaceOpacity: 1.0
            readonly property bool decorationDrawing: true

            anchors.fill: parent
            opacity: surfaceOpacity

            SpectrumStroke {
                anchors.fill: parent
                radius: Math.min(Tokens.radius_m, Appearance.radius)
                t: 0.35
                active: true
                focused: decoHost.focused
            }
        }
    }

    header: ToolBar {
        implicitHeight: 54

        background: Rectangle {
            color: Appearance.recess

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Appearance.outline
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Tokens.spacing_l
            anchors.rightMargin: Tokens.spacing_l
            spacing: Tokens.spacing_m

            PhosphorMark {
                implicitWidth: 22
                implicitHeight: 22
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    text: qsTr("Phosphor.Widgets")
                    color: Appearance.text
                    font.family: Tokens.font_family_ui
                    font.pixelSize: Tokens.font_size_title_m
                    font.weight: Tokens.font_weight_demibold
                }

                Text {
                    text: qsTr("%1 mode · %2 palette").arg(Appearance.light ? qsTr("Light") : qsTr("Dark")).arg(Appearance.settings.palette)
                    color: Appearance.muted
                    font.family: Tokens.font_family_mono
                    font.pixelSize: Tokens.font_size_label_s
                }
            }

            ShellButton {
                iconName: Appearance.light ? "weather-clear" : "weather-clear-night"
                text: Appearance.light ? qsTr("Light") : qsTr("Dark")
                onClicked: AppearanceStore.setValue("colorMode", Appearance.light ? "dark" : "light")
            }

            ShellComboBox {
                Accessible.name: qsTr("Color palette")
                model: [qsTr("Spectrum"), qsTr("Ember")]
                currentIndex: Math.max(0, root.paletteKeys.indexOf(Appearance.settings.palette))
                onActivated: AppearanceStore.setValue("palette", root.paletteKeys[currentIndex])
            }

            ShellButton {
                text: qsTr("Focus: %1").arg(root.focusStopLabels[root.focusStopChoice + 1])
                onClicked: root.cycleFocusStop()
            }

            ShellButton {
                text: qsTr("Reset")
                flat: true
                onClicked: root.resetAppearance()
            }
        }
    }

    ScrollView {
        id: scroller

        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: scroller.availableWidth
            spacing: Tokens.spacing_xxl

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: Tokens.spacing_xl
                spacing: Tokens.spacing_xxl

                // ── Surfaces ─────────────────────────────────────────
                SectionBlock {
                    title: qsTr("ShellSurface")
                    subtitle: qsTr("Glass and solid shell containers with optional accent rails, shadows, and bar geometry.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_l

                        ShellSurface {
                            width: 210
                            height: 92

                            Text {
                                anchors.centerIn: parent
                                text: qsTr("Default surface")
                                color: Appearance.text
                                font.family: Tokens.font_family_ui
                                font.pixelSize: Tokens.font_size_body_s
                            }
                        }

                        ShellSurface {
                            width: 210
                            height: 92
                            accented: true

                            Text {
                                anchors.centerIn: parent
                                text: qsTr("Accented surface")
                                color: Appearance.text
                                font.family: Tokens.font_family_ui
                                font.pixelSize: Tokens.font_size_body_s
                            }
                        }

                        ShellSurface {
                            width: 210
                            height: 92
                            barSurface: true
                            accented: true

                            Text {
                                anchors.centerIn: parent
                                text: qsTr("Bar surface")
                                color: Appearance.text
                                font.family: Tokens.font_family_ui
                                font.pixelSize: Tokens.font_size_body_s
                            }
                        }

                        ShellSurface {
                            width: 210
                            height: 92
                            shadowed: false

                            Text {
                                anchors.centerIn: parent
                                text: qsTr("Unshadowed")
                                color: Appearance.text
                                font.family: Tokens.font_family_ui
                                font.pixelSize: Tokens.font_size_body_s
                            }
                        }
                    }
                }

                // ── Buttons & ComboBox ───────────────────────────────
                SectionBlock {
                    title: qsTr("ShellButton and ShellComboBox")
                    subtitle: qsTr("Action controls with icon support, toggle state, focus rings, and token-driven popups.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_m

                        ShellButton {
                            text: qsTr("Default")
                        }

                        ShellButton {
                            text: qsTr("Highlighted")
                            highlighted: true
                        }

                        ShellButton {
                            text: qsTr("Outlined")
                            flat: true
                            outlined: true
                        }

                        ShellButton {
                            text: qsTr("Flat")
                            flat: true
                        }

                        ShellButton {
                            id: checkableButton

                            text: checked ? qsTr("Checked") : qsTr("Unchecked")
                            checkable: true
                            checked: true
                            highlighted: checked
                        }

                        ShellButton {
                            iconName: "preferences-system"
                            text: qsTr("Settings")
                        }

                        ShellButton {
                            iconName: "audio-volume-high"
                            label: qsTr("Audio controls")
                        }

                        ShellButton {
                            text: qsTr("Disabled")
                            enabled: false
                        }
                    }

                    RowLayout {
                        spacing: Tokens.spacing_l

                        ShellComboBox {
                            id: densityCombo

                            Accessible.name: qsTr("Sample layout mode")
                            model: [qsTr("Snapping"), qsTr("Tiling"), qsTr("Scrolling")]
                            currentIndex: 1
                        }

                        ShellComboBox {
                            Accessible.name: qsTr("Disabled selector")
                            model: [qsTr("Disabled option")]
                            enabled: false
                        }

                        Text {
                            text: qsTr("Selected: %1").arg(densityCombo.currentText)
                            color: Appearance.muted
                            font.family: Tokens.font_family_mono
                            font.pixelSize: Tokens.font_size_label_s
                        }
                    }
                }

                // ── Icons ────────────────────────────────────────────
                SectionBlock {
                    title: qsTr("ShellIcon and ThemeIcon")
                    subtitle: qsTr("Inline vector shell glyphs and native XDG theme icon loading with fallback handling.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_m

                        SpecimenTile {
                            caption: "ShellIcon audio"

                            ShellIcon {
                                width: 24
                                height: 24
                                source: "audio-volume-high"
                            }
                        }

                        SpecimenTile {
                            caption: "ShellIcon wireless"

                            ShellIcon {
                                width: 24
                                height: 24
                                source: "network-wireless"
                            }
                        }

                        SpecimenTile {
                            caption: "ShellIcon prefs"

                            ShellIcon {
                                width: 24
                                height: 24
                                source: "preferences-system"
                                color: Appearance.accent
                            }
                        }

                        SpecimenTile {
                            caption: "ShellIcon fallback"

                            ShellIcon {
                                width: 24
                                height: 24
                                source: "nonexistent-kitchen-sink-icon"
                                fallback: "application-x-executable"
                            }
                        }

                        SpecimenTile {
                            caption: "ThemeIcon mask"

                            ThemeIcon {
                                width: 24
                                height: 24
                                source: "audio-volume-high"
                                fallback: "application-x-executable"
                                isMask: true
                                color: Appearance.text
                            }
                        }

                        SpecimenTile {
                            caption: "ThemeIcon color"

                            ThemeIcon {
                                width: 24
                                height: 24
                                source: "preferences-system"
                                fallback: "application-x-executable"
                                isMask: false
                            }
                        }

                        SpecimenTile {
                            caption: "ThemeIcon fallback"

                            ThemeIcon {
                                width: 24
                                height: 24
                                source: "nonexistent-kitchen-sink-icon"
                                fallback: "network-wireless"
                                isMask: true
                                color: Appearance.accent
                            }
                        }
                    }
                }

                // ── FocusRing, Keycap, PhosphorMark ──────────────────
                SectionBlock {
                    title: qsTr("FocusRing, Keycap, and PhosphorMark")
                    subtitle: qsTr("Keyboard focus ring geometry, shortcut keycaps, and symbolic or gradient brand marks.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_l

                        SpecimenTile {
                            caption: qsTr("FocusRing (always on)")

                            Item {
                                implicitWidth: 112
                                implicitHeight: 36

                                Item {
                                    id: forcedFocusProxy

                                    readonly property bool visualFocus: true
                                }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 96
                                    height: 28
                                    radius: Tokens.radius_s
                                    color: Appearance.accent

                                    FocusRing {
                                        control: forcedFocusProxy
                                        controlRadius: parent.radius
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: qsTr("Focused")
                                        color: Theme.on_primary
                                        font.family: Tokens.font_family_ui
                                        font.pixelSize: Tokens.font_size_label_s
                                        font.weight: Tokens.font_weight_medium
                                    }
                                }
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("FocusRing (Tab focus)")

                            Row {
                                spacing: Tokens.spacing_s

                                Control {
                                    id: liveFocusTarget

                                    implicitWidth: 96
                                    implicitHeight: 30
                                    focusPolicy: Qt.StrongFocus
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Keyboard focus specimen")

                                    background: Rectangle {
                                        radius: Tokens.radius_s
                                        color: Appearance.recess
                                        border.width: 1
                                        border.color: Appearance.outline

                                        FocusRing {
                                            control: liveFocusTarget
                                            controlRadius: parent.radius
                                        }
                                    }

                                    contentItem: Text {
                                        text: liveFocusTarget.visualFocus ? qsTr("Active") : qsTr("Tab here")
                                        color: Appearance.text
                                        font.family: Tokens.font_family_ui
                                        font.pixelSize: Tokens.font_size_label_s
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }

                                ShellButton {
                                    text: qsTr("Focus")
                                    onClicked: liveFocusTarget.forceActiveFocus(Qt.TabFocusReason)
                                }
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("Keycap chords")

                            Column {
                                spacing: Tokens.spacing_xs

                                Row {
                                    spacing: Tokens.spacing_xs

                                    Keycap {
                                        text: "Super"
                                    }

                                    Keycap {
                                        text: "Space"
                                    }

                                    Item {
                                        width: Tokens.spacing_s
                                        height: 1
                                    }

                                    Keycap {
                                        text: "Ctrl"
                                    }

                                    Keycap {
                                        text: "Alt"
                                    }

                                    Keycap {
                                        text: "T"
                                    }
                                }

                                Row {
                                    spacing: Tokens.spacing_xs

                                    Keycap {
                                        text: "Super"
                                    }

                                    Keycap {
                                        text: "Shift"
                                    }

                                    Keycap {
                                        text: "Return"
                                    }

                                    Item {
                                        width: Tokens.spacing_s
                                        height: 1
                                    }

                                    Keycap {
                                        text: "Esc"
                                    }
                                }
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("PhosphorMark")

                            Row {
                                spacing: Tokens.spacing_m

                                PhosphorMark {
                                    implicitWidth: 32
                                    implicitHeight: 32
                                }

                                PhosphorMark {
                                    implicitWidth: 32
                                    implicitHeight: 32
                                    color: Appearance.text
                                }

                                PhosphorMark {
                                    implicitWidth: 32
                                    implicitHeight: 32
                                    isMask: false
                                }
                            }
                        }
                    }
                }

                // ── TabularText, DecorationSlot, SettleAnimation ─────
                SectionBlock {
                    title: qsTr("TabularText, DecorationSlot, and SettleAnimation")
                    subtitle: qsTr("Monospace tabular figures with change ticks, pluggable surface decorations, and spring settling.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_l

                        SpecimenTile {
                            caption: qsTr("TabularText + tickOnChange")

                            Row {
                                spacing: Tokens.spacing_l

                                TabularText {
                                    text: "14:32:" + String(10 + (root.tabularTickCount % 50)).padStart(2, "0")
                                    font.pixelSize: Tokens.font_size_title_m
                                    tickOnChange: true
                                    t: 0.15
                                }

                                TabularText {
                                    text: (64.2 + (root.tabularTickCount % 10) * 1.3).toFixed(1) + "%"
                                    font.pixelSize: Tokens.font_size_title_m
                                    tickOnChange: true
                                    t: 0.55
                                }

                                ShellButton {
                                    text: qsTr("Tick")
                                    onClicked: root.tabularTickCount += 1
                                }
                            }
                        }

                        SpecimenTile {
                            caption: decorationSlot.active ? qsTr("DecorationSlot (active)") : qsTr("DecorationSlot (fallback)")

                            Row {
                                spacing: Tokens.spacing_m

                                Rectangle {
                                    id: decoratedFrame

                                    width: 148
                                    height: 44
                                    radius: Math.min(Tokens.radius_m, Appearance.radius)
                                    color: Appearance.recess
                                    border.width: decorationSlot.active ? 0 : 1
                                    border.color: Appearance.outline

                                    DecorationSlot {
                                        id: decorationSlot

                                        anchors.fill: parent
                                        component: root.decorationActive ? sampleDecorationComponent : null
                                        contentItem: decoratedFrame
                                        surfacePath: "shell.showcase.sample"
                                        focused: true
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: decorationSlot.active ? qsTr("Pack active") : qsTr("Own border")
                                        color: Appearance.text
                                        font.family: Tokens.font_family_ui
                                        font.pixelSize: Tokens.font_size_label_s
                                    }
                                }

                                ShellButton {
                                    text: root.decorationActive ? qsTr("Disable") : qsTr("Enable")
                                    onClicked: root.decorationActive = !root.decorationActive
                                }
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("SettleAnimation (shell.settle)")

                            Column {
                                spacing: Tokens.spacing_s

                                Rectangle {
                                    id: settleTrack

                                    width: 220
                                    height: 20
                                    radius: 10
                                    color: Appearance.recess
                                    border.width: 1
                                    border.color: Appearance.outline

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 3
                                        width: Math.max(14, (settleTrack.width - 6) * root.settleProgress)
                                        radius: 7
                                        color: Qt.alpha(Appearance.accent, 0.35)

                                        Behavior on width {
                                            SettleAnimation {}
                                        }
                                    }

                                    Rectangle {
                                        y: 2
                                        x: 2 + (settleTrack.width - width - 4) * root.settleProgress
                                        width: 16
                                        height: 16
                                        radius: Tokens.radius_s
                                        color: Appearance.accent

                                        Behavior on x {
                                            SettleAnimation {}
                                        }
                                    }
                                }

                                Row {
                                    spacing: Tokens.spacing_s

                                    ShellButton {
                                        text: "15%"
                                        highlighted: root.settleProgress === 0.15
                                        onClicked: root.settleProgress = 0.15
                                    }

                                    ShellButton {
                                        text: "50%"
                                        highlighted: root.settleProgress === 0.5
                                        onClicked: root.settleProgress = 0.5
                                    }

                                    ShellButton {
                                        text: "85%"
                                        highlighted: root.settleProgress === 0.85
                                        onClicked: root.settleProgress = 0.85
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Spectrum Primitives & MediaCard ──────────────────
                SectionBlock {
                    title: qsTr("Spectrum primitives and MediaCard")
                    subtitle: qsTr("SpectrumRail, SpectrumStroke, SpectrumUnderline, SpectrumVisualizer styles, and MediaCard with sample audio.")

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_l

                        MediaCard {
                            Layout.alignment: Qt.AlignTop
                            player: mockPlayer
                            spectrum: mockSpectrum
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Tokens.spacing_m

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Tokens.spacing_m

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("SpectrumVisualizer (ribbon, bars, halo)")
                                    color: Appearance.muted
                                    font.family: Tokens.font_family_mono
                                    font.pixelSize: Tokens.font_size_label_s
                                }

                                ShellButton {
                                    text: root.spectrumPlaying ? qsTr("Pause wave") : qsTr("Play wave")
                                    onClicked: root.spectrumPlaying = !root.spectrumPlaying
                                }
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: Tokens.spacing_m

                                SpecimenTile {
                                    caption: "ribbon"

                                    SpectrumVisualizer {
                                        width: 170
                                        height: 68
                                        style: "ribbon"
                                        playing: root.spectrumPlaying
                                        spectrum: mockSpectrum
                                    }
                                }

                                SpecimenTile {
                                    caption: "bars"

                                    SpectrumVisualizer {
                                        width: 170
                                        height: 68
                                        style: "bars"
                                        playing: root.spectrumPlaying
                                        spectrum: mockSpectrum
                                    }
                                }

                                SpecimenTile {
                                    caption: "halo"

                                    SpectrumVisualizer {
                                        width: 170
                                        height: 68
                                        style: "halo"
                                        playing: root.spectrumPlaying
                                        spectrum: mockSpectrum
                                    }
                                }
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: Tokens.spacing_m

                                SpecimenTile {
                                    caption: qsTr("SpectrumRail")

                                    Column {
                                        spacing: Tokens.spacing_s

                                        SpectrumRail {
                                            width: 180
                                            thickness: 4
                                        }

                                        SpectrumRail {
                                            width: 180
                                            thickness: 4
                                            sliceStart: 0.2
                                            sliceEnd: 0.78
                                            gleam: true
                                        }
                                    }
                                }

                                SpecimenTile {
                                    caption: qsTr("SpectrumStroke")

                                    Row {
                                        spacing: Tokens.spacing_s

                                        Rectangle {
                                            width: 54
                                            height: 30
                                            radius: Tokens.radius_s
                                            color: Appearance.recess

                                            SpectrumStroke {
                                                anchors.fill: parent
                                                radius: parent.radius
                                                t: 0.15
                                            }
                                        }

                                        Rectangle {
                                            width: 54
                                            height: 30
                                            radius: Tokens.radius_s
                                            color: Appearance.recess

                                            SpectrumStroke {
                                                anchors.fill: parent
                                                radius: parent.radius
                                                t: 0.5
                                                active: true
                                            }
                                        }

                                        Rectangle {
                                            width: 54
                                            height: 30
                                            radius: Tokens.radius_s
                                            color: Appearance.recess

                                            SpectrumStroke {
                                                anchors.fill: parent
                                                radius: parent.radius
                                                t: 0.85
                                                focused: true
                                            }
                                        }
                                    }
                                }

                                SpecimenTile {
                                    caption: qsTr("SpectrumUnderline")

                                    Row {
                                        spacing: Tokens.spacing_m

                                        Column {
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: Tokens.spacing_s

                                            SpectrumUnderline {
                                                length: 120
                                                value: 0.65
                                                t: 0.35
                                            }

                                            SpectrumUnderline {
                                                id: tickUnderline

                                                length: 120
                                                value: 1.0
                                                t: 0.8
                                                restOpacity: 0.35
                                            }
                                        }

                                        ShellButton {
                                            text: qsTr("Tick")
                                            onClicked: tickUnderline.tick()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── WindowMapCard & WindowThumbnail ──────────────────
                SectionBlock {
                    title: qsTr("WindowMapCard and WindowThumbnail")
                    subtitle: qsTr("Card and row window specimens plus a standalone WindowThumbnail fallback frame.")

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_m

                        WindowMapCard {
                            width: 170
                            height: 108
                            colorIndex: 0
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "win-1",
                                    "appId": "utilities-terminal",
                                    "iconName": "utilities-terminal",
                                    "title": "Terminal",
                                    "occupied": true
                                })
                        }

                        WindowMapCard {
                            width: 170
                            height: 108
                            colorIndex: 1
                            selected: true
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "win-2",
                                    "appId": "internet-web-browser",
                                    "iconName": "internet-web-browser",
                                    "title": "Selected window",
                                    "occupied": true
                                })
                        }

                        WindowMapCard {
                            width: 170
                            height: 108
                            colorIndex: 2
                            cursor: true
                            ringRoom: 4
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "win-3",
                                    "appId": "folder",
                                    "iconName": "folder",
                                    "title": "Keyboard cursor",
                                    "occupied": true
                                })
                        }

                        WindowMapCard {
                            width: 170
                            height: 108
                            colorIndex: 3
                            tabDropTarget: true
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "win-4",
                                    "appId": "audio-x-generic",
                                    "iconName": "audio-x-generic",
                                    "title": "Tab drop target",
                                    "occupied": true
                                })
                        }

                        WindowMapCard {
                            width: 170
                            height: 108
                            colorIndex: 0
                            livePreview: false
                            windowInfo: ({
                                    "occupied": false,
                                    "zoneNumber": 3
                                })
                        }

                        Rectangle {
                            width: 220
                            height: 108
                            radius: Math.min(Tokens.radius_m, Appearance.radius)
                            color: Appearance.recess
                            border.width: 1
                            border.color: Appearance.outline
                            clip: true

                            WindowThumbnail {
                                id: sampleThumbnail

                                anchors.fill: parent
                                windowId: "sample-window-1"
                                active: true
                                fillMode: WindowThumbnail.PreserveAspectCrop
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                width: parent.width - Tokens.spacing_l
                                visible: !sampleThumbnail.hasFrame
                                spacing: Tokens.spacing_xs

                                ShellIcon {
                                    Layout.alignment: Qt.AlignHCenter
                                    width: 22
                                    height: 22
                                    source: "preferences-system-windows"
                                    color: Appearance.muted
                                }

                                Text {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: qsTr("WindowThumbnail · %1").arg(root.thumbnailStatusLabel(sampleThumbnail.status))
                                    color: Appearance.text
                                    font.family: Tokens.font_family_mono
                                    font.pixelSize: Tokens.font_size_label_s
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Fallback placeholder when no compositor capture is attached.")
                                    color: Appearance.muted
                                    font.family: Tokens.font_family_ui
                                    font.pixelSize: Tokens.font_size_label_s
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_m

                        WindowMapCard {
                            Layout.fillWidth: true
                            row: true
                            colorIndex: 0
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "row-1",
                                    "appId": "utilities-terminal",
                                    "iconName": "utilities-terminal",
                                    "title": "Row card (normal)",
                                    "occupied": true
                                })
                        }

                        WindowMapCard {
                            Layout.fillWidth: true
                            row: true
                            colorIndex: 2
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "row-2",
                                    "appId": "folder",
                                    "iconName": "folder",
                                    "title": "Row card (urgent)",
                                    "occupied": true,
                                    "urgent": true
                                })
                        }

                        WindowMapCard {
                            Layout.fillWidth: true
                            row: true
                            colorIndex: 3
                            livePreview: false
                            windowInfo: ({
                                    "windowId": "row-3",
                                    "appId": "audio-x-generic",
                                    "iconName": "audio-x-generic",
                                    "title": "Row card (offscreen)",
                                    "occupied": true,
                                    "offscreen": true
                                })
                        }
                    }
                }

                // ── PlacementMiniature ───────────────────────────────
                SectionBlock {
                    title: qsTr("PlacementMiniature")
                    subtitle: qsTr("Live layout miniature with edge morphing across snapping, tiling, and scrolling modes.")

                    RowLayout {
                        spacing: Tokens.spacing_s

                        ShellButton {
                            text: qsTr("Snapping")
                            highlighted: mockMiniatureModel.mode === 0
                            onClicked: mockMiniatureModel.setMode(0)
                        }

                        ShellButton {
                            text: qsTr("Tiling")
                            highlighted: mockMiniatureModel.mode === 1
                            onClicked: mockMiniatureModel.setMode(1)
                        }

                        ShellButton {
                            text: qsTr("Scrolling")
                            highlighted: mockMiniatureModel.mode === 2
                            onClicked: mockMiniatureModel.setMode(2)
                        }

                        Text {
                            Layout.leftMargin: Tokens.spacing_m
                            text: root.lastMiniatureAction
                            color: Appearance.muted
                            font.family: Tokens.font_family_mono
                            font.pixelSize: Tokens.font_size_label_s
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: Tokens.spacing_l

                        SpecimenTile {
                            caption: qsTr("Expanded interactive")

                            PlacementMiniature {
                                id: interactiveMiniature

                                implicitWidth: 288
                                model: mockMiniatureModel
                                interactive: true
                                labels: true
                                ground: Appearance.card
                                selectedCellId: "tile-1"
                                onCellClicked: id => {
                                    selectedCellId = id;
                                    root.lastMiniatureAction = qsTr("Selected cell %1").arg(id);
                                }

                                Connections {
                                    target: mockMiniatureModel

                                    function onChanged(): void {
                                        const current = mockMiniatureModel.cells || [];
                                        if (!current.some(cell => cell.id === interactiveMiniature.selectedCellId))
                                            interactiveMiniature.selectedCellId = current.length > 0 ? current[0].id : "";
                                    }
                                }
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("Continuous edges")

                            PlacementMiniature {
                                implicitWidth: 224
                                model: mockMiniatureModel
                                separatedCells: false
                                labels: true
                                ground: Appearance.card
                            }
                        }

                        SpecimenTile {
                            caption: qsTr("Bar chip scale")

                            PlacementMiniature {
                                implicitWidth: 72
                                model: mockMiniatureModel
                                ground: Appearance.card
                            }
                        }
                    }
                }

                // ── WorkspaceNavigator ───────────────────────────────
                SectionBlock {
                    title: qsTr("WorkspaceNavigator")
                    subtitle: qsTr("Keyboard-navigable workspace map and window list with tiling and scrolling strip modes.")

                    RowLayout {
                        spacing: Tokens.spacing_s

                        ShellButton {
                            text: qsTr("Tiling view")
                            highlighted: mockNavigatorMap.mode === 1
                            onClicked: mockNavigatorMap.mode = 1
                        }

                        ShellButton {
                            text: qsTr("Scrolling strip")
                            highlighted: mockNavigatorMap.mode === 2
                            onClicked: mockNavigatorMap.mode = 2
                        }

                        Text {
                            Layout.leftMargin: Tokens.spacing_m
                            text: root.lastNavigatorAction
                            color: Appearance.muted
                            font.family: Tokens.font_family_mono
                            font.pixelSize: Tokens.font_size_label_s
                        }
                    }

                    ShellSurface {
                        Layout.fillWidth: true
                        implicitHeight: navigator.implicitHeight + Tokens.spacing_l * 2
                        shadowed: false

                        WorkspaceNavigator {
                            id: navigator

                            anchors.fill: parent
                            anchors.margins: Tokens.spacing_l
                            map: mockNavigatorMap
                            livePreviews: false
                            selectOnly: false
                            onSelectedIdChanged: {
                                if (selectedId !== "")
                                    root.lastNavigatorAction = qsTr("Selected window %1").arg(selectedId);
                            }
                        }
                    }
                }
            }
        }
    }
}
