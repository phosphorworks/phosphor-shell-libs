// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// The Launcher surface's keyboard contract, against a fake model.
//
// Everything the user does happens from the search field: Up/Down move
// the selection, Return and Alt+Return activate, Tab cycles the provider
// filter, Escape dismisses. These pin that each key reaches the model the
// way the header promises, and that a refused activation keeps the
// surface open (no `activated`). Rendering is not asserted.
//
// The fake is a ListModel (so the ListView can bind it) carrying the
// LauncherModel properties and invokables on top; the surface reads
// nothing beyond that contract.

import QtQuick
import QtQuick.Templates as T
import QtTest
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Launcher
import "../../../tests/qml/FocusChecks.js" as FocusChecks
import "../../../tests/qml/TextMenuChecks.js" as TextMenuChecks

TestCase {
    id: testCase

    name: "PhosphorLauncherKeys"
    when: windowShown
    visible: true
    width: 700
    height: 600

    Component {
        id: fakeResults

        ListModel {
            id: fake

            property string query: ""
            property string providerFilter: ""
            property var providers: [
                {
                    "id": "apps",
                    "name": "Apps",
                    "iconName": "applications-all",
                    "count": 2
                }
            ]
            // Recorded calls.
            property var activations: []
            property var cycles: []
            property bool acceptActivation: true

            // Mirrors the real model. The surface asks this before a
            // destructive alternate action, so that it can decide whether to
            // stay open without reading an index the action just invalidated.
            property bool repeatableAlternate: false

            function alternateIsRepeatable(row: int): bool {
                return fake.repeatableAlternate;
            }

            function activate(row: int, alternate: bool): bool {
                activations.push({
                    "row": row,
                    "alternate": alternate
                });
                activationsChanged();
                return acceptActivation;
            }

            function cycleProviderFilter(direction: int): void {
                cycles.push(direction);
                cyclesChanged();
            }

            ListElement {
                title: "Firefox"
                subtitle: "Web Browser"
                iconName: "firefox"
                providerId: "apps"
                providerName: "Apps"
                providerIcon: "applications-all"
                resultId: "firefox"
                primaryActionLabel: "Open"
                alternateActionLabel: ""
                hasAlternateAction: false
                score: 100
            }

            ListElement {
                title: "sh -c true"
                subtitle: "Run as a shell command"
                iconName: "utilities-terminal"
                providerId: "command"
                providerName: "Run Command"
                providerIcon: "utilities-terminal"
                resultId: "run"
                primaryActionLabel: "Run"
                alternateActionLabel: "Run in terminal"
                hasAlternateAction: true
                score: 1
            }
        }
    }

    Component {
        id: launcherComp

        Launcher {}
    }

    // The drawer of the bar has this area below the launcher. It takes each press that the launcher leaves.
    Component {
        id: drawerComp

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }
    }

    function makeLauncher() {
        createTemporaryObject(drawerComp, testCase);
        const results = createTemporaryObject(fakeResults, testCase);
        const launcher = createTemporaryObject(launcherComp, testCase, {
            "results": results,
            "width": 640
        });
        verify(launcher, "Launcher instantiates");
        launcher.reset();
        waitForRendering(launcher);
        return {
            "launcher": launcher,
            "results": results
        };
    }

    function test_reset_clears_and_focuses() {
        const t = makeLauncher();
        // Type it, so the FIELD holds the stale text too. Setting only the
        // model's query left the field empty, which is why a reset that
        // cleared the model and not the field passed this case: the next
        // keystroke then re-sent the stale prefix.
        keyClick(Qt.Key_S);
        keyClick(Qt.Key_T);
        compare(t.launcher.queryText, "st", "the field holds what was typed");
        t.results.providerFilter = "apps";

        t.launcher.reset();
        compare(t.launcher.queryText, "", "reset clears the field, not just the model");
        compare(t.results.query, "", "reset clears the query");
        compare(t.results.providerFilter, "", "reset clears the filter");
        // Typed, not inspected. reset() promises the SEARCH FIELD has the
        // keyboard, and asserting the surface root's focus passed even when
        // the field itself was left dead. A keystroke reaching the query is
        // the only proof that matters.
        keyClick(Qt.Key_G);
        compare(t.launcher.queryText, "g", "the field takes the next keystroke");
    }

    function test_typing_pushes_the_query() {
        const t = makeLauncher();
        keyClick(Qt.Key_F);
        keyClick(Qt.Key_I);
        compare(t.results.query, "fi", "each keystroke updates the model's query");
    }

    function test_return_activates_the_selection_and_emits_activated() {
        const t = makeLauncher();
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        keyClick(Qt.Key_Return);
        compare(t.results.activations.length, 1, "one activation");
        compare(t.results.activations[0].row, 0, "the top row");
        compare(t.results.activations[0].alternate, false, "primary action");
        compare(activated.count, 1, "activated emitted for the host to close");
    }

    function test_down_then_alt_return_takes_the_alternate() {
        const t = makeLauncher();
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return, Qt.AltModifier);
        compare(t.results.activations.length, 1);
        compare(t.results.activations[0].row, 1, "moved to the second row");
        compare(t.results.activations[0].alternate, true, "Alt+Return is the alternate");
    }

    // The clipboard's remove is repeatable: pruning history is something a
    // user does several times in a row, and closing after the first meant
    // reopening and retyping to remove the second.
    function test_a_repeatable_alternate_action_leaves_the_surface_open() {
        const t = makeLauncher();
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        t.results.repeatableAlternate = true;

        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return, Qt.AltModifier);
        compare(t.results.activations.length, 1, "the action still happened");
        compare(activated.count, 0, "but the surface stays open for the next one");

        // The PRIMARY action always finishes the interaction, repeatable
        // alternate or not.
        keyClick(Qt.Key_Return);
        compare(activated.count, 1, "the primary action still closes");
    }

    function test_up_never_goes_above_the_first_row() {
        const t = makeLauncher();
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Return);
        compare(t.results.activations[0].row, 0, "clamped at the top");
        // And Down clamps at the bottom.
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(t.results.activations[1].row, 1, "clamped at the last row");
    }

    function test_refused_activation_keeps_the_surface_open() {
        const t = makeLauncher();
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        t.results.acceptActivation = false;
        keyClick(Qt.Key_Return);
        compare(t.results.activations.length, 1, "the model was asked");
        compare(activated.count, 0, "but a refusal does not close the surface");
    }

    function test_tab_and_backtab_cycle_the_filter() {
        const t = makeLauncher();
        keyClick(Qt.Key_Tab);
        keyClick(Qt.Key_Backtab);
        compare(t.results.cycles, [1, -1], "Tab forward, Shift+Tab back");
    }

    // The pointer paths, which the keyboard cases above never reach. Both
    // move state the keyboard also moves, so a regression in either is
    // invisible to a suite that only types.
    function test_clicking_a_row_selects_and_activates_it() {
        const t = makeLauncher();
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        const list = findChild(t.launcher, "resultList");
        verify(list, "the result list is reachable");
        const second = list.itemAtIndex(1);
        verify(second, "the second row exists");

        mouseClick(second);
        compare(t.results.activations.length, 1, "the click activated");
        compare(t.results.activations[0].row, 1, "the row that was clicked, not the selected one");
        compare(t.results.activations[0].alternate, false, "a click is the primary action");
        compare(activated.count, 1, "and the host is told to close");
    }

    function test_clicking_a_provider_pill_filters() {
        const t = makeLauncher();
        const pills = findChild(t.launcher, "providerPills");
        verify(pills, "the pill strip is reachable");
        // The first pill is All, the second is the one provider the fake
        // reports.
        const providerPill = pills.children[1];
        verify(providerPill, "a provider pill exists");

        mouseClick(providerPill);
        compare(t.results.providerFilter, "apps", "the pill set the filter");

        mouseClick(pills.children[0]);
        compare(t.results.providerFilter, "", "All clears it again");

        t.results.providerFilter = "clipboard";
        compare(pills.current, null, "a filter with no pill marks none");
    }

    function test_theSearchAndTheFiltersShowThePointer() {
        const t = makeLauncher();
        const search = findChild(t.launcher, "launcherSearch");
        mouseMove(testCase, testCase.width - 1, testCase.height - 1);
        tryVerify(() => Qt.colorEqual(search.color, Design.Theme.field));
        mouseMove(search, search.width / 2, search.height / 2);
        tryVerify(() => Qt.colorEqual(search.color, Design.Theme.track));
        const pills = findChild(t.launcher, "providerPills");
        // The first one is selected, and it has the accent already.
        for (const [index, shown] of [[0, false], [1, true]]) {
            const pill = pills.children[index];
            pill.hoverEnabled = true;
            mouseMove(pill, pill.width / 2, pill.height / 2);
            tryCompare(pill, "hovered", true);
            compare(findChild(pill, "providerHover").shown, shown);
        }
        tryVerify(() => Qt.colorEqual(search.color, Design.Theme.field));
    }

    function test_theEmojiShowThePointer() {
        const t = makeLauncher();
        t.launcher.emojiProvider = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.filter("emoji");
        waitForRendering(t.launcher);
        const tab = findChild(t.launcher, "emojiCategoryBar").children[2];
        const cover = findChild(tab, "emojiCategoryHover");
        tab.hoverEnabled = true;
        mouseMove(tab, tab.width / 2, tab.height / 2);
        tryCompare(tab, "hovered", true);
        verify(cover.shown);
        mouseClick(tab);
        verify(tab.hovered);
        verify(!cover.shown, "the selected category has its own look");
    }

    // The first press of Escape does one step, and the user still holds the key. Only a new press closes the launcher.
    function test_aHeldEscapeDoesOneStep_data() {
        return [
            {
                "tag": "the menu of an app"
            },
            {
                "tag": "the search for an emoji"
            }
        ];
    }
    function test_aHeldEscapeDoesOneStep(data) {
        const t = makeLauncher();
        const field = findChild(t.launcher, "launcherSearchField");
        const menu = findChild(t.launcher, "launcherAppMenu");
        const isMenu = data.tag === "the menu of an app";
        let dismissed = 0;
        t.launcher.dismissed.connect(() => ++dismissed);
        if (isMenu) {
            menu.open(20, 20, [
                {
                    "id": "pin",
                    "label": "Pin"
                }
            ]);
            tryVerify(() => menu.shown && !field.activeFocus);
        } else {
            t.launcher.emojiProvider = createTemporaryObject(fakeEmojiProvider, testCase);
            t.launcher.filter("emoji");
            keyClick("a");
            compare(field.text, "a");
        }
        heldKey.press(t.launcher, Qt.Key_Escape);
        tryVerify(() => isMenu ? field.activeFocus : field.text === "");
        for (let i = 0; i < 4; ++i)
            heldKey.repeat(t.launcher, Qt.Key_Escape);
        heldKey.release(t.launcher, Qt.Key_Escape);
        compare(dismissed, 0);
        keyClick(Qt.Key_Escape);
        compare(dismissed, 1);
    }

    // Tab shows the focus ring outside the pill. A click shows none.
    function test_aProviderPillShowsKeyboardFocus() {
        const t = makeLauncher();
        const pill = findChild(t.launcher, "providerPills").children[1];
        const ring = findChild(pill, "provider-focus-ring");
        verify(ring !== null, "the pill has a focus ring");
        mouseClick(pill);
        verify(!ring.visible, "no ring after a click");
        pill.forceActiveFocus(Qt.TabFocusReason);
        verify(ring.visible, "Tab shows the ring");
        verify(ring.x < 0, "the ring is outside the pill");
    }

    function test_the_clear_button_removes_the_text() {
        const t = makeLauncher();
        const clear = findChild(t.launcher, "launcherClear");
        verify(!clear.visible, "an empty field has no button");
        keyClick(Qt.Key_F);
        compare(t.launcher.queryText, "f");
        verify(clear.visible);
        mouseClick(clear);
        compare(t.launcher.queryText, "");
        keyClick(Qt.Key_G);
        compare(t.launcher.queryText, "g", "the field keeps the focus");
    }

    // The menu of the search opens and closes, and the launcher stays.
    function test_theMenuOfTheSearch() {
        const t = makeLauncher();
        const field = findChild(t.launcher, "launcherSearchField");
        const spies = ["dismissed", "activated"].map(signal => createTemporaryObject(spyComp, testCase, {
                "target": t.launcher,
                "signalName": signal
            }));
        const stays = () => t.launcher.visible && spies.every(spy => spy.count === 0) && t.results.activations.length === 0;
        for (const key of [Qt.Key_F, Qt.Key_I, Qt.Key_R])
            keyClick(key);
        compare(t.results.query, "fir");
        field.selectAll();
        const overlay = field.T.Overlay.overlay;
        const openMenu = () => {
            mouseClick(field, 60, field.height / 2, Qt.RightButton);
            tryVerify(() => TextMenuChecks.entries(overlay)["Select all"] !== undefined);
            compare(TextMenuChecks.popups(overlay), 1);
            verify(stays());
        };
        openMenu();
        // Escape closes only the menu.
        keyClick(Qt.Key_Escape);
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        verify(stays());
        compare(t.results.query, "fir");
        tryCompare(field, "activeFocus", true);

        // The keys go to the menu, and not to the results.
        openMenu();
        const list = findChild(t.launcher, "resultList");
        const row = list.currentIndex;
        const filter = t.results.providerFilter;
        for (const key of [Qt.Key_Return, Qt.Key_Tab, Qt.Key_Down])
            keyClick(key);
        verify(stays());
        compare(list.currentIndex, row);
        compare(t.results.providerFilter, filter);
        compare(t.results.query, "fir");
        keyClick(Qt.Key_Escape);
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        verify(stays());

        // A click beside the menu closes it.
        openMenu();
        mouseClick(field, 5, field.height / 2);
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        verify(stays());
        tryCompare(field, "activeFocus", true);

        field.selectAll();
        openMenu();
        mouseClick(TextMenuChecks.entries(overlay)["Cut"]);
        tryCompare(t.results, "query", "");
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        verify(stays());
        // The next letter goes to the search again.
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_X);
        compare(t.results.query, "x");
        // Without a menu, Escape closes the launcher.
        keyClick(Qt.Key_Escape);
        compare(spies[0].count, 1);
    }

    // The host opens the launcher again, or hides it, while the menu of the search is open.
    function test_theMenuOfTheSearchGoesWithTheLauncher() {
        const t = makeLauncher();
        const dismissed = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "dismissed"
        });
        const field = findChild(t.launcher, "launcherSearchField");
        const overlay = field.T.Overlay.overlay;
        const openMenu = () => {
            mouseClick(field, 60, field.height / 2, Qt.RightButton);
            tryVerify(() => TextMenuChecks.popups(overlay) === 1);
        };
        openMenu();
        t.launcher.reset();
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        keyClick(Qt.Key_X);
        compare(t.launcher.queryText, "x");
        keyClick(Qt.Key_Escape);
        compare(dismissed.count, 1);

        openMenu();
        t.launcher.visible = false;
        tryVerify(() => TextMenuChecks.popups(overlay) === 0);
        t.launcher.visible = true;
        t.launcher.forceActiveFocus();
        keyClick(Qt.Key_Y);
        compare(t.launcher.queryText, "xy");
    }

    // The menu takes the right button, and not a finger. A tap gives the search the focus, and a flick changes nothing.
    function test_aFingerOnTheSearch() {
        const t = makeLauncher();
        const field = findChild(t.launcher, "launcherSearchField");
        const spies = ["dismissed", "activated"].map(signal => createTemporaryObject(spyComp, testCase, {
                "target": t.launcher,
                "signalName": signal
            }));
        keyClick(Qt.Key_F);
        const finger = touchEvent(field);
        const y = field.height / 2;
        field.focus = false;
        verify(!field.activeFocus);
        finger.press(0, field, 60, y).commit();
        finger.release(0, field, 60, y).commit();
        tryCompare(field, "activeFocus", true);

        finger.press(0, field, 60, y).commit();
        for (let i = 1; i <= 8; ++i) {
            finger.move(0, field, 60, y + 10 * i).commit();
            wait(16);
        }
        finger.release(0, field, 60, y + 80).commit();
        compare(TextMenuChecks.popups(field.T.Overlay.overlay), 0);
        verify(field.activeFocus);
        verify(t.launcher.visible && spies.every(spy => spy.count === 0));
        keyClick(Qt.Key_I);
        compare(t.results.query, "fi");
    }

    // The launcher closes a moment after the copy of an emoji, but not under an open menu.
    function test_theMenuOfTheSearchAfterACopy() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.emojiProvider = emoji;
        // The wait does not end while the test opens the menu.
        t.launcher.emojiCopyCloseDelay = 60000;
        t.results.onQueryChanged.connect(() => emoji.updateSearch(t.results.query));
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        for (const key of [Qt.Key_Colon, Qt.Key_F, Qt.Key_I, Qt.Key_R, Qt.Key_E])
            keyClick(key);
        keyClick(Qt.Key_Return);
        compare(emoji.copiedIds, [":fire:"]);
        const field = findChild(t.launcher, "launcherSearchField");
        mouseClick(field, 60, field.height / 2, Qt.RightButton);
        tryVerify(() => TextMenuChecks.popups(field.T.Overlay.overlay) === 1);
        // A shorter time starts a timer that runs again, and not one that the menu stopped.
        t.launcher.emojiCopyCloseDelay = 1;
        wait(100);
        compare(activated.count, 0);
        compare(TextMenuChecks.popups(field.T.Overlay.overlay), 1);
    }

    function test_escape_dismisses() {
        const t = makeLauncher();
        const dismissed = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "dismissed"
        });
        keyClick(Qt.Key_Escape);
        compare(dismissed.count, 1, "Escape emits dismissed");
    }

    Component {
        id: fakeCatalog
        QtObject {
            property var pinnedApplications: [
                {
                    id: "kate",
                    name: "Kate",
                    iconName: "org.kde.kate"
                }
            ]
            property string launched: ""
            function launchPinned(id) {
                launched = id;
                return true;
            }
            function isPinned(id) {
                return id === "kate";
            }
            function togglePinned(id) {
            }
        }
    }
    Component {
        id: fakeWorkspace
        QtObject {
            property var windows: [
                {
                    windowId: "kate|one",
                    title: "Shell.qml",
                    appId: "org.kde.kate"
                },
                {
                    windowId: "dolphin|two",
                    title: "Files",
                    appId: "org.kde.dolphin"
                }
            ]
            property string activated: ""
            function activateNavigationWindow(id) {
                activated = id;
            }
        }
    }
    function test_wide_layout_uses_workspace_ids_and_pins() {
        const catalog = createTemporaryObject(fakeCatalog, testCase);
        const map = createTemporaryObject(fakeWorkspace, testCase);
        const t = makeLauncher();
        t.launcher.wide = true;
        t.launcher.catalog = catalog;
        t.launcher.map = map;
        tryCompare(t.launcher, "stageHome", true);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(map.activated, "dolphin|two");
        keyClick(Qt.Key_Left);
        keyClick(Qt.Key_Return);
        compare(catalog.launched, "kate");
        keyClick(Qt.Key_Tab);
        compare(t.results.providerFilter, "apps");
        compare(t.launcher.stageHome, false);
    }

    // The filters of the design. The user finds an action by its name.
    function test_the_filters_are_the_ones_of_the_design() {
        const t = makeLauncher();
        t.launcher.catalog = createTemporaryObject(fakeCatalog, testCase);
        const pills = findChild(t.launcher, "providerPills");
        const names = () => Array.from(pills.children).filter(pill => pill.text !== undefined && pill.visible).map(pill => pill.text);
        tryVerify(() => names().join() === "All,Apps,Windows", 5000, "the filters are " + names());
        for (const filter of ["apps", "windows", ""]) {
            t.launcher.cycleFilter(1);
            compare(t.results.providerFilter, filter);
        }
    }

    function test_the_home_page_does_not_lay_out_twice() {
        failOnWarning(/recursive rearrange/);
        const catalog = createTemporaryObject(fakeCatalog, testCase);
        const map = createTemporaryObject(fakeWorkspace, testCase);
        const t = makeLauncher();
        t.launcher.wide = true;
        t.launcher.catalog = catalog;
        t.launcher.map = map;
        tryCompare(t.launcher, "stageHome", true);
        for (const width of [640, 900, 520]) {
            t.launcher.width = width;
            waitForRendering(t.launcher);
        }
    }

    function test_a_row_is_one_line_with_its_kind() {
        const t = makeLauncher();
        const row = findChild(t.launcher, "resultList").itemAtIndex(0);
        verify(row);
        compare(findChild(row, "resultTitle").text, row.title);
        verify(findChild(row, "resultKey").visible, "the current row shows its key");
        verify(!findChild(findChild(t.launcher, "resultList").itemAtIndex(1), "resultKey").visible);
        compare(row.kind, row.providerId === "apps" ? "" : row.providerName);
        row.providerId = "windows";
        compare(findChild(row, "resultKind").text, "Window");
        row.providerId = "shell-actions";
        compare(findChild(row, "resultKind").text, "Action");
        verify(row.height < 50, "the height is " + row.height);
    }

    function test_no_match_shows_one_dim_icon() {
        const t = makeLauncher();
        const mark = findChild(t.launcher, "launcherNoMatch");
        verify(!mark.visible);
        const full = t.launcher.implicitHeight;
        t.results.clear();
        verify(!mark.visible);
        keyClick(Qt.Key_Z);
        verify(mark.visible);
        verify(t.launcher.implicitHeight <= full);
    }

    Component {
        id: fakeEmojiProvider

        QtObject {
            id: ep

            property int tone: 0
            property var copiedIds: []
            readonly property list<string> toneMods: ["", "\uD83C\uDFFB", "\uD83C\uDFFC", "\uD83C\uDFFD", "\uD83C\uDFFE", "\uD83C\uDFFF"]
            readonly property var categories: [
                {
                    "id": "recent",
                    "glyph": "🕒",
                    "name": "Recent"
                },
                {
                    "id": "smileys",
                    "glyph": "😊",
                    "name": "Smileys"
                },
                {
                    "id": "people",
                    "glyph": "👋",
                    "name": "People"
                },
                {
                    "id": "nature",
                    "glyph": "🌿",
                    "name": "Nature"
                }
            ]
            readonly property var rawCatalog: [
                {
                    "id": ":blush:",
                    "baseGlyph": "😊",
                    "name": "Smiling face with smiling eyes",
                    "shortcode": ":blush:",
                    "keywords": "smile happy warm",
                    "displayKeywords": "smile · happy · warm",
                    "category": "smileys",
                    "supportsSkinTone": false
                },
                {
                    "id": ":fire:",
                    "baseGlyph": "🔥",
                    "name": "Fire",
                    "shortcode": ":fire:",
                    "keywords": "flame hot burn",
                    "displayKeywords": "flame · hot · burn",
                    "category": "nature",
                    "supportsSkinTone": false
                },
                {
                    "id": ":wave:",
                    "baseGlyph": "👋",
                    "name": "Waving hand",
                    "shortcode": ":wave:",
                    "keywords": "hello hand wave",
                    "displayKeywords": "hello · hand · wave",
                    "category": "people",
                    "supportsSkinTone": true
                },
                {
                    "id": ":thumbsup:",
                    "baseGlyph": "👍",
                    "name": "Thumbs up",
                    "shortcode": ":thumbsup:",
                    "keywords": "approve yes ok",
                    "displayKeywords": "approve · yes · ok",
                    "category": "people",
                    "supportsSkinTone": true
                }
            ]
            property var recentItems: [withTone(rawCatalog[1])]
            property var searchItems: []

            function withTone(entry) {
                return {
                    "id": entry.id,
                    "glyph": entry.supportsSkinTone && tone > 0 ? entry.baseGlyph + toneMods[tone] : entry.baseGlyph,
                    "baseGlyph": entry.baseGlyph,
                    "name": entry.name,
                    "shortcode": entry.shortcode,
                    "keywords": entry.keywords,
                    "displayKeywords": entry.displayKeywords,
                    "category": entry.category,
                    "supportsSkinTone": entry.supportsSkinTone
                };
            }

            function itemsForCategory(categoryId) {
                return rawCatalog.filter(e => e.category === categoryId).map(e => withTone(e));
            }

            function glyphWithTone(emojiId, toneIndex) {
                const found = rawCatalog.find(e => e.id === emojiId);
                if (!found)
                    return "";
                if (!found.supportsSkinTone || toneIndex <= 0 || toneIndex >= toneMods.length)
                    return found.baseGlyph;
                return found.baseGlyph + toneMods[toneIndex];
            }

            function cycleTone() {
                tone = (tone + 1) % 6;
            }

            function copyEmoji(emojiId) {
                const found = rawCatalog.find(e => e.id === emojiId);
                if (!found)
                    return false;
                copiedIds.push(emojiId);
                copiedIdsChanged();
                const updated = [withTone(found)].concat(recentItems.filter(e => e.id !== emojiId));
                recentItems = updated;
                return true;
            }

            function updateSearch(rawQuery) {
                const trimmed = rawQuery.trim().toLowerCase();
                const term = trimmed.startsWith(":") ? trimmed.replace(/^:+/, "").trim() : trimmed;
                if (term === "") {
                    searchItems = [];
                    return;
                }
                searchItems = rawCatalog.filter(e => e.name.toLowerCase().includes(term) || e.shortcode.toLowerCase().includes(term) || e.keywords.toLowerCase().includes(term)).map(e => withTone(e));
            }
        }
    }

    function test_emoji_colon_prefix_search_and_copy_feedback() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.emojiProvider = emoji;
        t.launcher.emojiCopyCloseDelay = 0;
        t.results.onQueryChanged.connect(() => emoji.updateSearch(t.results.query));

        const copiedSpy = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "emojiCopied"
        });
        const dismissedSpy = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "dismissed"
        });

        // Typing ':' switches into emoji browse mode with categories visible.
        keyClick(Qt.Key_Colon);
        compare(t.launcher.emojiMode, true, "colon enters emoji mode");
        const grid = findChild(t.launcher, "emojiGrid");
        verify(grid && grid.visible, "emoji grid is visible");
        const catBar = findChild(t.launcher, "emojiCategoryBar");
        verify(catBar && catBar.visible, "category strip visible on bare colon");

        // Typing 'fire' switches to search mode and hides categories.
        keyClick(Qt.Key_F);
        keyClick(Qt.Key_I);
        keyClick(Qt.Key_R);
        keyClick(Qt.Key_E);
        compare(catBar.visible, false, "category strip hides while searching");
        compare(grid.selectedEntry.id, ":fire:", "Fire is selected first");

        // Alt+T does nothing on non-tone emoji.
        keyClick(Qt.Key_T, Qt.AltModifier);
        compare(emoji.tone, 0, "tone stays default on non-tone emoji");

        // Return copies and shows Copied chip.
        keyClick(Qt.Key_Return);
        compare(emoji.copiedIds, [":fire:"], "Return copies selected emoji");
        compare(copiedSpy.count, 1, "emojiCopied emitted");
        const chip = findChild(t.launcher, "emojiCopiedChip");
        verify(chip && chip.visible, "Copied success chip appears");

        // Escape clears the non-empty query first, then dismisses on second press.
        keyClick(Qt.Key_Escape);
        compare(t.launcher.queryText, "", "first Escape clears query");
        compare(dismissedSpy.count, 0, "first Escape does not dismiss");
        keyClick(Qt.Key_Escape);
        compare(dismissedSpy.count, 1, "second Escape dismisses");
    }

    function test_emoji_tone_cycling_and_grid_navigation() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.emojiProvider = emoji;
        t.launcher.emojiCopyCloseDelay = 0;

        t.launcher.filter("emoji");
        compare(t.launcher.emojiMode, true, "Emoji filter activates emoji mode");

        const grid = findChild(t.launcher, "emojiGrid");
        verify(grid, "emoji grid exists");
        grid.selectCategory("people");
        compare(grid.selectedEntry.id, ":wave:", "Waving hand selected in People");
        compare(grid.selectedSupportsSkinTone, true, "Waving hand supports skin tones");

        // Right arrow moves to Thumbs up.
        keyClick(Qt.Key_Right);
        compare(grid.selectedEntry.id, ":thumbsup:", "Right arrow navigates grid");

        // Left arrow moves back to Waving hand.
        keyClick(Qt.Key_Left);
        compare(grid.selectedEntry.id, ":wave:", "Left arrow navigates back");

        // Alt+T cycles skin tone on tone-capable emoji.
        keyClick(Qt.Key_T, Qt.AltModifier);
        compare(emoji.tone, 1, "Alt+T advances tone to light");
        keyClick(Qt.Key_T, Qt.AltModifier);
        compare(emoji.tone, 2, "Alt+T advances tone to medium-light");

        // Clicking All exits emoji mode cleanly.
        t.launcher.filter("");
        compare(t.launcher.emojiMode, false, "All filter exits emoji mode");
    }

    function test_inline_emoji_row_in_all_mode() {
        const t = makeLauncher();
        const activated = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });
        t.results.append({
            "title": "Fire",
            "subtitle": ":fire:",
            "iconName": "🔥",
            "providerId": "emoji",
            "providerName": "Emoji",
            "providerIcon": "face-smile",
            "resultId": ":fire:",
            "primaryActionLabel": "Copy",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "score": 114
        });
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(t.results.activations.length, 1, "inline emoji row activated");
        compare(t.results.activations[0].row, 2, "activated the inline emoji row");
        compare(activated.count, 1, "surface closes after inline activation");
    }

    function test_a_copied_picture_shows_its_size() {
        const entry = {
            "index": 0,
            "title": "Image",
            "subtitle": "48 kB",
            "iconName": "edit-paste",
            "providerId": "clipboard",
            "providerName": "Clipboard",
            "primaryActionLabel": "Copy",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "width": 400
        };
        const picture = createTemporaryObject(resultRowComp, testCase, entry);
        verify(findChild(picture, "detail").visible);
        compare(findChild(picture, "detail").text, "48 kB");
        compare(findChild(picture, "detailedName").text, "Image");
        verify(!findChild(picture, "resultTitle").visible);
        compare(findChild(picture, "resultKind").text, "Clipboard");
        compare(picture.Accessible.name, "Image, 48 kB");
        // A text has no size, and its title takes the width.
        const text = createTemporaryObject(resultRowComp, testCase, Object.assign(entry, {
            "title": "a text",
            "subtitle": ""
        }));
        verify(findChild(text, "resultTitle").visible);
        verify(!findChild(text, "detail").visible);
        compare(text.Accessible.name, "a text");
        compare(text.implicitHeight, picture.implicitHeight);
    }

    function test_the_name_of_an_emoji_uses_the_free_width() {
        const t = makeLauncher();
        t.results.append({
            "title": "Firecracker",
            "subtitle": ":firecracker:",
            "iconName": "🧨",
            "providerId": "emoji",
            "providerName": "Emoji",
            "providerIcon": "face-smile",
            "resultId": ":firecracker:",
            "primaryActionLabel": "Copy",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "score": 114
        });
        const list = findChild(t.launcher, "resultList");
        tryVerify(() => list.itemAtIndex(2) !== null);
        waitForRendering(t.launcher);
        const name = findChild(list.itemAtIndex(2), "detailedName");
        verify(name.width > 0);
        verify(!name.truncated, "the name is " + name.width + " px wide and needs " + name.implicitWidth);
    }

    function test_emoji_recent_copy_keeps_selection_pinned() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        emoji.recentItems = [emoji.withTone(emoji.rawCatalog[1]), emoji.withTone(emoji.rawCatalog[2])];
        t.launcher.emojiProvider = emoji;
        t.launcher.emojiCopyCloseDelay = 0;

        t.launcher.filter("emoji");
        const grid = findChild(t.launcher, "emojiGrid");
        verify(grid && grid.visible, "emoji grid is visible");

        // Move to second recent item (:wave:) and copy it. MRU moves it to index 0,
        // and selection must follow it to index 0 rather than jumping to another item.
        keyClick(Qt.Key_Right);
        compare(grid.selectedEntry.id, ":wave:", "second recent item selected");
        keyClick(Qt.Key_Return);
        compare(grid.currentIndex, 0, "selection tracks copied recent item to index 0");
        compare(grid.selectedEntry.id, ":wave:", "selectedEntry stays pinned to copied emoji");

        // Move down into Smileys (:blush:) below the Recent row and copy it.
        // Adding :blush: grows recentCount from 2 to 3, and selection must stay on :blush:.
        keyClick(Qt.Key_Down);
        compare(grid.selectedEntry.id, ":blush:", "Smileys item selected below Recent");
        keyClick(Qt.Key_Return);
        compare(grid.selectedEntry.id, ":blush:", "selectedEntry stays pinned to copied Smileys item");
    }

    // The cells take no focus, so a new list of the recent emoji cannot lose it.
    function test_a_new_list_of_recent_emoji_leaves_the_focus() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        const recent = indices => indices.map(index => emoji.withTone(emoji.rawCatalog[index]));
        emoji.recentItems = recent([1, 2]);
        t.launcher.emojiProvider = emoji;
        t.launcher.filter("emoji");
        const field = findChild(t.launcher, "launcherSearchField");
        verify(field.activeFocus);
        emoji.recentItems = recent([0, 1, 2]);
        verify(field.activeFocus);
        const cells = findChild(t.launcher, "emojiRecentGrid").children.filter(item => item.modelData !== undefined);
        compare(cells.length, 3);
        mouseClick(cells[2]);
        verify(field.activeFocus);
    }

    function test_clicking_category_and_tone_keeps_field_focus() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.emojiProvider = emoji;
        t.launcher.emojiCopyCloseDelay = 0;
        const dismissedSpy = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "dismissed"
        });

        t.launcher.filter("emoji");
        waitForRendering(t.launcher);
        const catBar = findChild(t.launcher, "emojiCategoryBar");
        verify(catBar && catBar.visible, "category bar is visible");
        // Category index 2 is People (recent=0, smileys=1, people=2).
        const peopleTab = catBar.children[2];
        verify(peopleTab, "People tab exists");
        mouseClick(peopleTab);

        const grid = findChild(t.launcher, "emojiGrid");
        compare(grid.category, "people", "clicked People category");
        compare(grid.selectedEntry.id, ":wave:", "Waving hand selected");

        // Click a tone button and confirm keyboard navigation & Escape still reach field.
        const toneBar = findChild(t.launcher, "emojiToneBar");
        verify(toneBar && toneBar.visible, "tone bar visible for tone-capable emoji");
        const toneStrip = toneBar.children[0];
        const toneRow = toneStrip.children[0];
        const lightToneBtn = toneRow.children[1];
        verify(lightToneBtn, "light tone button exists");
        mouseClick(lightToneBtn);
        compare(emoji.tone, 1, "clicked light tone button");

        keyClick(Qt.Key_Right);
        compare(grid.selectedEntry.id, ":thumbsup:", "arrow keys still work after clicking category and tone buttons");

        keyClick(Qt.Key_Escape);
        compare(dismissedSpy.count, 1, "Escape still dismisses after clicking buttons");
    }

    function test_colon_stripping_and_alt_return_keep_open() {
        const t = makeLauncher();
        const emoji = createTemporaryObject(fakeEmojiProvider, testCase);
        t.launcher.emojiProvider = emoji;
        t.launcher.emojiCopyCloseDelay = 50;
        t.results.onQueryChanged.connect(() => emoji.updateSearch(t.results.query));

        const activatedSpy = createTemporaryObject(spyComp, testCase, {
            "target": t.launcher,
            "signalName": "activated"
        });

        // Type '::fire' and verify Alt+Return copies while keeping the launcher open.
        keyClick(Qt.Key_Colon);
        keyClick(Qt.Key_Colon);
        keyClick(Qt.Key_F);
        keyClick(Qt.Key_I);
        keyClick(Qt.Key_R);
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_Return, Qt.AltModifier);
        wait(100);
        compare(emoji.copiedIds, [":fire:"], "Alt+Return still copies");
        compare(activatedSpy.count, 0, "Alt+Return keeps launcher open");

        // Switching to All strips all leading colons ('::fire' -> 'fire').
        t.launcher.filter("");
        compare(t.launcher.queryText, "fire", "filter strips multiple leading colons");

        // Non-catalog cycleFilter strips leading colons when cycling away from emoji.
        t.launcher.reset();
        keyClick(Qt.Key_Colon);
        keyClick(Qt.Key_Colon);
        keyClick(Qt.Key_F);
        t.results.providerFilter = "";
        keyClick(Qt.Key_Tab);
        compare(t.launcher.queryText, "f", "non-catalog Tab cycle strips leading colons");
    }

    function test_app_and_window_rows_use_unmasked_theme_icons_and_command_rows_stay_masked() {
        const appRow = createTemporaryObject(resultRowComp, testCase, {
            "index": 0,
            "title": "Example App",
            "subtitle": "Terminal",
            "iconName": "org.example.Terminal",
            "providerId": "apps",
            "primaryActionLabel": "Open",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "width": 400
        });
        verify(appRow !== null, "app row instantiates");
        waitForRendering(appRow);

        const appThemeIcon = findChild(appRow, "launcherAppThemeIcon");
        const appFallbackIcon = findChild(appRow, "launcherVectorIcon");
        const appActionIcon = findChild(appRow, "launcherActionIcon");
        verify(appThemeIcon !== null && appFallbackIcon !== null && appActionIcon !== null);
        compare(appThemeIcon.isMask, false, "app row never tints full-color icons as masks");
        compare(appThemeIcon.source, "org.example.Terminal", "app row keeps its desktop icon name");
        compare(appThemeIcon.fallback, "", "app row delegates missing-icon fallback to ShellIcon");
        tryCompare(appThemeIcon, "opacity", 0, 1000, "synthetic app icon does not resolve in theme");
        verify(appFallbackIcon.visible, "missing theme icon falls back to vector ShellIcon");
        compare(appFallbackIcon.source, "utilities-terminal", "terminal app falls back cleanly");
        compare(appActionIcon.visible, false, "app row hides action vector slot");

        const windowRow = createTemporaryObject(resultRowComp, testCase, {
            "index": 1,
            "title": "Main Window",
            "subtitle": "org.example.Custom",
            "iconName": "org.example.Custom",
            "providerId": "windows",
            "primaryActionLabel": "Switch to",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "width": 400
        });
        verify(windowRow !== null, "window row instantiates");
        waitForRendering(windowRow);

        const winThemeIcon = findChild(windowRow, "launcherAppThemeIcon");
        const winFallbackIcon = findChild(windowRow, "launcherVectorIcon");
        verify(winThemeIcon !== null && winFallbackIcon !== null);
        compare(winThemeIcon.isMask, false, "window row never tints full-color icons as masks");
        compare(winThemeIcon.source, "org.example.Custom");
        compare(winThemeIcon.fallback, "");
        tryCompare(winThemeIcon, "opacity", 0, 1000, "synthetic window icon does not resolve in theme");
        verify(winFallbackIcon.visible);
        compare(winFallbackIcon.source, "preferences-system-windows", "unknown window falls back to window icon");

        const cmdRow = createTemporaryObject(resultRowComp, testCase, {
            "index": 2,
            "title": "Run command",
            "subtitle": "Command",
            "iconName": "utilities-terminal",
            "providerId": "command",
            "primaryActionLabel": "Run",
            "alternateActionLabel": "",
            "hasAlternateAction": false,
            "width": 400
        });
        verify(cmdRow !== null, "command row instantiates");
        waitForRendering(cmdRow);

        const cmdThemeIcon = findChild(cmdRow, "launcherAppThemeIcon");
        const cmdActionIcon = findChild(cmdRow, "launcherActionIcon");
        verify(cmdThemeIcon !== null && cmdActionIcon !== null);
        compare(cmdThemeIcon.visible, false, "non-app provider skips full-color app icon slot");
        compare(cmdActionIcon.visible, true);
        compare(cmdActionIcon.isMask, true, "command row keeps accent-masked vector icon");
        compare(cmdActionIcon.source, "utilities-terminal");
    }

    function test_stage_home_pinned_tiles_and_workspace_windows_use_unmasked_app_icons() {
        const results = createTemporaryObject(fakeResults, testCase);
        const catalog = createTemporaryObject(fakeCatalogComp, testCase);
        const map = createTemporaryObject(fakeMapComp, testCase);
        const launcher = createTemporaryObject(launcherComp, testCase, {
            "results": results,
            "catalog": catalog,
            "map": map,
            "wide": true,
            "width": 700,
            "height": 420
        });
        verify(launcher !== null, "wide stageHome launcher instantiates without warnings");
        launcher.reset();
        waitForRendering(launcher);

        compare(launcher.stageHome, true, "wide launcher with catalog opens in stageHome");

        const tileIcon = findChild(launcher, "pinnedAppTileIcon");
        verify(tileIcon !== null, "pinned app tile uses LauncherAppIcon");
        const tileTheme = findChild(tileIcon, "launcherAppThemeIcon");
        const tileFallback = findChild(tileIcon, "launcherVectorIcon");
        verify(tileTheme !== null && tileFallback !== null);
        compare(tileTheme.isMask, false, "pinned app tile icon is unmasked");
        compare(tileTheme.fallback, "");
        compare(tileTheme.source, "org.example.PinnedApp");
        tryCompare(tileTheme, "opacity", 0, 1000);
        verify(tileFallback.visible, "unresolved pinned tile icon falls back to ShellIcon");
        compare(tileFallback.source, "application-x-executable");

        const wsList = findChild(launcher, "workspaceResults");
        verify(wsList !== null && wsList.count === 2);
        const firstRow = wsList.itemAtIndex(0);
        const pathRow = wsList.itemAtIndex(1);
        verify(firstRow !== null && pathRow !== null);
        compare(firstRow.providerId, "windows", "stageHome workspace window rows identify as windows provider");
        compare(firstRow.iconName, "org.example.CustomWin");
        const wsTheme = findChild(firstRow, "launcherAppThemeIcon");
        verify(wsTheme !== null && wsTheme.isMask === false, "workspace window row renders unmasked theme icon");
        compare(pathRow.providerId, "windows");
        compare(pathRow.iconName, "", "path-shaped appId is stripped in stageHome workspace list");
    }

    Component {
        id: fakeCatalogComp

        QtObject {
            property var pinnedApplications: [
                {
                    "id": "org.example.PinnedApp",
                    "name": "Pinned App",
                    "iconName": "org.example.PinnedApp"
                }
            ]
            function launchPinned(id) {
                return true;
            }
            function isPinned(id) {
                return true;
            }
            function togglePinned(id) {
            }
        }
    }

    Component {
        id: fakeMapComp

        QtObject {
            property var windows: [
                {
                    "windowId": "w-1",
                    "title": "Workspace Window",
                    "appId": "org.example.CustomWin"
                },
                {
                    "windowId": "w-2",
                    "title": "Path Window",
                    "appId": "/tmp/evil.png"
                }
            ]
            function activateNavigationWindow(id) {
            }
        }
    }

    Component {
        id: pinCatalogComp
        QtObject {
            property var pinnedApplications: [
                {
                    "id": "org.example.PinnedApp",
                    "name": "Pinned App",
                    "iconName": "org.example.PinnedApp"
                }
            ]
            property var toggled: []
            function isPinned(id) {
                return id === "org.example.PinnedApp";
            }
            function togglePinned(id) {
                toggled = [...toggled, id];
            }
        }
    }
    Component {
        id: otherFieldComp
        TextInput {}
    }
    function menuScene(wide) {
        const results = createTemporaryObject(fakeResults, testCase);
        const catalog = createTemporaryObject(pinCatalogComp, testCase);
        const launcher = createTemporaryObject(launcherComp, testCase, {
            "results": results,
            "catalog": catalog,
            "map": createTemporaryObject(fakeMapComp, testCase),
            "wide": wide,
            "width": 640,
            "height": 420
        });
        launcher.reset();
        waitForRendering(launcher);
        return {
            launcher,
            catalog,
            menu: findChild(launcher, "launcherAppMenu")
        };
    }
    // Clicks the one entry of the menu, which has this text.
    function chooseEntry(menu, text) {
        verify(menu.shown);
        compare(menu.items.map(item => item.label), [text]);
        const entry = findChild(menu, "menuItem");
        verify(entry);
        waitForRendering(entry);
        mouseClick(entry);
        verify(!menu.shown);
    }
    function test_aNewListLeavesTheFocusOnAPinnedApp() {
        const s = menuScene(true);
        const app = name => ({
                    "id": name,
                    "name": name,
                    "iconName": "edit"
                });
        s.catalog.pinnedApplications = ["Editor", "Mail", "Web"].map(app);
        const tile = name => FocusChecks.itemsUnder(s.launcher, node => typeof node.clicked === "function" && node.Accessible.name === name && node.modelData?.id === name)[0];
        const focused = tile("Mail");
        verify(focused);
        focused.forceActiveFocus(Qt.TabFocusReason);
        s.catalog.pinnedApplications = ["Files", "Editor", "Mail", "Web"].map(app);
        verify(focused.activeFocus);
        s.catalog.pinnedApplications = ["Files", "Editor", "Web"].map(app);
        verify(tile("Web").activeFocus);
    }
    function test_theMenuOfAResultPinsTheApp() {
        const s = menuScene(false);
        const list = findChild(s.launcher, "resultList");
        const row = Array.from({
            length: list.count
        }, (_, index) => list.itemAtIndex(index)).find(item => item.resultId === "firefox");
        mouseClick(row, 40, row.height / 2, Qt.RightButton);
        const at = row.mapToItem(s.launcher, 40, row.height / 2);
        compare(Math.round(s.menu.anchorX), Math.round(at.x));
        compare(Math.round(s.menu.anchorY), Math.round(at.y));
        chooseEntry(s.menu, "Pin to launcher");
        compare(s.catalog.toggled, ["firefox"]);
        // The next letter goes to the search again.
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    function test_theMenuOfATileUnpinsTheApp() {
        const s = menuScene(true);
        verify(s.launcher.stageHome);
        mouseClick(findChild(s.launcher, "pinnedAppTileIcon"), 5, 5, Qt.RightButton);
        chooseEntry(s.menu, "Unpin from launcher");
        compare(s.catalog.toggled, ["org.example.PinnedApp"]);
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    function menuEntries(menu) {
        const found = [];
        const visit = item => {
            if (item.objectName === "menuItem")
                found.push(item);
            for (const child of item.children)
                visit(child);
        };
        visit(menu);
        return found;
    }
    function test_theMenuPutsAnAppOnTheDesktop_data() {
        return [
            {
                "tag": "result, not there",
                "wide": false,
                "apps": ["firefox-esr", "Firefox"],
                "label": "Add to desktop",
                "icon": "plus"
            },
            {
                "tag": "result, there",
                "wide": false,
                "apps": ["org.example.other", "firefox"],
                "label": "Remove from desktop",
                "icon": "close"
            },
            {
                "tag": "tile, not there",
                "wide": true,
                "apps": [],
                "label": "Add to desktop",
                "icon": "plus"
            },
            {
                "tag": "tile, there",
                "wide": true,
                "apps": ["org.example.PinnedApp"],
                "label": "Remove from desktop",
                "icon": "close"
            }
        ];
    }
    function test_theMenuPutsAnAppOnTheDesktop(data) {
        const s = menuScene(data.wide);
        const id = data.wide ? "org.example.PinnedApp" : "firefox";
        const requests = ["addToDesktopRequested", "removeFromDesktopRequested"].map(signal => createTemporaryObject(spyComp, testCase, {
                "target": s.launcher,
                "signalName": signal
            }));
        s.launcher.desktopApps = data.apps;
        s.launcher.hasDesktop = true;
        const source = data.wide ? findChild(s.launcher, "pinnedAppTileIcon") : findChild(s.launcher, "resultList").itemAtIndex(0);
        mouseClick(source, 5, 5, Qt.RightButton);
        const pin = data.wide ? "Unpin from launcher" : "Pin to launcher";
        compare(s.menu.items.map(item => item.label), [pin, data.label]);
        compare(s.menu.items.map(item => item.icon), ["pin", data.icon]);
        const entry = menuEntries(s.menu)[1];
        compare(entry.Accessible.role, Accessible.MenuItem);
        compare(entry.Accessible.name, data.label);
        waitForRendering(entry);
        mouseClick(entry);
        verify(!s.menu.shown);
        const wanted = data.icon === "plus" ? 0 : 1;
        compare(requests[wanted].count, 1);
        compare(requests[wanted].signalArguments[0][0], id);
        compare(requests[1 - wanted].count, 0);
        compare(s.catalog.toggled, []);
        // The next letter goes to the search again.
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    function test_theKeysReachTheDesktopEntry() {
        const s = menuScene(false);
        const added = createTemporaryObject(spyComp, testCase, {
            "target": s.launcher,
            "signalName": "addToDesktopRequested"
        });
        s.launcher.hasDesktop = true;
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        keyClick(Qt.Key_Down);
        verify(menuEntries(s.menu)[0].Accessible.focused);
        keyClick(Qt.Key_Down);
        verify(menuEntries(s.menu)[1].Accessible.focused);
        keyClick(Qt.Key_Return);
        compare(added.count, 1);
        compare(added.signalArguments[0][0], "firefox");
        compare(s.catalog.toggled, []);
        verify(!s.menu.shown);
        // The first entry is still the pin.
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(s.catalog.toggled, ["firefox"]);
        compare(added.count, 1);
    }
    function test_theRequestIsTheEntryThatTheUserRead() {
        const s = menuScene(false);
        const removed = createTemporaryObject(spyComp, testCase, {
            "target": s.launcher,
            "signalName": "removeFromDesktopRequested"
        });
        s.launcher.hasDesktop = true;
        s.launcher.desktopApps = ["firefox"];
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        s.launcher.desktopApps = [];
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Return);
        compare(removed.count, 1);
    }
    // An app can be on a desktop that the launcher does not know yet.
    function test_withoutADesktopTheMenuHasNoEntryForIt() {
        const s = menuScene(false);
        s.launcher.desktopApps = ["firefox"];
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        chooseEntry(s.menu, "Pin to launcher");
    }
    function test_tabClosesTheMenuAndKeepsTheSearch_data() {
        return [
            {
                "tag": "Tab",
                "key": Qt.Key_Tab
            },
            {
                "tag": "Backtab",
                "key": Qt.Key_Backtab
            }
        ];
    }
    function test_tabClosesTheMenuAndKeepsTheSearch(data) {
        const s = menuScene(false);
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        keyClick(data.key);
        verify(!s.menu.shown);
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    // The menu takes no focus from the other surface, and the search has the focus when the launcher gets it back.
    function test_theSearchHasTheFocusAfterTheMenuLostIt() {
        const s = menuScene(false);
        const other = createTemporaryObject(otherFieldComp, testCase);
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        other.forceActiveFocus();
        verify(!s.menu.shown);
        verify(other.activeFocus);
        s.launcher.forceActiveFocus();
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    function test_aHiddenLauncherHasNoMenu() {
        const s = menuScene(false);
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        s.launcher.visible = false;
        verify(!s.menu.shown);
        s.launcher.visible = true;
        s.launcher.forceActiveFocus();
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }
    function test_theMenuStaysInTheLauncher() {
        const s = menuScene(false);
        s.menu.openFor(s.launcher, Qt.point(s.launcher.width - 2, s.launcher.height - 2), "firefox");
        const entry = findChild(s.menu, "menuItem");
        waitForRendering(entry);
        const start = entry.mapToItem(s.launcher, 0, 0);
        const end = entry.mapToItem(s.launcher, entry.width, entry.height);
        verify(start.x >= 0 && start.y >= 0, start);
        verify(end.x <= s.launcher.width && end.y <= s.launcher.height, end);
    }
    function test_aLauncherWithNoCatalogHasNoMenu() {
        failOnWarning(/TypeError/);
        const s = menuScene(false);
        s.launcher.catalog = null;
        const row = findChild(s.launcher, "resultList").itemAtIndex(0);
        mouseClick(row, 40, row.height / 2, Qt.RightButton);
        verify(!s.menu.shown);
    }
    function test_onlyAnAppHasAMenu() {
        const s = menuScene(false);
        s.launcher.hasDesktop = true;
        const list = findChild(s.launcher, "resultList");
        for (let index = 0; index < list.count; ++index) {
            const row = list.itemAtIndex(index);
            mouseClick(row, 40, row.height / 2, Qt.RightButton);
            compare(s.menu.shown, row.providerId === "apps", row.resultId);
            s.menu.close();
            tryCompare(s.menu, "visible", false);
        }
    }
    function test_escapeClosesTheMenuAndNotTheLauncher() {
        const s = menuScene(false);
        const dismissed = createTemporaryObject(spyComp, testCase, {
            "target": s.launcher,
            "signalName": "dismissed"
        });
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        keyClick(Qt.Key_Escape);
        verify(!s.menu.shown);
        compare(dismissed.count, 0);
        compare(s.catalog.toggled, []);
        keyClick(Qt.Key_Escape);
        compare(dismissed.count, 1);
    }
    function test_aNewOpeningOfTheLauncherHasNoMenu() {
        const s = menuScene(false);
        s.menu.openFor(s.launcher, Qt.point(20, 20), "firefox");
        s.launcher.reset();
        verify(!s.menu.shown);
        keyClick(Qt.Key_X);
        compare(s.launcher.queryText, "x");
    }

    Component {
        id: resultRowComp

        LauncherResultRow {}
    }

    Component {
        id: spyComp

        SignalSpy {}
    }
}
