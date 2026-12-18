// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
import Phosphor.Notifications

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
        id: hostComp

        ToastHost {
            width: 480
            height: 480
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

    function test_quick_switch_inline_editor_and_remove() {
        const model = createTemporaryObject(rulesModelComp, testCase);
        model.addRule("discord", "Discord", false, -1, "chat", "purple");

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

    function test_toasthost_respects_rules_suppress_timeout_stay_and_default() {
        const model = createTemporaryObject(rulesModelComp, testCase);
        model.addRule("silent-app", "Silent App", true, -1);
        model.addRule("fast-app", "Fast App", false, 3000);
        model.addRule("stay-app", "Stay App", false, 0);
        model.addRule("default-app", "Default App", false, -1);

        const host = createTemporaryObject(hostComp, testCase, {
            "rules": model,
            "defaultTimeout": 5000
        });

        compare(host.show({
            "desktopEntry": "silent-app",
            "summary": "Blocked"
        }), -1, "suppressed app drops popup");
        compare(host.activeCount, 0);

        const fastId = host.show({
            "desktopEntry": "fast-app",
            "summary": "Fast"
        });
        verify(fastId > 0);
        compare(host.activeCount, 1);

        const stayId = host.show({
            "desktopEntry": "stay-app",
            "summary": "Stay"
        });
        verify(stayId > 0);

        const defaultId = host.show({
            "desktopEntry": "default-app",
            "summary": "Default"
        });
        verify(defaultId > 0);
        compare(host.activeCount, 3);

        const stack = findChild(host, "arrivalStack");
        verify(stack !== null);
        const byId = {};
        for (let i = 0; i < stack.model.count; ++i) {
            const row = stack.model.get(i);
            byId[row.toastId] = row.payload.timeout;
        }
        compare(byId[fastId], 3000, "custom timeout overrides defaultTimeout");
        compare(byId[stayId], 0, "stay rule sets sticky 0 timeout");
        compare(byId[defaultId], 5000, "default (-1) rule preserves defaultTimeout");

        // Non-numeric timeout (null) must not coerce to 0 (Stay).
        const nullTimeoutHost = createTemporaryObject(hostComp, testCase, {
            "defaultTimeout": 5000,
            "rules": {
                "evaluate": function () {
                    return {
                        "suppress": false,
                        "timeout": null
                    };
                }
            }
        });
        const nullId = nullTimeoutHost.show({
            "summary": "Null timeout"
        });
        verify(nullId > 0);
        const nullStack = findChild(nullTimeoutHost, "arrivalStack");
        compare(nullStack.model.get(0).payload.timeout, 5000, "null timeout preserves defaultTimeout");
    }
}
