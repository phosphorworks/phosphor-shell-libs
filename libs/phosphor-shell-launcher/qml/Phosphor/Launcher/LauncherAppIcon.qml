// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Widgets
import org.kde.kirigami as Kirigami

// Full-color freedesktop icon for launcher app and window entries, falling back
// to an accent-colored ShellIcon vector when no theme icon resolves.
Item {
    id: root

    property string iconName: ""
    property bool isWindow: false
    property real fallbackSize: Math.min(width, height)

    readonly property string fallbackName: {
        const id = iconName.toLowerCase();
        if (/firefox|chrom|browser/.test(id))
            return "internet-web-browser";
        if (/dolphin|folder|files/.test(id))
            return "folder";
        if (/kate|konsole|terminal|code/.test(id))
            return "utilities-terminal";
        return isWindow ? "preferences-system-windows" : "application-x-executable";
    }

    Kirigami.Icon {
        id: themeIcon

        objectName: "launcherAppThemeIcon"
        anchors.fill: parent
        visible: root.iconName !== ""
        opacity: themeIcon.status === Kirigami.Icon.Ready ? 1 : 0
        source: root.iconName
        fallback: ""
        isMask: false
        smooth: true
    }

    ShellIcon {
        id: fallbackIcon

        objectName: "launcherVectorIcon"
        anchors.centerIn: parent
        width: root.fallbackSize
        height: root.fallbackSize
        visible: root.iconName === "" || themeIcon.status !== Kirigami.Icon.Ready
        source: root.iconName === "" || themeIcon.status !== Kirigami.Icon.Ready ? root.fallbackName : ""
        color: Appearance.accent
        isMask: true
    }
}
