// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Bar
import Phosphor.Shell
import Phosphor.Theme

Item {
    id: root

    width: 900
    height: 500

    QtObject {
        id: fakeApps

        property var items: [
            {
                "id": "org.example.one",
                "appId": "org.example.one",
                "name": "One",
                "desktopIcon": "",
                "iconName": "terminal",
                "pinned": true,
                "running": true,
                "focused": false,
                "attention": false,
                "count": 0,
                "windows": 1,
                "titles": ["One window"],
                "windowList": [
                    {
                        "id": "w1",
                        "title": "One window",
                        "focused": false,
                        "attention": false,
                        "minimized": false
                    }
                ]
            },
            {
                "id": "org.example.two",
                "appId": "org.example.two",
                "name": "Two",
                "desktopIcon": "",
                "iconName": "globe",
                "pinned": true,
                "running": false,
                "focused": false,
                "attention": false,
                "count": 0,
                "windows": 0,
                "titles": [],
                "windowList": []
            },
            {
                "id": "org.example.three",
                "appId": "org.example.three",
                "name": "Three",
                "desktopIcon": "",
                "iconName": "folder",
                "pinned": true,
                "running": true,
                "focused": false,
                "attention": false,
                "count": 0,
                "windows": 2,
                "titles": ["Doc A", "Doc B"],
                "windowList": [
                    {
                        "id": "w3a",
                        "title": "Doc A",
                        "focused": false,
                        "attention": false,
                        "minimized": false
                    },
                    {
                        "id": "w3b",
                        "title": "Doc B",
                        "focused": false,
                        "attention": false,
                        "minimized": false
                    }
                ]
            },
            {
                "separator": true
            },
            {
                "id": "org.example.four",
                "appId": "org.example.four",
                "name": "Four",
                "desktopIcon": "",
                "iconName": "edit",
                "pinned": false,
                "running": true,
                "focused": true,
                "attention": true,
                "count": 2,
                "windows": 1,
                "titles": ["Main file"],
                "windowList": [
                    {
                        "id": "w4",
                        "title": "Main file",
                        "focused": true,
                        "attention": true,
                        "minimized": false
                    }
                ]
            }
        ]
        property bool hasActiveWindow: true
        property var calls: []

        function indexOfApp(id) {
            return items.findIndex(e => e.separator !== true && e.id === id);
        }
        function appById(id) {
            return items.find(e => e.separator !== true && e.id === id) || {};
        }
        function launchApp(id) {
            calls = calls.concat(["launch:" + id]);
            return true;
        }
        function focusApp(id) {
            calls = calls.concat(["focusApp:" + id]);
            return true;
        }
        function focusWindow(id) {
            calls = calls.concat(["focusWin:" + id]);
            return true;
        }
        function closeWindow(id) {
            calls = calls.concat(["closeWin:" + id]);
            return true;
        }
        function togglePinned(id) {
            calls = calls.concat(["pin:" + id]);
        }
        function quitApp(id) {
            calls = calls.concat(["quit:" + id]);
            return true;
        }
    }

    Component {
        id: stripComp

        AppStripWidget {
            appsModel: fakeApps
        }
    }

    Component {
        id: panelComp

        AppWindowsPanel {}
    }

    Component {
        id: focusedAppComp

        FocusedApp {
            appsModel: fakeApps
        }
    }

    Component {
        id: overflowComp

        AppOverflowPanel {}
    }

    Component {
        id: dockComp

        DockHost {
            width: 800
            height: 400
            appsModel: fakeApps
        }
    }

    TestCase {
        name: "AppStripAndDock"
        when: windowShown

        function findClickable(item, label) {
            if (!item)
                return null;
            if (item.visible && item.width > 0 && item.height > 0 && typeof item.clicked === "function") {
                const accessibleName = item.Accessible ? String(item.Accessible.name || "") : "";
                const textProp = item.text !== undefined ? String(item.text) : "";
                if (accessibleName === label || textProp === label)
                    return item;
            }
            const children = item.children || [];
            for (let i = 0; i < children.length; ++i) {
                const hit = findClickable(children[i], label);
                if (hit)
                    return hit;
            }
            return null;
        }

        function init() {
            fakeApps.calls = [];
        }

        function test_overflow_keeps_focused_app_visible() {
            const widget = createTemporaryObject(stripComp, root, {
                "maxWidth": 115,
                "width": 115
            });
            verify(widget !== null);
            verify(widget.hiddenApps.length > 0, "narrow width collapses trailing apps behind overflow");
            const hiddenIds = widget.hiddenApps.map(a => a.id);
            verify(hiddenIds.indexOf("org.example.four") < 0, "focused app stays visible when overflowing");
        }

        function test_app_windows_panel_clicks_emit_signals() {
            const panel = createTemporaryObject(panelComp, root, {
                "app": fakeApps.items[2]
            });
            verify(panel !== null);
            waitForRendering(panel);

            const events = [];
            panel.windowActivated.connect(id => events.push("win:" + id));
            panel.windowClosed.connect(id => events.push("close:" + id));
            panel.newWindowRequested.connect(id => events.push("new:" + id));
            panel.togglePinRequested.connect(id => events.push("pin:" + id));
            panel.quitRequested.connect(id => events.push("quit:" + id));
            panel.closeRequested.connect(() => events.push("dismiss"));

            const docB = findClickable(panel, "Doc B");
            verify(docB !== null, "WindowThumb for Doc B renders");
            mouseClick(docB);

            const closeA = findClickable(panel, "Close Doc A");
            verify(closeA !== null, "close button for Doc A renders");
            mouseClick(closeA);

            const newWinBtn = findClickable(panel, "New window");
            verify(newWinBtn !== null, "New window action renders");
            mouseClick(newWinBtn);

            const unpinBtn = findClickable(panel, "Unpin");
            verify(unpinBtn !== null, "Unpin action renders");
            mouseClick(unpinBtn);

            const quitBtn = findClickable(panel, "Quit");
            verify(quitBtn !== null, "Quit action renders");
            mouseClick(quitBtn);

            compare(events, ["win:w3b", "dismiss", "close:w3a", "new:org.example.three", "dismiss", "pin:org.example.three", "quit:org.example.three", "dismiss"]);
        }

        function test_app_overflow_panel_click_does_not_force_close() {
            const panel = createTemporaryObject(overflowComp, root, {
                "hiddenApps": [fakeApps.items[1], fakeApps.items[2],
                    {
                        "id": "org.example.one",
                        "windowId": "w1",
                        "name": "One split",
                        "iconName": "terminal",
                        "running": true,
                        "windows": 1
                    }
                ]
            });
            verify(panel !== null);
            waitForRendering(panel);

            const activated = [];
            let closedCount = 0;
            panel.appActivated.connect((appId, windowId) => activated.push(appId + "|" + windowId));
            panel.closeRequested.connect(() => ++closedCount);

            const multiBtn = findClickable(panel, "Three");
            verify(multiBtn !== null);
            mouseClick(multiBtn);

            const splitBtn = findClickable(panel, "One split");
            verify(splitBtn !== null);
            mouseClick(splitBtn);

            compare(activated, ["org.example.three|", "org.example.one|w1"]);
            compare(closedCount, 0, "overflow panel lets host decide whether to close or transition");
        }

        // BAR-25: Downloads and the trash are after the apps, with a line between.
        function test_dockPlacesOpenAndFollowTheirSettings() {
            const opened = [];
            const host = createTemporaryObject(dockComp, root, {
                "openLocation": location => opened.push(String(location))
            });
            const ids = () => host._entries.filter(entry => entry.place).map(entry => entry.id);
            compare(ids(), ["place:downloads", "place:trash"]);
            verify(host._entries[host._entries.length - 3].separator);
            verify(host._openPlace("place:trash"));
            verify(host._openPlace("place:downloads"));
            verify(!host._openPlace("org.example.one"), "an app is no place");
            compare(opened[0], "trash:///");
            verify(opened[1].startsWith("file:///"), opened[1]);
            compare(fakeApps.calls.length, 0);
            verify(AppearanceStore.setValue("dockDownloads", false));
            verify(AppearanceStore.setValue("dockTrash", false));
            compare(host._entries.length, fakeApps.items.length, "no place leaves no line");
            AppearanceStore.setValue("dockDownloads", true);
            AppearanceStore.setValue("dockTrash", true);
        }

        function test_app_strip_widget_clicks_dispatch_actions() {
            const widget = createTemporaryObject(stripComp, root, {
                "maxWidth": 420
            });
            verify(widget !== null);
            widget.width = widget.implicitWidth;
            widget.height = widget.implicitHeight;
            waitForRendering(widget);

            const activations = [];
            widget.activated.connect(() => activations.push(widget.requestedAction + ":" + widget.requestedAppId + ":" + (widget.requestAnchor !== null)));

            const oneBtn = findClickable(widget, "One");
            const twoBtn = findClickable(widget, "Two");
            const threeBtn = findClickable(widget, "Three");
            verify(oneBtn !== null && twoBtn !== null && threeBtn !== null);

            mouseClick(oneBtn);
            mouseClick(twoBtn);
            mouseClick(threeBtn);

            compare(fakeApps.calls, ["focusApp:org.example.one", "launch:org.example.two"]);
            compare(activations, ["windows:org.example.three:true"]);
        }

        function test_dock_host_interaction_escape_and_rest_input_region() {
            const dock = createTemporaryObject(dockComp, root);
            verify(dock !== null);
            waitForRendering(dock);

            compare(dock.openAppId, "");
            compare(dock.keyboardFocus, PanelWindow.None);
            verify(dock.inputRegion.length === 1);
            verify(dock.inputRegion[0].width < dock.width, "rest inputRegion leaves click-through margins beside the dock pill");

            const twoBtn = findClickable(dock, "Two");
            verify(twoBtn !== null);
            mouseClick(twoBtn);
            compare(fakeApps.calls, ["launch:org.example.two"]);

            const threeBtn = findClickable(dock, "Three");
            verify(threeBtn !== null);
            mouseClick(threeBtn);
            compare(dock.openAppId, "org.example.three");
            compare(dock._openIndex, 2);
            verify(dock._panelOpen);
            compare(dock.keyboardFocus, PanelWindow.Exclusive);
            compare(dock.inputRegion[0].width, dock.width);

            dock.forceActiveFocus();
            keyClick(Qt.Key_Escape);
            compare(dock.openAppId, "");
            verify(!dock._panelOpen);

            // Unknown id normalizes empty appById() map to null.
            dock.openAppId = "org.example.missing";
            compare(dock._openApp, null);
            dock.closePanel();
        }

        function test_focused_app_resolves_desktop_icon_and_fallback_from_apps_model() {
            const focused = createTemporaryObject(focusedAppComp, root, {
                "activeWindow": {
                    "appId": "org.example.one"
                }
            });
            verify(focused !== null);
            waitForRendering(focused);

            compare(focused.appName, "One");
            compare(focused._iconName, "terminal");
            const themeIcon = findChild(focused, "focusedAppThemeIcon");
            const fallbackIcon = findChild(focused, "focusedAppFallbackIcon");
            verify(themeIcon !== null && fallbackIcon !== null);
            compare(themeIcon.isMask, false, "FocusedApp renders theme icons in full color");
            compare(themeIcon.fallback, "", "FocusedApp delegates unresolved icon fallback to Design.Icon");
            // Entry "org.example.one" has empty desktopIcon, so rawAppId is passed and falls back if unresolved.
            compare(themeIcon.source, "org.example.one");
            tryCompare(themeIcon, "opacity", 0, 1000, "synthetic appId does not resolve in icon theme");
            verify(fallbackIcon.visible, "unresolved theme icon shows Design.Icon fallback");

            // When appsModel provides an explicit desktopIcon, FocusedApp uses it directly.
            const origItems = fakeApps.items;
            const updated = origItems.slice();
            updated[0] = Object.assign({}, updated[0], {
                "desktopIcon": "custom-app-icon"
            });
            fakeApps.items = updated;
            try {
                compare(focused._desktopIcon, "custom-app-icon");
                compare(themeIcon.source, "custom-app-icon");
            } finally {
                fakeApps.items = origItems;
            }
        }
    }
}
