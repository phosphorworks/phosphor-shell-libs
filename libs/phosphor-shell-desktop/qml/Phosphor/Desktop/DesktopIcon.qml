// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import Phosphor.Design
import Phosphor.Widgets as Widgets

// One icon of the desktop: a picture, and the name below it. DesktopIcons makes one for each file.
//
// The wallpaper can have each color, so no text and no line icon is directly on it. The name and the
// line icon have a plate of the shell surface. An icon below the pointer, a selected icon, a drop
// target and the focus ring have that plate below the full icon. Thus their colors have the contrast
// of a surface.
//
// A long name has two lines and then an ellipsis. A selected icon shows the full name.
Item {
    id: root

    enum Size {
        Small,
        Medium,
        Large
    }

    // ── The file: the roles of the source model ─────────────────────────────
    // The text to show. It must be safe to show.
    required property string label
    // The name of the file, for the field of a rename.
    required property string name
    // A value of IconKind.
    required property int kind
    // The icon of an app: a name of the icon theme or an absolute path.
    required property string icon
    // The absolute path, for a preview. Empty when no text can name the file.
    required property string path
    // The time of the last change of the content. A new time loads the preview again.
    required property real modified
    // The time of the last change of the file, also of its name or its rights. When the preview did
    // not load, a new time loads it again.
    required property real changed
    // Which file it is, as text. Without it, the symbol shows while a new content loads.
    property string fileId
    required property bool isSymlink
    // False for an app that the user did not allow to start.
    required property bool mayLaunch

    // ── The state ───────────────────────────────────────────────────────────
    property int iconSize: DesktopIcon.Medium
    property bool previews: true
    property bool selected: false
    // The position of the keyboard. The ring shows only while the user works with the keys.
    property bool current: false
    property bool cut: false
    property bool dropTarget: false
    property bool renaming: false
    // How many icons get a new name with the field.
    property int renameCount: 1
    // Why the typed name is not valid. The field stays open, so that the user corrects the name.
    property string renameError
    // The app renames the file now.
    property bool renameWaits: false
    // The pointer is above the icon.
    property bool hot: hover.hovered

    signal pressed(int modifiers)
    signal opened
    signal menuRequested(point position)
    // `changed` is false when the user did not change the name.
    signal renamed(string name, bool changed)
    signal renameEdited
    signal renameCanceled
    signal renameLeft

    readonly property real picture: iconSize === DesktopIcon.Small ? 32 : iconSize === DesktopIcon.Large ? 64 : 48
    readonly property bool blocked: kind === IconKind.AppLink && !mayLaunch
    readonly property bool _link: isSymlink || kind === IconKind.LocationLink
    readonly property bool _plate: hot || selected || dropTarget || current || renaming
    readonly property bool _expanded: selected && !renaming
    readonly property string _about: {
        const parts = [];
        if (kind === IconKind.Folder)
            parts.push(qsTr("Folder"));
        else if (kind === IconKind.Picture)
            parts.push(qsTr("Picture"));
        else if (kind === IconKind.Archive)
            parts.push(qsTr("Archive"));
        else if (kind === IconKind.AppLink)
            parts.push(qsTr("App"));
        else if (kind === IconKind.LocationLink)
            parts.push(qsTr("Link to a location"));
        if (isSymlink && kind !== IconKind.LocationLink)
            parts.push(qsTr("Link"));
        if (blocked)
            parts.push(qsTr("Launching not allowed"));
        if (cut)
            parts.push(qsTr("Cut"));
        return parts.join(", ");
    }

    implicitWidth: picture + Metrics.space48
    implicitHeight: face.y + picture + Metrics.space4 + 2 * Metrics.lineLabel + Metrics.space4 + Metrics.space8
    width: implicitWidth
    // The full name of a selected icon can need more than its place, and it takes the pointer there.
    height: Math.max(implicitHeight, _expanded ? plate.height : 0)
    z: renaming || _expanded ? 1 : 0

    Accessible.role: Accessible.ListItem
    Accessible.name: root.label
    Accessible.description: _about
    Accessible.focusable: true
    Accessible.focused: current
    Accessible.selectable: true
    Accessible.selected: selected
    Accessible.onPressAction: opened()

    HoverHandler {
        id: hover
    }

    TapHandler {
        enabled: !root.renaming
        gesturePolicy: TapHandler.WithinBounds
        onTapped: root.pressed(point.modifiers)
        // Two clicks with Ctrl select and clear.
        onDoubleTapped: if (point.modifiers === Qt.NoModifier)
            root.opened()
    }

    TapHandler {
        enabled: !root.renaming
        acceptedButtons: Qt.RightButton
        // Each tap of a finger would count as this button.
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        gesturePolicy: TapHandler.WithinBounds
        onTapped: eventPoint => root.menuRequested(eventPoint.position)
    }

    // The plate of the full icon.
    Rectangle {
        id: plate

        width: parent.width
        height: title.y + title.height + Metrics.space6
        radius: Metrics.radiusControl
        color: root._plate ? Theme.shellSurface : "transparent"
        border.width: root._plate ? Metrics.lineWidth : 0
        border.color: Theme.line

        Behavior on color {
            Tint {}
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.selected || root.dropTarget ? Theme.selected : root.hot ? Theme.hover : "transparent"
            border.width: root.dropTarget ? Metrics.focusWidth : root.selected ? Metrics.lineWidth : 0
            border.color: root.dropTarget ? Theme.target : Theme.accent
        }

        // The ring is inside the plate, because its color has no sure contrast on a wallpaper.
        Item {
            anchors.fill: parent
            anchors.margins: Metrics.focusOffset + Metrics.space2

            FocusRing {
                objectName: "ring"
                around: Math.max(0, Metrics.radiusControl - Metrics.focusOffset - Metrics.space2)
                visible: root.current
            }
        }
    }

    Item {
        id: face

        readonly property bool showsPicture: (preview.item as DesktopPreview)?.ready ?? false
        readonly property bool showsApp: (app.item as DesktopAppIcon)?.status === Widgets.ThemeIcon.Ready

        anchors.horizontalCenter: parent.horizontalCenter
        y: Metrics.space10
        width: showsPicture ? Math.round(root.picture * 4 / 3) : root.picture
        height: root.picture
        opacity: root.cut ? Theme.disabled : 1

        Loader {
            id: app

            anchors.fill: parent
            active: root.kind === IconKind.AppLink

            sourceComponent: DesktopAppIcon {
                icon: root.icon
            }
        }

        Loader {
            id: preview

            anchors.centerIn: parent
            width: Math.round(root.picture * 4 / 3)
            height: root.picture
            active: root.kind === IconKind.Picture && root.previews && root.path.startsWith("/")

            sourceComponent: DesktopPreview {
                objectName: "preview"
                path: root.path
                modified: root.modified
                changed: root.changed
                fileId: root.fileId
                radius: Metrics.radiusInner
                visible: ready
                Accessible.ignored: true

                Rectangle {
                    anchors.fill: parent
                    z: 1
                    radius: Metrics.radiusInner
                    color: "transparent"
                    border.width: Metrics.lineWidth
                    border.color: Theme.line
                }
            }
        }

        // A file with no picture of its content.
        Rectangle {
            anchors.fill: parent
            visible: !face.showsPicture && !face.showsApp
            radius: root.iconSize === DesktopIcon.Small ? Metrics.radiusInner : root.iconSize === DesktopIcon.Large ? Metrics.radiusCard : Metrics.radiusControl
            color: root._plate ? Theme.field : Theme.shellSurface
            border.width: Metrics.lineWidth
            border.color: Theme.line

            Icon {
                objectName: "glyph"
                anchors.centerIn: parent
                name: {
                    switch (root.kind) {
                    case IconKind.Folder:
                        return "folder";
                    case IconKind.AppLink:
                        return "window";
                    case IconKind.LocationLink:
                        return "globe";
                    case IconKind.Picture:
                        return "image";
                    case IconKind.Archive:
                        return "package";
                    case IconKind.Trash:
                        return "trash";
                    default:
                        return "file";
                    }
                }
                size: Math.round(root.picture * 0.54)
                color: root.kind === IconKind.Folder ? Theme.text : Theme.muted
            }
        }
    }

    // The mark of a link, or of an app that cannot start yet.
    Loader {
        x: face.x - Metrics.space6
        y: face.y + face.height - height + Metrics.space4
        width: Metrics.space20
        height: width
        active: root._link || root.blocked

        sourceComponent: Rectangle {
            radius: width / 2
            color: Theme.surface
            border.width: Metrics.lineWidth
            border.color: Theme.line

            Icon {
                objectName: "mark"
                anchors.centerIn: parent
                name: root.blocked ? "lock" : "link"
                size: Metrics.space12
                color: root.blocked ? Theme.warning : Theme.text
            }
        }
    }

    // The plate of the name.
    Rectangle {
        anchors.centerIn: title
        visible: !root._plate
        width: Math.min(title.width, Math.ceil(title.contentWidth)) + 2 * Metrics.space6
        height: title.height + Metrics.space4
        radius: Metrics.radiusInner
        color: Theme.shellSurface
    }

    Text {
        id: title

        objectName: "label"
        x: Metrics.space8
        y: face.y + face.height + Metrics.space6 + Metrics.space2
        width: parent.width - 2 * Metrics.space8
        visible: !root.renaming
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        maximumLineCount: root._expanded ? 8 : 2
        elide: Text.ElideRight
        text: root.label
        textFormat: Text.PlainText
        // The muted color has too little contrast on the tint of a selected icon.
        color: root.cut && !root.selected ? Theme.muted : Theme.text
        lineHeight: Metrics.lineLabel
        lineHeightMode: Text.FixedHeight
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textLabel
        font.weight: Metrics.weightStrong
        // The item has the name.
        Accessible.ignored: true
    }

    // The name as a field. The field selects the name without its extension, so that the user types
    // only the new name.
    Loader {
        anchors.horizontalCenter: parent.horizontalCenter
        y: title.y - Metrics.space4
        width: parent.width + Metrics.space4
        active: root.renaming

        sourceComponent: InputField {
            id: field

            // A field can change a text that is not one line, so the user changed it only when it is
            // another text than this one.
            property string _before
            property int _cursor: 0
            // The open menu of this field. It has the focus.
            property FieldMenu _menu: null

            function _openMenu(): FieldMenu {
                const menu = TextMenus.current as FieldMenu;
                return menu !== null && menu.editor === field && menu.isOpen() ? menu : null;
            }

            function _leave(): void {
                if (!activeFocus && Window.active)
                    root.renameLeft();
            }

            function _submit(): void {
                _cursor = cursorPosition;
                root.renamed(text, text !== _before);
            }

            objectName: "renameField"
            implicitHeight: Metrics.controlHeight
            readOnly: root.renameWaits
            horizontalAlignment: Text.AlignHCenter
            leftPadding: Metrics.space8
            rightPadding: Metrics.space8
            font.pixelSize: Metrics.textLabel
            errorText: root.renameError
            Accessible.name: root.renameCount > 1 ? qsTr("New name for %n icons", "", root.renameCount) : qsTr("Name")
            onTextEdited: root.renameEdited()
            // Qt moves the cursor to the end here. The user types on where the cursor was.
            onReadOnlyChanged: cursorPosition = _cursor
            // The menu gives the focus back when it closes, except when the app gave it to another item.
            onActiveFocusChanged: {
                _menu = activeFocus ? null : _openMenu();
                if (_menu === null)
                    _leave();
            }
            Component.onCompleted: {
                text = root.name;
                _before = text;
                const dot = text.lastIndexOf(".");
                forceActiveFocus();
                select(0, root.kind !== IconKind.Folder && dot > 0 ? dot : text.length);
            }
            // The keys stop here, so that they do not also open the icon.
            // A held key does not ask again and again.
            Keys.onReturnPressed: event => {
                if (!event.isAutoRepeat)
                    _submit();
            }
            Keys.onEnterPressed: event => {
                if (!event.isAutoRepeat)
                    _submit();
            }
            Keys.onEscapePressed: root.renameCanceled()

            Connections {
                target: field._menu

                function onClosed(): void {
                    field._menu = null;
                    field._leave();
                }
            }
        }
    }
}
