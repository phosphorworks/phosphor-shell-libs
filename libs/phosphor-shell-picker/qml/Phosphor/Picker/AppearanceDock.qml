// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Theme
import Phosphor.Design as Design

// The dock, and the apps in the bar and in the dock. The two show the same apps, so the apps that
// show and the marks of an app are one setting for the two.
Column {
    id: root
    spacing: Design.Metrics.gapSection

    Design.SettingSection {
        text: qsTr("Dock")
        Design.SettingGroup {
            width: parent.width
            LookToggle {
                text: qsTr("Show the dock")
                setting: "dockEnabled"
            }
            LookChoice {
                enabled: Appearance.dockEnabled
                text: qsTr("Edge of the screen")
                setting: "dockEdge"
                options: [
                    {
                        value: "bottom",
                        text: qsTr("Bottom")
                    },
                    {
                        value: "top",
                        text: qsTr("Top")
                    },
                    {
                        value: "left",
                        text: qsTr("Left")
                    },
                    {
                        value: "right",
                        text: qsTr("Right")
                    }
                ]
            }
            LookRange {
                enabled: Appearance.dockEnabled
                text: qsTr("Size of the icons")
                setting: "dockIconSize"
                minimum: 32
                maximum: 64
                step: 4
            }
            LookRange {
                enabled: Appearance.dockEnabled
                text: qsTr("Size below the pointer")
                setting: "dockMagnify"
                minimum: 100
                maximum: 200
                step: 10
                format: value => value <= 100 ? qsTr("Off") : qsTr("%1 %").arg(Math.round(value))
            }
            LookChoice {
                enabled: Appearance.dockEnabled
                text: qsTr("Hide the dock")
                setting: "dockAutoHide"
                options: [
                    {
                        value: "never",
                        text: qsTr("Never")
                    },
                    {
                        value: "dodge",
                        text: qsTr("Behind a window")
                    },
                    {
                        value: "always",
                        text: qsTr("Always")
                    }
                ]
            }
        }
    }

    Design.SettingSection {
        text: qsTr("Apps")
        Design.SettingGroup {
            width: parent.width
            LookChoice {
                text: qsTr("Apps that run")
                setting: "appsScope"
                options: [
                    {
                        value: "all",
                        text: qsTr("All workspaces")
                    },
                    {
                        value: "workspace",
                        text: qsTr("This workspace")
                    }
                ]
            }
            LookChoice {
                text: qsTr("Windows of one app")
                setting: "appsGrouping"
                options: [
                    {
                        value: "app",
                        text: qsTr("One icon")
                    },
                    {
                        value: "window",
                        text: qsTr("An icon for each")
                    }
                ]
            }
        }
        Design.SettingGroup {
            width: parent.width
            LookToggle {
                text: qsTr("Name below the pointer")
                setting: "appsNames"
            }
            LookToggle {
                text: qsTr("Dot for an app that runs")
                setting: "appsIndicators"
            }
            LookToggle {
                text: qsTr("Pill for the app with the focus")
                setting: "appsFocusPill"
            }
            LookToggle {
                text: qsTr("Move when an app needs you")
                setting: "appsLively"
            }
            LookToggle {
                text: qsTr("Lines between the groups")
                setting: "appsLines"
            }
            // The badge and its number are one setting, because the number needs the badge.
            LookChoice {
                objectName: "newItemsRow"
                text: qsTr("New items")
                options: [
                    {
                        value: "off",
                        text: qsTr("Off")
                    },
                    {
                        value: "badge",
                        text: qsTr("Badge")
                    },
                    {
                        value: "number",
                        text: qsTr("Number")
                    }
                ]
                value: !Appearance.appsBadges ? "off" : Appearance.appsCounts ? "number" : "badge"
                onPicked: kind => AppearanceStore.setValues(Object.assign({}, Appearance.settings, {
                        appsBadges: kind !== "off",
                        appsCounts: kind === "number"
                    }))
            }
        }
    }
}
