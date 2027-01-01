// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import QtTest
import Phosphor.Dashboard
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets
import "../../../tests/qml/FocusChecks.js" as FocusChecks
import "../../../tests/qml/TextMenuChecks.js" as TextMenuChecks

Item {
    id: root
    width: 1440
    height: 900
    property var savedSettings: ({})

    // The colors and the text size of the design come from the settings, as in a shell.
    ThemeSync {}

    Component {
        id: entryComponent
        ShortcutEntry {
            familyHeader: true
        }
    }
    Component {
        id: keysComponent
        ShortcutKeys {
            width: 90
            bindings: [["Control", "Shift", "Super", "Left"]]
        }
    }
    TextInput {
        id: outside
        objectName: "outsideReference"
        x: 1350
        y: 850
        width: 80
        height: 24
        activeFocusOnTab: true
    }
    Component {
        id: mapComponent
        QtObject {
            property int mode: 1
            property int currentDesktop: 0
            property rect workArea: Qt.rect(0, 0, 1440, 900)
            property var cells: []
            signal changed
        }
    }
    Component {
        id: syncComponent
        ThemeSync {}
    }
    Component {
        id: sheetComponent
        Cheatsheet {
            width: 1440
            height: 900
            layoutsAvailable: false
        }
    }
    Component {
        id: effectsComponent
        QtObject {
            property var target: null
            property rect region: Qt.rect(0, 0, 0, 0)
            property rect excluded: Qt.rect(0, 0, 0, 0)
            property real radius: 0
            property int callCount: 0
            function setBlurBehind(item, bounds, exclusion, cornerRadius) {
                target = item;
                region = bounds;
                excluded = exclusion;
                radius = cornerRadius;
                callCount++;
            }
        }
    }

    TestCase {
        id: tests
        name: "ShortcutReference"
        when: windowShown

        SignalSpy {
            id: closeSpy
            signalName: "closeRequested"
        }
        SignalSpy {
            id: retrySpy
            signalName: "retryRequested"
        }
        SignalSpy {
            id: releaseSpy
            signalName: "released"
        }

        function initTestCase() {
            root.savedSettings = JSON.parse(JSON.stringify(AppearanceStore.values));
        }
        function init() {
            verify(AppearanceStore.applyPreset("phosphor"));
            verify(AppearanceStore.setValue("motion", false));
            verify(AppearanceStore.setValue("textScale", 100));
            closeSpy.clear();
            retrySpy.clear();
            releaseSpy.clear();
        }
        function cleanup() {
            pluralForms.drop();
            closeSpy.target = null;
            retrySpy.target = null;
            releaseSpy.target = null;
            verify(AppearanceStore.setValues(root.savedSettings));
        }
        function row(id, label, mode, triggers, description) {
            return {
                id: id,
                label: label,
                mode: mode,
                triggers: triggers,
                assigned: triggers.length > 0,
                category: qsTr("Test actions"),
                description: description || ""
            };
        }
        function catalog() {
            return [row("focus_zone_left", qsTr("Focus left"), "all", ["Alt+Shift+Left"], qsTr("Focus the neighboring window on the left.")), row("focus_zone_right", qsTr("Focus right"), "all", ["Alt+Shift+Right"]), row("focus_zone_up", qsTr("Focus up"), "all", ["Alt+Shift+Up"]), row("focus_zone_down", qsTr("Focus down"), "all", ["Alt+Shift+Down"]), row("focus_master", qsTr("Focus master"), "autotile", ["Meta+Shift+M"]), row("swap_master", qsTr("Swap with master"), "autotile", []), row("scroll_center_column", qsTr("Center column"), "scrolling", ["Meta+Alt+C"]), row("scroll_increase_column_width", qsTr("Increase column width"), "scrolling", []), row("span_window_left", qsTr("Extend left"), "snapping", ["Ctrl+Alt+Left"]), row("next_layout", qsTr("Next layout"), "layouts", ["Meta+Alt+]"]), row("open_settings", qsTr("Open settings"), "all", ["Meta+Shift+P"])];
        }
        function child(owner, name) {
            const item = findChild(owner, name);
            verify(!!item, "Object exists");
            return item;
        }
        function scene(properties, rows) {
            const map = createTemporaryObject(mapComponent, root);
            verify(!!map, "Object exists");
            const sheet = createTemporaryObject(sheetComponent, root, Object.assign({
                map: map,
                catalog: rows || catalog(),
                open: true
            }, properties || {}));
            verify(!!sheet, "Component exists");
            tryCompare(sheet, "progress", 1);
            verify(waitForRendering(sheet));
            return sheet;
        }
        // The desktop behind the sheet has the shade of the design in each color mode.
        function test_theShadeIsTheOneOfTheDesign_data() {
            return [
                {
                    tag: "dark",
                    preset: "phosphor",
                    shade: "#80000000"
                },
                {
                    tag: "light",
                    preset: "paper",
                    shade: "#330b1730"
                }
            ];
        }
        function test_theShadeIsTheOneOfTheDesign(data) {
            const sync = createTemporaryObject(syncComponent, root);
            verify(!!sync, "Object exists");
            verify(AppearanceStore.applyPreset(data.preset));
            const sheet = scene();
            compare(child(sheet, "shortcutGround").shadowed, false);
            const shade = child(sheet, "shortcutShade");
            tryCompare(shade, "color", data.shade);
            compare(shade.color, Design.Theme.shade);
        }
        function click(owner, name) {
            const item = child(owner, name);
            verify(waitForRendering(item));
            mouseClick(item, item.width / 2, item.height / 2);
            return item;
        }
        function actionIds(sheet) {
            const ids = [];
            for (const group of sheet.groups) {
                for (const entry of group.rows) {
                    if (entry.family) {
                        for (const member of entry.children)
                            ids.push(member.id);
                    } else {
                        ids.push(entry.id);
                    }
                }
            }
            return ids;
        }
        function belongsTo(item, ancestor) {
            while (item && item !== ancestor)
                item = item.parent;
            return item === ancestor;
        }
        function focusDescription(item) {
            return item ? String(item) + " objectName=" + JSON.stringify(item.objectName) : "null";
        }
        function typeSearchKeys(keys) {
            for (const key of keys) {
                keyPress(key);
                keyRelease(key);
            }
        }

        function test_openFocusesSearchAndUsesCurrentMode() {
            const sheet = scene();
            const search = child(sheet, "shortcutSearch");
            tryCompare(search, "activeFocus", true);
            compare(sheet.scope, "tiling");
            verify(actionIds(sheet).includes("focus_master"));
            verify(!actionIds(sheet).includes("scroll_center_column"));
            compare(sheet.filter, "");
        }

        // The search has the menu of the design and not the one of Qt, and its actions change the filter.
        Component {
            id: designField
            Design.SearchField {}
        }
        function test_theMenuOfTheSearch() {
            const sheet = scene();
            const search = child(sheet, "shortcutSearch");
            tryCompare(search, "activeFocus", true);
            typeSearchKeys([Qt.Key_F, Qt.Key_O]);
            compare(sheet.filter, "fo");
            search.selectAll();
            // The marked text has the colors of the fields of the design.
            const design = createTemporaryObject(designField, this);
            compare(search.selectionColor, design.selectionColor);
            compare(search.selectedTextColor, design.selectedTextColor);
            mouseClick(search, 20, search.height / 2, Qt.RightButton);
            const overlay = search.T.Overlay.overlay;
            tryVerify(() => TextMenuChecks.entries(overlay)["Select all"] !== undefined);
            compare(search.T.ContextMenu.menu, null);
            // Escape closes only the menu.
            keyClick(Qt.Key_Escape);
            tryVerify(() => TextMenuChecks.popups(overlay) === 0);
            compare(sheet.filter, "fo");
            tryCompare(search, "activeFocus", true);
            mouseClick(search, 20, search.height / 2, Qt.RightButton);
            tryVerify(() => TextMenuChecks.entries(overlay)["Select all"] !== undefined);
            const entries = TextMenuChecks.entries(overlay);
            compare(TextMenuChecks.popups(overlay), 1);
            verify(entries["Copy"].enabled);
            mouseClick(entries["Cut"]);
            tryCompare(sheet, "filter", "");
            tryVerify(() => TextMenuChecks.popups(overlay) === 0);
            // The menu closes, and the sheet stays.
            tryCompare(search, "activeFocus", true);
        }

        // The keyboard focus has the focus color here, as in the other fields.
        function test_searchShowsTheFocusColor() {
            const sheet = scene();
            const ground = child(sheet, "shortcutSearchGround");
            tryCompare(child(sheet, "shortcutSearch"), "activeFocus", true);
            verify(ground.border.width > 0);
            verify(Qt.colorEqual(ground.border.color, Design.Theme.focus));
            verify(!Qt.colorEqual(ground.border.color, Design.Theme.accent));
        }

        function test_eachModeHasItsOwnIcon() {
            const sheet = scene();
            const names = ["tiling", "scrolling", "snapping", "general", "shell"].map(scope => child(child(sheet, "shortcutScope:" + scope), "icon").name);
            compare(new Set(names).size, names.length);
            for (const name of names)
                verify(!!Design.Icons.set[name], name);
            compare(names.slice(0, 3), ["tiling", "scrolling", "zones"]);
        }

        function test_assignedOnlyHasTheSizeOfTheRows() {
            for (const scale of [100, 115]) {
                verify(AppearanceStore.setValue("textScale", scale));
                const sheet = scene();
                compare(child(sheet, "shortcutAssignedOnly").contentItem.font.pixelSize, Design.Metrics.textSize("textBody", scale / 100));
            }
        }

        function test_assignedOnlyIsAsHighAsAMode_data() {
            return [
                {
                    tag: "wide",
                    width: 1440,
                    height: 900
                },
                {
                    tag: "narrow",
                    width: 640,
                    height: 480
                }
            ];
        }
        function test_assignedOnlyIsAsHighAsAMode(data) {
            const sheet = scene({
                width: data.width,
                height: data.height
            });
            const assigned = child(sheet, "shortcutAssignedOnly");
            verify(assigned.height >= Design.Metrics.navRowHeight, assigned.height);
            verify(waitForRendering(assigned));
            mouseClick(assigned, assigned.width / 2, 1);
            tryCompare(sheet, "assignedOnly", true);
        }

        function test_searchShowsThePointer() {
            const sheet = scene();
            const search = child(sheet, "shortcutSearch");
            const ground = child(sheet, "shortcutSearchGround");
            search.hoverEnabled = true;
            mouseMove(sheet, 1, 1);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
            mouseMove(search, search.width / 2, search.height / 2);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.track));
            sheet.open = false;
            verify(!search.enabled);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
        }

        // The sheet fades. Its controls are not dim for the first frame.
        function test_aSheetThatClosesKeepsItsControls() {
            const sheet = scene();
            const clear = child(sheet, "shortcutClearSearch");
            sheet.open = false;
            compare(clear.enabled, false);
            compare(clear.opacity, 1);
        }

        function test_searchEditingClearAndEscape() {
            const sheet = scene();
            closeSpy.target = sheet;
            const search = child(sheet, "shortcutSearch");
            search.focus = true;
            sheet.focusSearch();
            tryCompare(search, "activeFocus", true);
            typeSearchKeys([Qt.Key_C, Qt.Key_O, Qt.Key_L, Qt.Key_1, Qt.Key_Slash]);
            tryCompare(sheet, "filter", "col1/");
            click(sheet, "shortcutClearSearch");
            tryCompare(sheet, "filter", "");
            tryCompare(search, "activeFocus", true);
            typeSearchKeys([Qt.Key_M]);
            tryCompare(sheet, "filter", "m");
            keyClick(Qt.Key_Escape);
            tryCompare(sheet, "filter", "");
            compare(closeSpy.count, 0);
            keyClick(Qt.Key_Escape);
            tryCompare(closeSpy, "count", 1);
        }

        // No section has all the actions, so each action must be in one of the sections.
        function test_eachShortcutIsInOneOfTheSections() {
            const rows = catalog().concat([row("scroll_focus_tab_1", qsTr("Focus tab"), "scrolling", ["Meta+1"]), row("retile", qsTr("Retile"), "managed", []), row("swap_virtual_screen_left", qsTr("Swap screen left"), "all", []), row("focus_extension", qsTr("Focus extension"), "general", []), row("move_window_extension", qsTr("Move extension"), "", [])]);
            const shown = new Set();
            const sheet = scene({
                layoutsAvailable: true
            }, rows);
            verify(!findChild(sheet, "shortcutScope:all"));
            const sections = child(sheet, "shortcutSidebar").sections;
            compare(sections.map(section => section.label), ["Tiling", "Scrolling", "Snapping", "General", "Shell"]);
            for (const section of sections) {
                click(sheet, "shortcutScope:" + section.id);
                tryCompare(sheet, "scope", section.id);
                verify(sheet.actionCount > 0, section.id);
                for (const id of actionIds(sheet))
                    shown.add(id);
            }
            for (const entry of rows)
                verify(shown.has(entry.id), entry.id);
            compare(shown.size, rows.length + 8);
        }

        function test_browsingScopesDoesNotChangeWorkspaceMode() {
            const sheet = scene();
            for (const scope of ["scrolling", "snapping", "general", "shell", "tiling"]) {
                click(sheet, "shortcutScope:" + scope);
                tryCompare(sheet, "scope", scope);
                compare(sheet.map.mode, 1);
                compare(sheet.map.currentDesktop, 0);
            }
            tryCompare(sheet, "scope", "tiling");
            verify(actionIds(sheet).includes("focus_master"));
            verify(!actionIds(sheet).includes("scroll_center_column"));
        }

        function test_keyboardActivatesSidebarViews_data() {
            const cases = [];
            for (const horizontal of [false, true]) {
                for (const key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
                    cases.push({
                        tag: (horizontal ? "horizontal" : "vertical") + "-" + key,
                        horizontal: horizontal,
                        key: key
                    });
                }
            }
            return cases;
        }

        function test_keyboardActivatesSidebarViews(data) {
            const sheet = scene({
                width: data.horizontal ? 640 : 1440,
                height: data.horizontal ? 480 : 900
            });
            const first = child(sheet, "shortcutScope:tiling");
            first.focus = true;
            first.forceActiveFocus(Qt.TabFocusReason);
            tryCompare(first, "activeFocus", true);
            for (const scope of ["scrolling", "snapping", "general", "shell", "tiling"]) {
                const previousScope = sheet.scope;
                keyClick(data.horizontal ? Qt.Key_Right : Qt.Key_Down);
                const button = child(sheet, "shortcutScope:" + scope);
                tryCompare(button, "activeFocus", true);
                compare(sheet.scope, previousScope);
                let presses = 0;
                const count = () => ++presses;
                button.clicked.connect(count);
                heldKey.hold(sheet, data.key);
                button.clicked.disconnect(count);
                compare(presses, 1, "a held key is one press");
                tryCompare(sheet, "scope", scope);
                tryCompare(button, "checked", true);
                compare(sheet.map.mode, 1);
                compare(sheet.map.currentDesktop, 0);
            }
            verify(actionIds(sheet).includes("focus_master"));
            verify(!actionIds(sheet).includes("scroll_center_column"));
        }

        // The size and the one column of the design.
        function test_theSheetHasTheSizeOfTheDesign() {
            const ids = ["focus_master", "focus_fixture_1", "focus_fixture_2", "focus_fixture_3", "swap_master", "toggle_window_float", "rotate_windows_clockwise", "rotate_windows_counterclockwise"];
            const rows = ids.map((id, index) => row(id, "Action " + index, "autotile", ["Meta+F1"]));
            const sheet = scene({}, rows);
            const card = child(sheet, "shortcutSheet");
            compare(sheet.groups.length, 2);
            compare(card.width, 704);
            tryCompare(card, "height", 544);
            compare(child(sheet, "shortcutSummary:" + ids[1]).height, Design.Metrics.rowHeight);
            const place = id => child(sheet, "shortcutSummary:" + ids[id]).mapToItem(card, 0, 0);
            compare(place(4).x, place(0).x, "one column");
            verify(place(4).y > place(0).y);
            // The last key ends at the end of the row, and the keys are on one line.
            const keys = FocusChecks.itemsUnder(child(sheet, "shortcutSummary:" + ids[0]), node => node.objectName === "shortcutKey");
            compare(keys.length, 2);
            const summary = child(sheet, "shortcutSummary:" + ids[0]);
            compare(keys[1].mapToItem(summary, keys[1].width, 0).x, summary.width);
            compare(keys[1].mapToItem(summary, 0, 0).y, keys[0].mapToItem(summary, 0, 0).y);
            // A line is between two rows, and no line is above the first one.
            const image = grabImage(card);
            const pixel = (id, y) => image.pixel(card.width / 2, Math.round(place(id).y) + y);
            verify(!Qt.colorEqual(pixel(1, 0), pixel(1, 3)), "the line shows");
            verify(Qt.colorEqual(pixel(0, 0), pixel(0, 3)), "no line above the first row");
            // Fewer rows make the sheet shorter, and the field does not move.
            const top = card.y;
            sheet.filter = "Action 2";
            tryVerify(() => card.height < 544);
            compare(card.y, top);
            // More rows do not make it higher.
            sheet.filter = "";
            sheet.catalog = rows.concat([row("focus_fixture_9", "Action 9", "autotile", ["Meta+F2"])]);
            tryCompare(card, "height", 544);
            tryVerify(() => child(sheet, "shortcutViewport").contentHeight > child(sheet, "shortcutViewport").height);
        }

        function test_theBoxOfAssignedOnlyIsVisible_data() {
            return [
                {
                    tag: "dark",
                    scheme: "dark"
                },
                {
                    tag: "light",
                    scheme: "light"
                }
            ];
        }
        function test_theBoxOfAssignedOnlyIsVisible(data) {
            const scheme = Design.Theme.scheme;
            Design.Theme.scheme = data.scheme;
            const sheet = scene();
            const box = child(sheet, "shortcutAssignedOnly").indicator;
            const channel = value => value <= 0.04045 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4);
            const luminance = color => 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b);
            const levels = [luminance(box.border.color), luminance(Design.Theme.surface)].sort((a, b) => b - a);
            const width = box.border.width;
            Design.Theme.scheme = scheme;
            verify(width >= 1);
            verify((levels[0] + 0.05) / (levels[1] + 0.05) >= 3, "the box has a contrast of " + (levels[0] + 0.05) / (levels[1] + 0.05));
        }

        // The keys follow the text scale also when the row has no more room for the chord.
        function test_theKeysOfACutChordFollowTheTextScale() {
            const keys = createTemporaryObject(keysComponent, root);
            const caps = FocusChecks.itemsUnder(keys, node => node.objectName === "shortcutKey");
            compare(caps.length, 4);
            const before = caps[0].width;
            verify(AppearanceStore.setValue("textScale", 115));
            tryVerify(() => caps[0].width > before);
        }

        // The list of the modes clips its content, but not the focus ring of a mode.
        function test_theFocusRingOfAModeIsComplete_data() {
            return [
                {
                    tag: "wide",
                    width: 1440
                },
                {
                    tag: "narrow",
                    width: 640
                }
            ];
        }
        function test_theFocusRingOfAModeIsComplete(data) {
            const sheet = scene({
                width: data.width
            });
            const list = child(sheet, "shortcutNavigation");
            const mode = child(sheet, "shortcutScope:tiling");
            mode.forceActiveFocus(Qt.TabFocusReason);
            verify(mode.visualFocus);
            const ring = FocusChecks.itemsUnder(mode.background, node => node.control === mode)[0];
            const place = ring.mapToItem(list, 0, 0);
            verify(place.x >= 0 && place.y >= 0, "left and top");
            verify(place.x + ring.width <= list.width && place.y + ring.height <= list.height, "right and bottom");
        }

        // The field looks in all the modes, and no mode is the current one then.
        function test_aSearchLooksInAllTheModes() {
            const sheet = scene();
            verify(!actionIds(sheet).includes("scroll_center_column"));
            sheet.filter = "center column";
            tryVerify(() => actionIds(sheet).includes("scroll_center_column"));
            verify(!child(sheet, "shortcutScope:tiling").checked);
            // A mode ends the search.
            click(sheet, "shortcutScope:tiling");
            compare(sheet.filter, "");
            tryVerify(() => child(sheet, "shortcutScope:tiling").checked);
            verify(!actionIds(sheet).includes("scroll_center_column"));
        }

        function test_onlyAnErrorHasWords() {
            const sheet = scene({}, []);
            tryCompare(child(sheet, "shortcutEmpty"), "visible", true);
            compare(child(sheet, "shortcutEmptyTitle").visible, false);
            sheet.catalogLoading = true;
            tryCompare(child(sheet, "shortcutLoading"), "visible", true);
            sheet.catalogLoading = false;
            sheet.catalogAvailable = false;
            tryCompare(child(sheet, "shortcutEmptyTitle"), "visible", true);
        }

        function test_assignedFilterAndRecovery() {
            const rows = [row("focus_master", qsTr("Focus master"), "autotile", ["Meta+M"]), row("swap_master", qsTr("Swap master"), "autotile", [])];
            const sheet = scene({}, rows);
            compare(sheet.actionCount, 2);
            click(sheet, "shortcutAssignedOnly");
            tryCompare(sheet, "assignedOnly", true);
            tryCompare(sheet, "actionCount", 1);
            compare(actionIds(sheet), ["focus_master"]);
            sheet.catalog = rows.map(entry => Object.assign({}, entry, {
                    triggers: [],
                    assigned: false
                }));
            tryCompare(sheet, "actionCount", 0);
            tryCompare(child(sheet, "shortcutEmptyTitle"), "text", qsTr("No assigned shortcuts here."));
            click(sheet, "shortcutRecover");
            tryCompare(sheet, "assignedOnly", false);
            tryCompare(sheet, "actionCount", 2);
        }

        // A search with no match has no button below the picture. The button in the field and Escape remove the text.
        function test_noMatchIsClearedInTheField() {
            const sheet = scene();
            const recover = child(sheet, "shortcutRecover");
            const clear = child(sheet, "shortcutClearSearch");
            const field = child(sheet, "shortcutSearch");
            const search = () => {
                sheet.filter = "no such shortcut";
                tryCompare(sheet, "actionCount", 0);
                verify(child(sheet, "shortcutEmpty").visible);
                verify(!recover.visible);
                verify(clear.visible);
            };
            search();
            click(sheet, "shortcutClearSearch");
            compare(sheet.filter, "");
            tryCompare(field, "activeFocus", true);
            search();
            clear.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            compare(sheet.filter, "", "the key works on the button");
            search();
            sheet.focusSearch();
            tryCompare(field, "activeFocus", true);
            keyClick(Qt.Key_Escape);
            compare(sheet.filter, "", "Escape removes the text");
            verify(sheet.visible);
            sheet.assignedOnly = true;
            search();
        }

        function test_unavailableRetryLoadingAndValidEmpty() {
            const sheet = scene({
                catalogAvailable: false
            });
            retrySpy.target = sheet;
            tryCompare(child(sheet, "shortcutEmptyTitle"), "text", qsTr("Shortcuts aren’t available yet."));
            click(sheet, "shortcutRecover");
            tryCompare(retrySpy, "count", 1);
            sheet.catalogAvailable = true;
            sheet.catalogLoading = true;
            tryCompare(child(sheet, "shortcutEmptyTitle"), "text", qsTr("Loading your shortcuts…"));
            tryCompare(child(sheet, "shortcutRecover"), "visible", false);
            sheet.catalogLoading = false;
            sheet.catalogError = qsTr("The service returned an invalid catalog.");
            tryCompare(sheet, "unavailable", true);
            tryCompare(child(sheet, "shortcutRecover"), "visible", true);
            sheet.catalogError = "";
            sheet.catalog = [];
            tryCompare(sheet, "unavailable", false);
            tryCompare(sheet, "actionCount", 0);
            tryCompare(child(sheet, "shortcutEmptyTitle"), "text", qsTr("No shortcuts in this section."));
            tryCompare(child(sheet, "shortcutRecover"), "visible", false);
        }

        function hasText(item, text): bool {
            return item.text === text || Array.from(item.children).some(child => hasText(child, text));
        }
        function test_theNumberOfBindingsHasItsPluralForm() {
            const shows = (count, text) => hasText(createTemporaryObject(entryComponent, root, {
                    entry: {
                        id: "family",
                        label: "Family",
                        children: new Array(count).fill({
                            assigned: true
                        })
                    }
                }), text);
            verify(shows(4, "4 bindings"));
            pluralForms.use("ShortcutEntry");
            verify(shows(4, "few: 4 bindings"));
            verify(shows(5, "many: 5 bindings"));
        }
        function test_familyExpansionDetailsAndLiveCatalogUpdate() {
            const sheet = scene({}, catalog().slice(0, 4));
            const familyId = "family:focus_zone";
            const family = child(sheet, "shortcutEntry:" + familyId);
            compare(family.expanded, false);
            click(sheet, "shortcutSummary:" + familyId);
            tryCompare(family, "expanded", true);
            tryVerify(() => !!findChild(sheet, "shortcutSummary:focus_zone_left"));
            click(sheet, "shortcutSummary:focus_zone_left");
            const details = child(sheet, "shortcutDetails:focus_zone_left");
            tryCompare(details, "active", true);
            tryCompare(details, "status", Loader.Ready);
            tryVerify(() => details.item && details.item.height > 0);
            verify(sheet.expandedRows[familyId]);
            verify(sheet.expandedRows.focus_zone_left);
            sheet.catalog = sheet.catalog.map(entry => Object.assign({}, entry, {
                    description: qsTr("Updated shortcut description.")
                }));
            verify(waitForRendering(sheet));
            tryVerify(() => findChild(sheet, "shortcutEntry:focus_zone_left")?.entry.description === qsTr("Updated shortcut description."));
            tryCompare(child(sheet, "shortcutEntry:" + familyId), "expanded", true);
            tryCompare(child(sheet, "shortcutDetails:focus_zone_left"), "active", true);
            compare(child(sheet, "shortcutEntry:focus_zone_left").entry.description, qsTr("Updated shortcut description."));
        }

        function test_alternateBindingsReachKeyRenderer() {
            const rows = [row("focus_zone_left", qsTr("Focus left"), "all", ["Meta+H", "Alt+Shift+Left"])];
            const sheet = scene({}, rows);
            const keys = child(sheet, "shortcutBindings:focus_zone_left");
            compare(JSON.stringify(keys.bindings), JSON.stringify([["Meta", "H"], ["Alt", "Shift", "←"]]));
            verify(keys.visible);
            verify(keys.width > 0);
            verify(keys.implicitHeight >= keys.keyHeight);
            sheet.filter = "meta shift h";
            tryCompare(sheet, "actionCount", 0);
            sheet.filter = "super h";
            tryCompare(sheet, "actionCount", 1);
            compare(actionIds(sheet), ["focus_zone_left"]);
        }

        function test_keycapsResizeWithLiveTextScale() {
            const sheet = scene({}, [row("focus_master", qsTr("Focus master"), "autotile", ["Meta+Shift+M"])]);
            const keys = child(sheet, "shortcutBindings:focus_master");
            const originalWidth = keys.naturalWidth;
            for (const percent of [115, 110, 90, 100]) {
                verify(AppearanceStore.setValue("textScale", percent));
                verify(waitForRendering(sheet));
                tryVerify(() => Math.abs(keys.implicitHeight - keys.keyHeight) < 1);
                // A font with full hinting can have the same width for 11 and 12 pixels.
                if (percent === 115)
                    verify(keys.naturalWidth > originalWidth);
                else if (percent === 110)
                    verify(keys.naturalWidth >= originalWidth);
            }
        }

        function test_keyAliasQueries_data() {
            return [
                {
                    tag: "return",
                    id: "swap_master",
                    trigger: "Meta+Shift+Return",
                    query: "windows key shift enter"
                },
                {
                    tag: "escape",
                    id: "restore_window_size",
                    trigger: "Meta+Alt+Escape",
                    query: "super alt esc"
                },
                {
                    tag: "page-down",
                    id: "scroll_cycle_column_width_back",
                    trigger: "Meta+Alt+PgDown",
                    query: "meta option page down"
                },
                {
                    tag: "plus",
                    id: "increase_master_count",
                    trigger: "Meta+Ctrl++",
                    query: "meta control plus"
                }
            ];
        }
        function test_keyAliasQueries(data) {
            const sheet = scene({}, [row(data.id, qsTr("Fixture action"), "all", [data.trigger])]);
            sheet.filter = data.query;
            tryCompare(sheet, "actionCount", 1);
            compare(actionIds(sheet), [data.id]);
            tryVerify(() => !!findChild(sheet, "shortcutBindings:" + data.id));
            compare(child(sheet, "shortcutBindings:" + data.id).bindings.length, 1);
        }

        function test_themeAndViewportContainment_data() {
            return [
                {
                    tag: "phosphor",
                    preset: "phosphor",
                    width: 1440,
                    height: 900,
                    scale: 100
                },
                {
                    tag: "ember-large",
                    preset: "ember",
                    width: 1024,
                    height: 600,
                    scale: 115
                },
                {
                    tag: "paper-small",
                    preset: "paper",
                    width: 640,
                    height: 480,
                    scale: 115
                }
            ];
        }
        function test_themeAndViewportContainment(data) {
            verify(AppearanceStore.applyPreset(data.preset));
            verify(AppearanceStore.setValue("textScale", data.scale));
            const sheet = scene({
                width: data.width,
                height: data.height
            });
            const card = child(sheet, "shortcutSheet");
            verify(card.width > 0 && card.height > 0);
            verify(card.x >= 0 && card.y >= 0);
            verify(card.x + card.width <= sheet.width + 1);
            verify(card.y + card.height <= sheet.height + 1);
            for (const name of ["shortcutSearch", "shortcutAssignedOnly", "shortcutViewport"]) {
                const item = child(sheet, name);
                const rect = item.mapToItem(card, 0, 0, item.width, item.height);
                verify(rect.width > 0 && rect.height > 0);
                verify(rect.x >= -1 && rect.y >= -1);
                verify(rect.x + rect.width <= card.width + 1);
                verify(rect.y + rect.height <= card.height + 1);
            }
            fuzzyCompare(child(sheet, "shortcutSearch").font.pixelSize, 14 * data.scale / 100, 1);
        }

        function test_tabAndBacktabRemainInsideReference() {
            const sheet = scene({}, [row("focus_master", qsTr("Focus master"), "autotile", ["Meta+M"])]);
            const search = child(sheet, "shortcutSearch");
            sheet.focusSearch();
            tryCompare(search, "activeFocus", true);
            for (const backward of [false, true]) {
                let steps = 0;
                do {
                    const previous = root.Window.window.activeFocusItem;
                    keyClick(backward ? Qt.Key_Backtab : Qt.Key_Tab, backward ? Qt.ShiftModifier : Qt.NoModifier);
                    const context = (backward ? "Backtab" : "Tab") + " step " + steps + "; previous=" + focusDescription(previous) + "; current=" + focusDescription(root.Window.window.activeFocusItem);
                    tryVerify(() => root.Window.window.activeFocusItem !== previous && belongsTo(root.Window.window.activeFocusItem, sheet), 5000, context);
                    steps++;
                } while (!search.activeFocus && steps < 80)
                verify(steps > 3 && steps < 80, (backward ? "Backtab" : "Tab") + " did not complete a full focus cycle in " + steps + " steps; current=" + focusDescription(root.Window.window.activeFocusItem));
                compare(search.activeFocus, true);
            }
            compare(outside.activeFocus, false);
        }

        function test_materialTracksSheetGeometryAndClearsWhenHidden() {
            const effects = createTemporaryObject(effectsComponent, root);
            verify(!!effects, "Blur target exists");
            const sheet = scene({
                surfaceEffects: effects,
                x: 23,
                y: 17,
                width: 1100,
                height: 700
            });
            const card = child(sheet, "shortcutSheet");
            tryCompare(sheet, "materialBlurred", true);
            tryVerify(() => effects.callCount > 0);
            compare(effects.target, sheet);
            compare(sheet.materialRect, Qt.rect(card.x, card.y, card.width, card.height));
            tryCompare(effects, "region", card.mapToItem(null, 0, 0, card.width, card.height));
            compare(effects.excluded, Qt.rect(0, 0, 0, 0));
            compare(effects.radius, sheet.materialRadius);
            verify(effects.region.width > 0 && effects.region.width < sheet.width);
            verify(effects.region.height > 0 && effects.region.height < sheet.height);

            const beforeResize = effects.callCount;
            sheet.width = 800;
            sheet.height = 540;
            tryCompare(effects, "region", card.mapToItem(null, 0, 0, card.width, card.height));
            verify(effects.callCount > beforeResize);
            compare(sheet.materialRect, Qt.rect(card.x, card.y, card.width, card.height));

            verify(AppearanceStore.setValue("material", "solid"));
            tryCompare(sheet, "materialBlurred", false);
            tryCompare(effects, "region", Qt.rect(0, 0, 0, 0));
            verify(AppearanceStore.setValue("material", "glass"));
            tryCompare(sheet, "materialBlurred", true);
            tryCompare(effects, "region", card.mapToItem(null, 0, 0, card.width, card.height));
            sheet.open = false;
            tryCompare(sheet, "visible", false);
            tryCompare(sheet, "materialBlurred", false);
            tryCompare(effects, "region", Qt.rect(0, 0, 0, 0));
        }

        function test_focusedRowsScrollIntoView() {
            const rows = [];
            for (let index = 0; index < 24; ++index)
                rows.push(row("fixture_action_" + index, qsTr("Action %1").arg(index), "all", ["Meta+Ctrl+F1"]));
            const sheet = scene({
                width: 900,
                height: 500
            }, rows);
            sheet.scope = "general";
            tryCompare(sheet, "actionCount", 24);
            const viewport = child(sheet, "shortcutViewport");
            tryVerify(() => viewport.contentHeight > viewport.height);
            const last = child(sheet, "shortcutSummary:fixture_action_23");
            verify(waitForRendering(sheet));
            last.focus = true;
            last.forceActiveFocus(Qt.TabFocusReason);
            tryCompare(last, "activeFocus", true);
            tryVerify(() => viewport.contentY > 0);
            const point = last.mapToItem(viewport, 0, 0);
            verify(point.y >= -1);
            verify(point.y + last.height <= viewport.height + 1);
            const first = child(sheet, "shortcutSummary:fixture_action_0");
            first.focus = true;
            first.forceActiveFocus(Qt.BacktabFocusReason);
            tryCompare(first, "activeFocus", true);
            tryVerify(() => first.mapToItem(viewport, 0, 0).y >= -1 && first.mapToItem(viewport, 0, 0).y + first.height <= viewport.height + 1);
            compare(first.activeFocus, true);
        }

        function test_aPressBesideTheSheetClosesIt() {
            const sheet = scene();
            closeSpy.target = sheet;
            mouseClick(child(sheet, "shortcutSheet"), 4, 4);
            compare(closeSpy.count, 0);
            mouseClick(sheet, 10, 10);
            tryCompare(closeSpy, "count", 1);
        }

        function test_closingEmitsReleasedAfterAnimation() {
            verify(AppearanceStore.setValue("motion", true));
            const sheet = scene();
            releaseSpy.target = sheet;
            sheet.open = false;
            tryCompare(releaseSpy, "count", 1);
            compare(sheet.progress, 0);
            compare(sheet.visible, false);
            sheet.open = true;
            tryCompare(sheet, "progress", 1);
            sheet.open = false;
            tryCompare(releaseSpy, "count", 2);
            compare(sheet.visible, false);
        }

        function test_shellBindingsRenderKeycapsAndUpdateLive() {
            const sheet = scene({
                shellBindings: {
                    "launcher.toggle": ["Meta"],
                    "lock.lock": ["Meta+L"]
                }
            });
            click(sheet, "shortcutScope:shell");
            tryCompare(sheet, "scope", "shell");
            tryCompare(sheet, "actionCount", 8);

            const launcherKeys = child(sheet, "shortcutBindings:launcher.toggle");
            compare(JSON.stringify(launcherKeys.bindings), JSON.stringify([["Meta"]]));
            verify(launcherKeys.visible);
            compare(child(sheet, "shortcutSummary:launcher.toggle").Accessible.description, "Meta");

            const lockKeys = child(sheet, "shortcutBindings:lock.lock");
            compare(JSON.stringify(lockKeys.bindings), JSON.stringify([["Meta", "L"]]));
            verify(lockKeys.visible);

            const powerKeys = child(sheet, "shortcutBindings:panels.power");
            compare(powerKeys.bindings.length, 0);
            verify(!powerKeys.visible);
            compare(child(sheet, "shortcutSummary:panels.power").Accessible.description, qsTr("Set in compositor"));

            sheet.assignedOnly = true;
            tryCompare(sheet, "actionCount", 2);
            compare(actionIds(sheet), ["launcher.toggle", "lock.lock"]);

            sheet.shellBindings = {};
            tryCompare(sheet, "actionCount", 0);
            sheet.assignedOnly = false;
            tryCompare(sheet, "actionCount", 8);
            tryVerify(() => {
                const keys = findChild(sheet, "shortcutBindings:launcher.toggle");
                return !!keys && !keys.visible && keys.bindings.length === 0;
            });

            sheet.overviewAvailable = false;
            tryCompare(sheet, "actionCount", 7);
            verify(!actionIds(sheet).includes("dashboard.toggle"));
            sheet.overviewAvailable = true;
            tryCompare(sheet, "actionCount", 8);

            sheet.shellBindings = null;
            tryCompare(sheet, "actionCount", 8);
            sheet.shellBindings = undefined;
            tryCompare(sheet, "actionCount", 8);
            tryVerify(() => {
                const keys = findChild(sheet, "shortcutBindings:launcher.toggle");
                return !!keys && !keys.visible && keys.bindings.length === 0;
            });
        }

        Component {
            id: dynamicMapComponent
            QtObject {
                property int mode: -1
                property string modeId: "monocle"
                property bool modesKnown: true
                property var availableModes: [
                    {
                        id: "snapping",
                        name: "Snapping",
                        icon: "view-grid-symbolic",
                        shortcutScope: "snapping"
                    },
                    {
                        id: "monocle",
                        name: "Monocle",
                        icon: "view-fullscreen",
                        shortcutScope: "monocle"
                    }
                ]
                property var modeDescriptor: availableModes.find(entry => entry.id === modeId) ?? ({})
                property int currentDesktop: 0
                property rect workArea: Qt.rect(0, 0, 1440, 900)
                property var cells: []
                signal changed
            }
        }

        function test_dynamicModesDriveSidebarSectionsAndModelessFallback() {
            const dynMap = createTemporaryObject(dynamicMapComponent, root);
            verify(!!dynMap);
            const rows = catalog().concat([row("monocle_cycle", qsTr("Cycle monocle"), "monocle", ["Meta+Space"])]);
            const sheet = createTemporaryObject(sheetComponent, root, {
                map: dynMap,
                catalog: rows,
                open: true
            });
            tryCompare(sheet, "progress", 1);
            verify(waitForRendering(sheet));

            // Active 4th mode ("monocle") becomes currentScope and appears in the sidebar.
            compare(sheet.currentScope, "monocle");
            compare(sheet.scope, "monocle");
            verify(sheet.placementScope);
            verify(!!findChild(sheet, "shortcutScope:monocle"));
            verify(!!findChild(sheet, "shortcutScope:snapping"));
            verify(!findChild(sheet, "shortcutScope:scrolling"));
            verify(actionIds(sheet).includes("monocle_cycle"));
            verify(!actionIds(sheet).includes("scroll_center_column"));

            // Removing all modes (modeless) keeps only General and Shell and falls back to General.
            dynMap.availableModes = [];
            dynMap.modeId = "";
            tryCompare(sheet, "scope", "general");
            verify(!sheet.placementScope);
            verify(!findChild(sheet, "shortcutScope:monocle"));
            verify(!findChild(sheet, "shortcutScope:snapping"));
            verify(!!findChild(sheet, "shortcutScope:general"));
            verify(!!findChild(sheet, "shortcutScope:shell"));
            compare(findChild(sheet, "shortcutScope:general").Accessible.description, "");
        }

        function test_dynamicModeUnloadPreservesSidebarFocusAndArrowNavigation() {
            for (const initialFocusScope of ["monocle", "general"]) {
                const dynMap = createTemporaryObject(dynamicMapComponent, root);
                verify(!!dynMap);
                const rows = catalog().concat([row("monocle_cycle", qsTr("Cycle monocle"), "monocle", ["Meta+Space"])]);
                const sheet = createTemporaryObject(sheetComponent, root, {
                    map: dynMap,
                    catalog: rows,
                    open: true
                });
                tryCompare(sheet, "progress", 1);
                verify(waitForRendering(sheet));

                const target = child(sheet, "shortcutScope:" + initialFocusScope);
                target.forceActiveFocus(Qt.TabFocusReason);
                tryCompare(target, "activeFocus", true);

                dynMap.availableModes = [];
                dynMap.modeId = "";
                tryCompare(sheet, "scope", "general");
                tryVerify(() => {
                    const general = findChild(sheet, "shortcutScope:general");
                    return !!general && general.activeFocus;
                });
                const general = child(sheet, "shortcutScope:general");
                const shell = child(sheet, "shortcutScope:shell");
                verify(general.visualFocus);
                compare(general.Accessible.description, "");

                keyClick(Qt.Key_Down);
                tryCompare(shell, "activeFocus", true);
                keyClick(Qt.Key_Up);
                tryCompare(general, "activeFocus", true);
            }
        }
    }
}
