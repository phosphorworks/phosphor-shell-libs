// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Phosphor.Theme
import Phosphor.Design as Design
import Phosphor.Widgets

Basic.Popup {
    id: root
    required property var controller
    property string mode: "save"
    property var preset: ({})
    property bool includeWallpaper: false
    property bool includeBar: false
    property bool saveCopy: false
    // The control that opened the dialog, the scope that it is in, and true when it showed its focus ring.
    property Item _opener: null
    property Item _scope: null
    property bool _ring: false
    modal: true
    focus: true
    padding: Design.Metrics.pageMargin
    width: Math.min(460, parent.width - 40)
    x: (parent.width - width) / 2
    y: Math.max(20, (parent.height - height) / 2)
    closePolicy: Basic.Popup.NoAutoClose
    Component.onCompleted: if (controller.closePending)
        show("close", {})
    function show(kind, value) {
        if (!visible) {
            _opener = parent.Window.window?.activeFocusItem ?? null;
            _ring = _opener?.visualFocus ?? false;
            _scope = _opener;
            while (_scope && !(_scope instanceof FocusScope))
                _scope = _scope.parent;
        }
        mode = kind;
        preset = value || {};
        includeWallpaper = false;
        includeBar = false;
        saveCopy = false;
        name.text = kind === "import" ? preset.name || "" : "";
        open();
        Qt.callLater(() => {
            if (mode === "save" || mode === "import")
                name.forceActiveFocus();
            else
                cancel.forceActiveFocus();
        });
    }
    function dismiss() {
        controller.keepEditing();
        close();
    }
    Connections {
        target: root.controller
        function onClosePendingChanged() {
            if (root.controller.closePending)
                root.show("close", {});
            else if (root.mode === "close")
                root.close();
        }
    }
    // The popup gives the focus back, but with a reason that shows no ring. When the opener is gone, its scope knows the
    // control that got its focus.
    onClosed: {
        const focused = parent.Window.window?.activeFocusItem;
        if (_scope && !_opener?.Window.window)
            _scope.forceActiveFocus(_ring ? Qt.TabFocusReason : Qt.OtherFocusReason);
        else if (_ring && focused?.focusReason !== undefined)
            focused.focusReason = Qt.TabFocusReason;
    }
    background: ShellSurface {}
    Basic.Overlay.modal: Rectangle {
        objectName: "appearanceShade"
        color: Design.Theme.shade
    }
    contentItem: ColumnLayout {
        spacing: 18
        Keys.onEscapePressed: root.dismiss()
        LookText {
            Layout.fillWidth: true
            size: Design.Metrics.textHeading
            strong: true
            text: root.mode === "close" ? qsTr("Apply your changes?") : root.mode === "delete" ? qsTr("Delete %1?").arg(root.preset.name) : root.mode === "save" ? qsTr("Save current look") : root.mode === "import" ? qsTr("Import a look") : qsTr("Apply %1").arg(root.preset.name)
            Accessible.role: Accessible.Heading
        }
        LookText {
            Layout.fillWidth: true
            muted: true
            visible: text !== ""
            text: root.mode === "close" ? qsTr("The desktop shows a preview that is not saved.") : root.mode === "delete" ? qsTr("The look of the desktop stays as it is.") : ""
        }
        Design.InputField {
            id: name
            Layout.fillWidth: true
            visible: root.mode === "save" || root.mode === "import"
            maximumLength: 60
            placeholderText: qsTr("Name")
            Accessible.name: qsTr("Preset name")
            selectByMouse: true
        }
        Column {
            Layout.fillWidth: true
            visible: root.mode === "save" || root.mode === "preset" || root.mode === "import"
            LookToggle {
                text: qsTr("Include wallpapers")
                enabled: root.mode === "save" || !!root.preset.settings?.wallpapers
                checked: root.includeWallpaper
                onToggled: checked => root.includeWallpaper = checked
            }
            LookToggle {
                text: qsTr("Include the bar and the dock")
                enabled: root.mode === "save" || !!root.preset.settings?.barLayout
                checked: root.includeBar
                onToggled: checked => root.includeBar = checked
            }
            LookToggle {
                visible: root.mode === "import"
                text: qsTr("Save a copy to my presets")
                checked: root.saveCopy
                onToggled: checked => root.saveCopy = checked
            }
        }
        LookText {
            Layout.fillWidth: true
            visible: !!text
            text: AppearanceLibrary.error || AppearanceStore.error
            color: Design.Theme.danger
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Design.PushButton {
                id: cancel
                text: root.mode === "close" ? qsTr("Keep editing") : qsTr("Cancel")
                flat: true
                onClicked: root.dismiss()
            }
            Item {
                Layout.fillWidth: true
            }
            Design.PushButton {
                visible: root.mode === "close"
                text: qsTr("Discard")
                onClicked: {
                    root.controller.discard();
                    root.close();
                }
            }
            Design.PushButton {
                highlighted: true
                text: root.mode === "close" ? qsTr("Apply") : root.mode === "delete" ? qsTr("Delete") : root.mode === "save" ? qsTr("Save") : qsTr("Apply")
                enabled: !AppearanceLibrary.busy && ((root.mode !== "save" && (root.mode !== "import" || !root.saveCopy)) || name.text.trim().length > 0)
                onClicked: {
                    let success = false;
                    // These change the button that opened the dialog, and a list passes on only a focus that it has.
                    const first = root.mode === "delete" || root.mode === "preset";
                    if (first)
                        root.close();
                    if (root.mode === "close")
                        success = root.controller.apply(true);
                    else if (root.mode === "delete")
                        success = AppearanceLibrary.removePreset(root.preset.id);
                    else if (root.mode === "save")
                        success = AppearanceLibrary.savePreset(name.text, root.includeWallpaper, root.includeBar);
                    else {
                        success = AppearanceLibrary.previewPreset(root.mode === "import" ? "imported" : root.preset.id, root.includeWallpaper, root.includeBar);
                        if (success && root.mode === "import" && root.saveCopy)
                            success = AppearanceLibrary.saveImported(name.text);
                    }
                    if (success)
                        root.close();
                    else if (first)
                        root.open();
                }
            }
        }
    }
}
