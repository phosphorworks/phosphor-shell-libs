// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtCore
import QtQuick
import QtTest
import Phosphor.Notifications
import "../../../tests/qml/FocusChecks.js" as FocusChecks

TestCase {
    id: testCase

    name: "NotificationRules"
    when: windowShown
    width: 480
    height: 760
    visible: true

    Component {
        id: rulesModelComp

        NotificationRulesModel {}
    }

    Component {
        id: panelComp

        NotificationRulesPanel {
            width: 344
        }
    }

    Component {
        id: centerComp

        NotificationCenter {
            width: 444
            height: 680
        }
    }

    Component {
        id: spyComp

        SignalSpy {}
    }

    function test_empty_state_and_add_recent_and_custom_apps() {
        const model = createTemporaryObject(rulesModelComp, testCase);
        const panel = createTemporaryObject(panelComp, testCase, {
            "rulesModel": model,
            "recentApps": [
                {
                    "app": "Firefox",
                    "appId": "firefox",
                    "icon": "globe",
                    "tone": "blue"
                },
                {
                    "app": "Music",
                    "appId": "org.gnome.Music",
                    "icon": "music",
                    "tone": "purple"
                }
            ]
        });

        verify(findChild(panel, "rulesEmptyState").visible, "empty state shown when no rules exist");
        compare(panel.mode, "list");

        // Open Add rule view from empty state button.
        const emptyAdd = findChild(panel, "emptyAddRuleButton");
        emptyAdd.clicked();
        compare(panel.mode, "add");
        verify(findChild(panel, "rulesAddView").visible);

        // Click first recent app (Firefox).
        const recentRepeater = findChild(panel, "recentAppsRepeater");
        compare(recentRepeater.count, 2);
        recentRepeater.itemAt(0).clicked();

        compare(panel.mode, "list", "returns to list view after adding recent app");
        compare(model.count, 1);
        compare(panel.editing, "firefox", "newly added rule opens inline editor");
        verify(!findChild(panel, "rulesEmptyState").visible);

        // Add custom desktop ID.
        const headerAdd = findChild(panel, "addRuleButton");
        verify(headerAdd.visible);
        headerAdd.clicked();
        compare(panel.mode, "add");
        compare(recentRepeater.count, 1, "Firefox is no longer in recent apps");

        panel.addQuery = "org.mozilla.Thunderbird";
        verify(findChild(panel, "customRuleCard").visible);
        findChild(panel, "addCustomRuleButton").clicked();

        compare(panel.mode, "list");
        compare(model.count, 2);
        verify(model.hasRule("org.mozilla.Thunderbird"));
        compare(panel.editing, "org.mozilla.Thunderbird");
    }

    function test_new_apps_leave_the_focus() {
        const app = name => ({
                    "app": name,
                    "appId": name
                });
        const panel = createTemporaryObject(panelComp, testCase, {
            "rules": ["Chat", "Mail"].map(app),
            "recentApps": ["Editor", "Files"].map(app)
        });
        const rules = findChild(panel, "rulesRepeater");
        // The first control of a card that takes the focus.
        const button = card => FocusChecks.itemsUnder(card, node => node.visible && node.enabled && typeof node.clicked === "function")[0];
        const card = button(rules.itemAt(1));
        card.forceActiveFocus(Qt.TabFocusReason);
        verify(card.activeFocus);
        panel.rules = ["Calls", "Chat", "Mail"].map(app);
        compare(rules.count, 3);
        verify(card.activeFocus, "a new rule");

        panel.mode = "add";
        verify(testCase.Window.window.activeFocusItem.visible, "no hidden card takes the next key");
        const recent = findChild(panel, "recentAppsRepeater");
        const row = recent.itemAt(1);
        row.forceActiveFocus(Qt.TabFocusReason);
        verify(row.activeFocus);
        panel.recentApps = ["Editor", "Files", "Web"].map(app);
        compare(recent.count, 3);
        verify(row.activeFocus, "a new app");
        panel.recentApps = ["Editor", "Web"].map(app);
        verify(recent.itemAt(1).activeFocus, "an app that goes away");

        // The view of the apps closes, and no hidden row can take the next key.
        recent.itemAt(1).clicked();
        compare(panel.mode, "list");
        compare(panel.rules.length, 4);
        verify(panel.activeFocus);
        verify(testCase.Window.window.activeFocusItem.visible);
    }

    // Another writer changes the file while the panel shows the old values. A
    // change in the panel keeps the value that it does not name.
    function test_change_keeps_the_edited_file() {
        // The tests of each build have a folder of their own for it.
        const folder = StandardPaths.writableLocation(StandardPaths.GenericConfigLocation).toString().replace("file://", "");
        const path = folder + "/tst_notificationrules-edited.json";
        const editor = createTemporaryObject(rulesModelComp, testCase, {
            "stateFilePath": path
        });
        editor.clear();
        verify(editor.addRule("chat", "Chat"));
        const model = createTemporaryObject(rulesModelComp, testCase, {
            "stateFilePath": path
        });
        const panel = createTemporaryObject(panelComp, testCase, {
            "rulesModel": model
        });
        const spy = createTemporaryObject(spyComp, testCase, {
            "target": panel,
            "signalName": "ruleChanged"
        });
        const repeater = findChild(panel, "rulesRepeater");
        compare(repeater.count, 1);

        verify(editor.setTimeout("chat", 5000));
        const popupSwitch = findChild(repeater.itemAt(0), "rulePopupSwitch");
        popupSwitch.toggle();
        popupSwitch.toggled();
        compare(model.ruleFor("chat").suppress, true);
        compare(model.ruleFor("chat").timeout, 5000);
        compare(spy.count, 1);
        compare(spy.signalArguments[0][2], 5000);

        verify(editor.setSuppress("chat", false));
        findChild(repeater.itemAt(0), "ruleRowButton").clicked();
        const loader = findChild(repeater.itemAt(0), "ruleEditorLoader");
        tryVerify(() => loader.item !== null);
        findChild(loader.item, "ruleDurationSegmented").picked(10000);
        compare(model.ruleFor("chat").suppress, false);
        compare(model.ruleFor("chat").timeout, 10000);
        verify(editor.removeRule("chat"));
    }

    function test_quick_switch_inline_editor_and_remove() {
        const model = createTemporaryObject(rulesModelComp, testCase);
        model.addRule("discord", "Discord", false, -1, "chat");

        const panel = createTemporaryObject(panelComp, testCase, {
            "rulesModel": model
        });

        const repeater = findChild(panel, "rulesRepeater");
        compare(repeater.count, 1);
        const card = repeater.itemAt(0);
        const summary = findChild(card, "ruleSummaryText");
        compare(summary.text, "Default");

        // Toggle quick popup switch -> Silent (suppress: true).
        const popupSwitch = findChild(card, "rulePopupSwitch");
        verify(popupSwitch.checked);
        popupSwitch.toggle();
        popupSwitch.toggled();
        verify(!popupSwitch.checked);
        compare(model.ruleFor("discord").suppress, true);
        compare(summary.text, "Silent · History only");

        // Open inline editor.
        findChild(card, "ruleRowButton").clicked();
        compare(panel.editing, "discord");
        const loader = findChild(card, "ruleEditorLoader");
        tryVerify(() => loader.item !== null);

        // Duration section is disabled while silent.
        const durationSection = findChild(loader.item, "ruleDurationSection");
        verify(!durationSection.enabled);

        // Switch Delivery back to Show popup. The quick switch stays in sync too.
        const deliverySeg = findChild(loader.item, "ruleDeliverySegmented");
        deliverySeg.picked(false);
        compare(model.ruleFor("discord").suppress, false);
        verify(popupSwitch.checked, "popup switch stays synced after Delivery segmented change");
        verify(durationSection.enabled);

        // Pick 10 s duration.
        const durationSeg = findChild(loader.item, "ruleDurationSegmented");
        durationSeg.picked(10000);
        compare(model.ruleFor("discord").timeout, 10000);
        compare(summary.text, "Popup · 10 s");

        // Pick Stay (0).
        durationSeg.picked(0);
        compare(model.ruleFor("discord").timeout, 0);
        compare(summary.text, "Popup · Stay on screen");

        // Click Done closes inline editor.
        findChild(loader.item, "doneRuleButton").clicked();
        compare(panel.editing, "");

        // Re-open and remove rule.
        findChild(card, "ruleRowButton").clicked();
        tryVerify(() => loader.item !== null);
        findChild(loader.item, "removeRuleButton").clicked();
        compare(model.count, 0);
        compare(panel.editing, "");
        verify(findChild(panel, "rulesEmptyState").visible);
    }

    function test_canGoBack_false_embeds_cleanly() {
        const model = createTemporaryObject(rulesModelComp, testCase);
        const panel = createTemporaryObject(panelComp, testCase, {
            "rulesModel": model,
            "canGoBack": false
        });
        const header = findChild(panel, "rulesPanelHeader");
        compare(header.canGoBack, false);
    }

    function test_notification_center_switches_to_rules_and_resets_on_hide() {
        const model = createTemporaryObject(rulesModelComp, testCase);

        // Without rulesModel: header rules button is hidden.
        const noRulesCenter = createTemporaryObject(centerComp, testCase);
        verify(!findChild(noRulesCenter, "notificationRulesButton").visible);

        // With rulesModel: header button opens rules sub-view and Back returns to inbox.
        const center = createTemporaryObject(centerComp, testCase, {
            "rulesModel": model
        });
        const rulesBtn = findChild(center, "notificationRulesButton");
        verify(rulesBtn.visible);
        verify(!center.showingRules);
        verify(findChild(center, "notificationInboxView").visible);

        rulesBtn.clicked();
        verify(center.showingRules);
        verify(!findChild(center, "notificationInboxView").visible);
        const loader = findChild(center, "notificationRulesLoader");
        tryVerify(() => loader.item !== null);

        // Back signal returns to inbox.
        loader.item.back();
        verify(!center.showingRules);
        verify(findChild(center, "notificationInboxView").visible);

        // Hiding drawer resets showingRules so reopening always shows inbox.
        rulesBtn.clicked();
        verify(center.showingRules);
        center.visible = false;
        verify(!center.showingRules);
    }
}
