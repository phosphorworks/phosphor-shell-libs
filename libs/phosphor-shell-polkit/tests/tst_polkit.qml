// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Templates as T
import QtTest
import Phosphor.Design as Design
import Phosphor.Polkit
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
        id: fieldComponent
        PolkitPasswordField {
            width: 300
        }
    }
    Component {
        id: syncComponent
        ThemeSync {}
    }
    Component {
        id: requestComponent
        QtObject {
            property string message: qsTr("Authentication is required to install system updates.")
            property string actionId: "org.freedesktop.packagekit.system-update"
            property string iconName: "system-software-update"
            property var details: ({
                    "program": "/usr/bin/pkexec"
                })
            property var identities: ["test-user"]
            property int selectedIdentity: 0
            property string prompt: qsTr("Password: ")
            property bool echo: false
        }
    }
    Component {
        id: agentComponent
        QtObject {
            property var activeRequest: null
            property string phase: "prompt"
            property bool inputReady: true
            property bool busy: false
            property bool canRetry: false
            property string info: ""
            property string lastError: ""
            property string requesterProgram: "/usr/bin/pkexec"
            property string requesterResource: ""
            property var responses: []
            property bool deferResponseState: false
            property var identitySelections: []
            property int cancels: 0
            property int retries: 0
            signal promptRequested(string prompt, bool echo)

            function respond(text) {
                responses = responses.concat([text]);
                if (deferResponseState)
                    return;
                inputReady = false;
                busy = true;
                phase = "checking";
            }
            function cancel() {
                ++cancels;
                activeRequest = null;
                inputReady = false;
                busy = false;
                phase = "cancelled";
            }
            function retry() {
                ++retries;
                canRetry = false;
                inputReady = false;
                busy = true;
                phase = "starting";
            }
            function selectIdentity(index) {
                identitySelections = identitySelections.concat([index]);
                activeRequest.selectedIdentity = index;
                inputReady = false;
                busy = true;
                phase = "starting";
            }
            function issuePrompt(text, echo) {
                activeRequest.prompt = text;
                activeRequest.echo = echo;
                phase = "prompt";
                busy = false;
                inputReady = true;
                promptRequested(text, echo);
            }
        }
    }
    Component {
        id: keyboardComponent
        QtObject {
            property string layoutName: "English (US)"
            property string layoutCode: "US"
            property int layoutCount: 2
            property bool capsLock: false
        }
    }
    Component {
        id: promptComponent
        PolkitPrompt {
            width: implicitWidth
            height: implicitHeight
            errorText: agent ? agent.lastError : ""
        }
    }
    Component {
        id: surfaceComponent
        PolkitSurface {
            width: 1440
            height: 900
            errorText: agent ? agent.lastError : ""
        }
    }

    TestCase {
        id: tests
        name: "PolkitAuthentication"
        when: windowShown

        Component {
            id: actionComponent
            PolkitAction {
                text: "Allow"
                primary: true
            }
        }
        function test_thePrimaryActionKeepsItsFillWithFocus() {
            const action = createTemporaryObject(actionComponent, root);
            verify(Qt.colorEqual(action.background.color, Design.Theme.accent));
            action.forceActiveFocus(Qt.TabFocusReason);
            verify(Qt.colorEqual(action.background.color, Design.Theme.accent));
            const rings = FocusChecks.itemsUnder(action.background, node => node.target === action);
            compare(rings.length, 1);
            tryCompare(rings[0], "visible", true);
        }
        SignalSpy {
            id: submittedSpy
            signalName: "submitted"
        }
        SignalSpy {
            id: cancelledSpy
            signalName: "cancelled"
        }

        function initTestCase() {
            root.savedSettings = JSON.parse(JSON.stringify(AppearanceStore.values));
        }
        function init() {
            verify(AppearanceStore.applyPreset("phosphor"));
            verify(AppearanceStore.setValue("motion", false));
            verify(AppearanceStore.setValue("textScale", 100));
        }
        function cleanup() {
            submittedSpy.target = null;
            cancelledSpy.target = null;
            AppearanceStore.setValues(root.savedSettings);
        }
        function child(owner, name) {
            const item = findChild(owner, name);
            verify(!!item, "Object exists");
            return item;
        }
        function scene(component, requestProperties, itemProperties) {
            const request = createTemporaryObject(requestComponent, root, requestProperties || {});
            verify(!!request, "Object exists");
            const agent = createTemporaryObject(agentComponent, root, {
                activeRequest: request
            });
            verify(!!agent, "Object exists");
            const keyboard = createTemporaryObject(keyboardComponent, root);
            verify(!!keyboard, "Object exists");
            const item = createTemporaryObject(component || promptComponent, root, Object.assign({
                agent: agent,
                request: request,
                requester: "Package installer",
                keyboard: keyboard
            }, itemProperties || {}));
            verify(!!item, "Component exists");
            waitForRendering(item);
            return {
                item: item,
                agent: agent,
                request: request,
                keyboard: keyboard
            };
        }
        function focusField(prompt) {
            const field = child(prompt, "polkitField");
            field.focus = true;
            prompt.focusInput();
            tryCompare(field, "activeFocus", true);
            return field;
        }

        // The dialog has the colors of the appearance, in the light mode too.
        function test_theDialogFollowsTheColorMode_data() {
            return [
                {
                    tag: "dark",
                    light: false
                },
                {
                    tag: "light",
                    light: true
                }
            ];
        }
        function test_theDialogFollowsTheColorMode(data) {
            const sync = createTemporaryObject(syncComponent, root);
            verify(!!sync, "Object exists");
            verify(AppearanceStore.applyPreset(data.light ? "paper" : "phosphor"));
            compare(Appearance.light, data.light);
            const s = scene();
            const image = grabImage(s.item);
            const level = color => (color.r + color.g + color.b) / 3;
            const ground = level(image.pixel(s.item.width / 2, 8));
            const field = level(image.pixel(s.item.width / 2, child(s.item, "polkitField").mapToItem(s.item, 0, 4).y));
            verify(data.light ? ground > 0.7 : ground < 0.3, "ground " + ground);
            verify(data.light ? field > 0.7 : field < 0.3, "field " + field);
        }

        // The desktop behind the dialog has the shade of the design in each color mode.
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
            const shade = child(scene(surfaceComponent).item, "polkitShade");
            tryCompare(shade, "color", data.shade);
        }

        function test_enterSubmitsOnceAndClearsTheSecret() {
            const s = scene();
            focusField(s.item);
            submittedSpy.target = s.item;
            submittedSpy.clear();
            const secret = "påsswörd-42! Ω-\u00e9\u0301-\ud83d\udd11";
            s.item.password = secret;
            keyClick(Qt.Key_Return);
            compare(s.agent.responses, [secret]);
            compare(s.item.password, "");
            compare(submittedSpy.count, 1);
            keyClick(Qt.Key_Return);
            s.item.submit();
            compare(s.agent.responses.length, 1);
        }
        function test_escapeCancelsFromTheFocusedField() {
            const s = scene();
            focusField(s.item);
            cancelledSpy.target = s.item;
            cancelledSpy.clear();
            s.item.password = "cancelled-secret";
            keyClick(Qt.Key_Escape);
            compare(s.agent.cancels, 1);
            compare(s.item.password, "");
            compare(cancelledSpy.count, 1);
            compare(s.agent.responses.length, 0);
        }
        function test_enterActivatesFocusedActions() {
            const s = scene();
            focusField(s.item);
            s.item.password = "ready-to-submit";
            keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
            tryCompare(child(s.item, "polkitSubmit"), "activeFocus", true);
            keyClick(Qt.Key_Return);
            compare(s.agent.responses, ["ready-to-submit"]);
            compare(s.item.password, "");
            child(s.item, "polkitCancel").forceActiveFocus();
            keyClick(Qt.Key_Enter);
            compare(s.agent.cancels, 1);
        }
        function test_aHeldKeyIsOnePress_data() {
            return [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].map(key => ({
                        tag: String(key),
                        key: key
                    }));
        }
        function test_aHeldKeyIsOnePress(data) {
            const button = child(scene().item, "polkitCancel");
            let presses = 0;
            button.clicked.connect(() => ++presses);
            button.forceActiveFocus();
            tryCompare(button, "activeFocus", true);
            heldKey.hold(button, data.key);
            compare(presses, 1);
        }
        function test_duplicateSubmitWaitsForANewPamPrompt() {
            const s = scene();
            s.agent.deferResponseState = true;
            s.item.password = "first-answer";
            s.item.submit();
            s.item.password = "duplicate-answer";
            s.item.submit();
            compare(s.agent.responses, ["first-answer"]);
            s.agent.issuePrompt(s.request.prompt, false);
            compare(s.item.password, "");
            s.item.password = "second-prompt-answer";
            s.item.submit();
            compare(s.agent.responses, ["first-answer", "second-prompt-answer"]);
        }
        function test_cancelRemainsUsableWhileChecking() {
            const s = scene();
            s.item.password = "answer";
            s.item.submit();
            const cancel = child(s.item, "polkitCancel");
            cancel.focus = true;
            cancel.forceActiveFocus();
            tryCompare(cancel, "activeFocus", true);
            keyClick(Qt.Key_Space);
            compare(s.agent.cancels, 1);
            compare(s.item.password, "");
        }
        // The whole field becomes dim, and the button in it does not become dim again.
        function test_aDisabledFieldIsDimOnce() {
            const field = createTemporaryObject(fieldComponent, root);
            compare(field.opacity, 1);
            field.enabled = false;
            compare(field.opacity, Design.Theme.disabled);
            compare(field.revealButton.opacity, 1);
        }

        function test_unavailableRequestWithoutRetryCannotSubmit() {
            const s = scene();
            s.agent.phase = "unavailable";
            s.agent.inputReady = false;
            s.agent.busy = false;
            s.item.password = "not-an-answer";
            s.item.submit();
            compare(s.agent.responses.length, 0);
            compare(child(s.item, "polkitSubmit").enabled, false);
        }
        function test_staleCardCannotActOnTheNextRequest() {
            const s = scene();
            const next = createTemporaryObject(requestComponent, root, {
                actionId: "org.example.next"
            });
            verify(!!next, "Object exists");
            s.agent.activeRequest = next;
            s.item.password = "old-request-secret";
            s.item.submit();
            s.item.cancel();
            compare(s.agent.responses.length, 0);
            compare(s.agent.cancels, 0);
            compare(s.agent.activeRequest, next);
        }
        function test_requestReplacementClearsSecretAndReveal() {
            const s = scene();
            const field = focusField(s.item);
            const reveal = child(s.item, "polkitReveal");
            s.item.password = "old-request-secret";
            mouseClick(reveal);
            tryCompare(field, "echoMode", TextInput.Normal);
            const next = createTemporaryObject(requestComponent, root, {
                actionId: "org.example.next"
            });
            verify(!!next, "Object exists");
            s.agent.activeRequest = next;
            s.item.request = next;
            tryCompare(s.item, "password", "");
            tryCompare(field, "echoMode", TextInput.Password);
        }
        function test_aPromptThatIsNoPasswordStaysOnTheScreen() {
            const s = scene();
            verify(!child(s.item, "polkitPromptText").visible);
            const question = "Challenge 493 201 776, enter the response from your token";
            s.agent.issuePrompt(question + ":", true);
            const text = child(s.item, "polkitPromptText");
            tryCompare(text, "visible", true);
            compare(text.text, question);
            s.item.password = "1";
            verify(text.visible);
            verify(!text.truncated);
        }
        function test_repeatedPamPromptClearsSecretAndReveal() {
            const s = scene();
            const field = focusField(s.item);
            const reveal = child(s.item, "polkitReveal");
            for (let attempt = 0; attempt < 2; ++attempt) {
                s.item.password = "partial-answer-" + attempt;
                mouseClick(reveal);
                tryCompare(field, "echoMode", TextInput.Normal);
                // An unchanged prompt property must still start fresh input.
                s.agent.issuePrompt(s.request.prompt, false);
                tryCompare(s.item, "password", "");
                tryCompare(field, "echoMode", TextInput.Password);
                tryCompare(field, "activeFocus", true);
            }
        }
        function test_pamEchoAndErrorDoNotLeakEarlierInput() {
            const s = scene();
            const field = focusField(s.item);
            s.item.password = "secret";
            s.agent.issuePrompt(qsTr("Verification code: "), true);
            compare(s.item.password, "");
            compare(field.echoMode, TextInput.Normal);
            s.item.password = "123456";
            s.agent.lastError = qsTr("The verification code was rejected.");
            compare(s.item.password, "");
            s.agent.issuePrompt(qsTr("Password: "), false);
            compare(field.echoMode, TextInput.Password);
        }
        function test_identityChangeClearsThePreviousIdentitySecret() {
            const s = scene(promptComponent, {
                identities: ["test-user", "administrator"]
            });
            const field = focusField(s.item);
            s.item.password = "first-identity-secret";
            mouseClick(child(s.item, "polkitReveal"));
            tryCompare(field, "echoMode", TextInput.Normal);
            const identity = child(s.item, "polkitIdentity");
            identity.focus = true;
            identity.forceActiveFocus();
            tryCompare(identity, "activeFocus", true);
            keyClick(Qt.Key_Down);
            tryCompare(s.agent, "identitySelections", [1]);
            tryCompare(s.item, "password", "");
            tryCompare(field, "echoMode", TextInput.Password);
            compare(s.agent.responses.length, 0);
        }
        function test_thePlateOfTheAccountShowsThePointer() {
            const s = scene(promptComponent, {
                identities: ["test-user", "administrator"]
            });
            const identity = child(s.item, "polkitIdentity");
            const cover = child(s.item, "polkitIdentityHover");
            identity.hoverEnabled = true;
            mouseMove(s.item, 1, 1);
            compare(cover.color.a, 0);
            mouseMove(identity, identity.width / 2, identity.height / 2);
            tryCompare(identity, "hovered", true);
            tryVerify(() => Qt.colorEqual(cover.color, Design.Theme.hover));
            // The check of the password starts below the pointer.
            s.agent.busy = true;
            verify(!identity.enabled);
            tryVerify(() => cover.color.a === 0);
        }
        function test_theFieldShowsThePointer() {
            const s = scene();
            const field = child(s.item, "polkitField");
            const ground = child(s.item, "polkitFieldGround");
            field.hoverEnabled = true;
            mouseMove(s.item, 1, 1);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
            mouseMove(field, field.width / 2, field.height / 2);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.track));
            // The check of the password starts below the pointer.
            s.agent.inputReady = false;
            verify(!field.enabled);
            tryVerify(() => Qt.colorEqual(ground.color, Design.Theme.field));
        }
        // Undo does not bring a password back that the dialog cleared, also when the user deleted it before. The checks
        // do not compare the text, because a failure would write it to the log.
        function test_noUndoAfterAClear_data() {
            return [
                {
                    tag: "with text",
                    deleted: false
                },
                {
                    tag: "with no text",
                    deleted: true
                }
            ];
        }
        function test_noUndoAfterAClear(data) {
            const s = scene();
            const field = focusField(s.item);
            for (const key of [Qt.Key_A, Qt.Key_B, Qt.Key_C])
                keyClick(key);
            verify(field.length > 0);
            if (data.deleted) {
                field.selectAll();
                keyClick(Qt.Key_Delete);
                verify(field.length === 0);
            }
            verify(field.canUndo);
            verify(heardText.start(), "accessibility is on");
            s.agent.issuePrompt("Code: ", true);
            verify(!heardText.stop(), "the password stays off the accessibility bus");
            verify(field.length === 0);
            verify(!field.canUndo);
            keyClick(Qt.Key_Z, Qt.ControlModifier);
            verify(field.length === 0);
        }
        // The field has the menu of the design and not the one of Qt. A hidden password does not go to the clipboard.
        function test_theMenuOfThePasswordField() {
            const s = scene();
            const field = child(s.item, "polkitField");
            field.forceActiveFocus();
            field.text = "secret";
            field.selectAll();
            mouseClick(field, 20, field.height / 2, Qt.RightButton);
            const overlay = root.T.Overlay.overlay;
            tryVerify(() => TextMenuChecks.entries(overlay)["Select all"] !== undefined);
            compare(field.T.ContextMenu.menu, null);
            // Escape closes only the menu.
            keyClick(Qt.Key_Escape);
            tryVerify(() => TextMenuChecks.popups(overlay) === 0);
            compare(s.agent.cancels, 0);
            verify(field.text === "secret");
            tryCompare(field, "activeFocus", true);
            mouseClick(field, 20, field.height / 2, Qt.RightButton);
            tryVerify(() => TextMenuChecks.entries(overlay)["Select all"] !== undefined);
            const entries = TextMenuChecks.entries(overlay);
            compare(TextMenuChecks.popups(overlay), 1);
            verify(!entries["Cut"].enabled);
            verify(!entries["Copy"].enabled);
            verify(entries["Delete"].enabled);
            mouseClick(entries["Delete"]);
            verify(field.length === 0);
            tryVerify(() => TextMenuChecks.popups(overlay) === 0);
            tryCompare(field, "activeFocus", true);
            compare(s.agent.cancels, 0);
        }
        // The box is a picture, so its list has a width of its own.
        function test_theListOfTheAccountsShowsWholeNames() {
            const s = scene(promptComponent, {
                identities: ["test-user", "second-test-user"]
            });
            const identity = child(s.item, "polkitIdentity");
            identity.popup.open();
            tryVerify(() => identity.popup.opened && identity.popup.contentItem.itemAtIndex(1) !== null);
            compare(identity.popup.width, 220);
            const row = identity.popup.contentItem.itemAtIndex(1);
            verify(row.text !== "");
            verify(row.contentItem.implicitWidth <= row.availableWidth, "the name is not cut");
            // The names follow the text size of the shell.
            AppearanceStore.setValue("textScale", 100);
            const size = row.font.pixelSize;
            AppearanceStore.setValue("textScale", 115);
            const larger = row.font.pixelSize;
            AppearanceStore.setValue("textScale", 100);
            verify(larger > size, "the size is " + larger);
            identity.popup.close();
        }
        function test_retryRestartsAuthenticationWithoutSendingASecret() {
            const s = scene();
            s.agent.phase = "unavailable";
            s.agent.inputReady = false;
            s.agent.canRetry = true;
            const submit = child(s.item, "polkitSubmit");
            mouseClick(submit);
            tryCompare(s.agent, "retries", 1);
            tryCompare(s.agent, "responses", []);
            tryCompare(submit, "enabled", false);
        }
        function test_tabCycleStaysInsideTheDialog() {
            const s = scene();
            const field = focusField(s.item);
            s.item.password = "ready-to-submit";
            const order = ["polkitReveal", "polkitDetails", "polkitCancel", "polkitSubmit", "polkitField"];
            for (const name of order) {
                keyClick(Qt.Key_Tab);
                tryCompare(child(s.item, name), "activeFocus", true);
            }
            keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
            tryCompare(child(s.item, "polkitSubmit"), "activeFocus", true);
            keyClick(Qt.Key_Tab);
            tryCompare(field, "activeFocus", true);
        }
        function test_multipleIdentitiesJoinTheTabCycleBeforeTheField() {
            const s = scene(promptComponent, {
                identities: ["test-user", "administrator"]
            });
            const field = focusField(s.item);
            s.item.password = "ready-to-submit";
            keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
            tryCompare(child(s.item, "polkitIdentity"), "activeFocus", true);
            keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
            tryCompare(child(s.item, "polkitSubmit"), "activeFocus", true);
            keyClick(Qt.Key_Tab);
            tryCompare(child(s.item, "polkitIdentity"), "activeFocus", true);
            keyClick(Qt.Key_Tab);
            tryCompare(field, "activeFocus", true);
        }
        function test_policyAndPamStringsRemainPlainText() {
            const s = scene(promptComponent, {
                message: "<b>Grant root?</b><img src='http://example.invalid/x.png'>",
                prompt: "<u>Password</u>: ",
                actionId: "<i>org.example.action</i>"
            }, {
                requester: "<em>Requester</em>"
            });
            s.agent.lastError = "<s>Authentication failed</s>";
            for (const name of ["polkitRequester", "polkitDescription", "polkitMessage", "polkitFieldLabel"])
                compare(child(s.item, name).textFormat, Text.PlainText);
            compare(child(s.item, "polkitDescription").text, s.request.message);
            compare(child(s.item, "polkitRequester").text, s.item.requester);
            compare(child(s.item, "polkitMessage").text, s.agent.lastError);
        }
        function test_keyboardLayoutAndCapsLockFollowTheProvider() {
            const s = scene();
            const layout = child(s.item, "polkitKeyboard");
            const caps = child(s.item, "polkitCaps");
            compare(layout.text, "US");
            compare(caps.visible, false);
            verify(layout.Accessible.name.includes("English (US)"));
            s.keyboard.layoutName = "German";
            s.keyboard.layoutCode = "DE";
            s.keyboard.capsLock = true;
            compare(layout.text, "DE");
            compare(caps.visible, true);
            // A keymap can lack the code. The name is better than nothing.
            s.keyboard.layoutCode = "";
            compare(layout.text, "German");
            verify(!layout.Accessible.ignored);
            s.keyboard.layoutCount = 1;
            compare(layout.text, "");
            verify(layout.Accessible.ignored);
            s.keyboard.capsLock = false;
            compare(caps.visible, false);
        }
        // The buttons have the same distance from the field as the other rows.
        function test_theRowsHaveOneDistance() {
            const s = scene();
            waitForRendering(s.item);
            const field = child(s.item, "polkitField").parent;
            const cancel = child(s.item, "polkitCancel");
            fuzzyCompare(cancel.mapToItem(s.item, 0, 0).y - field.mapToItem(s.item, 0, field.height).y, Design.Metrics.gapLoose, 1);
        }
        // Only an error or an answer of the module adds a line.
        function test_theDialogHasNoEmptyLine() {
            const s = scene();
            const message = child(s.item, "polkitMessage");
            const plain = s.item.implicitHeight;
            verify(!message.visible);
            s.agent.lastError = qsTr("Wrong password");
            tryVerify(() => s.item.implicitHeight > plain);
            verify(message.visible);
            s.agent.lastError = "";
            tryCompare(s.item, "implicitHeight", plain);
            s.item.password = "answer";
            s.item.submit();
            waitForRendering(s.item);
            compare(s.item.implicitHeight, plain, "a check adds no line");
            compare(s.agent.responses, ["answer"]);
        }
        function test_aStoppedRequestKeepsTheChoiceOfTheAccount() {
            const s = scene();
            s.request.identities = ["unix-user:first", "unix-user:second"];
            s.agent.inputReady = false;
            s.agent.phase = "unavailable";
            verify(!child(s.item, "polkitField").visible);
            const identity = child(s.item, "polkitIdentity");
            verify(identity.visible && identity.enabled);
            // The dialog moves the focus to Cancel when a request stops.
            tryCompare(child(s.item, "polkitCancel"), "activeFocus", true);
            identity.forceActiveFocus();
            const details = child(s.item, "polkitDetails");
            keyClick(Qt.Key_Tab);
            tryCompare(details, "activeFocus", true);
            keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
            tryCompare(identity, "activeFocus", true);
            keyClick(Qt.Key_Down);
            tryCompare(s.agent, "identitySelections", [1]);
        }
        // With no service to answer to, one line takes the place of the field.
        function test_aStoppedRequestShowsNoField() {
            const s = scene();
            const field = child(s.item, "polkitField");
            verify(field.visible);
            verify(!child(s.item, "polkitLock").visible);
            s.agent.inputReady = false;
            s.agent.canRetry = true;
            s.agent.phase = "unavailable";
            verify(!field.visible);
            verify(child(s.item, "polkitLock").visible);
            compare(child(s.item, "polkitMessage").text, "The authentication service does not answer");
            verify(child(s.item, "polkitSubmit").visible);
            tryCompare(child(s.item, "polkitCancel"), "activeFocus", true);
            s.agent.canRetry = false;
            s.agent.phase = "failed";
            verify(!child(s.item, "polkitSubmit").visible);
            compare(child(s.item, "polkitCancel").text, "Close");
            // A new question brings the field back.
            s.agent.inputReady = true;
            s.agent.phase = "prompt";
            verify(field.visible);
        }
        // The spinner shows a check, and the dialog says only what the user needs.
        function test_theDialogSaysOnlyWhatTheUserNeeds() {
            const s = scene();
            const spinner = child(s.item, "polkitSpinner");
            compare(child(s.item, "polkitMessage").text, "");
            compare(child(s.item, "polkitFieldLabel").text, "Password for test-user");
            verify(!spinner.visible);
            s.item.password = "answer";
            s.item.submit();
            verify(spinner.visible);
            compare(child(s.item, "polkitMessage").text, "");
            s.agent.lastError = "Wrong password";
            verify(!spinner.visible);
            compare(child(s.item, "polkitMessage").text, "Wrong password");
            verify(Qt.colorEqual(child(s.item, "polkitMessage").color, Design.Theme.danger));
            s.agent.lastError = "";
            s.agent.phase = "unavailable";
            verify(child(s.item, "polkitMessage").text.length > 0);
            // A module that asks for a code names it.
            s.agent.issuePrompt("Verification code: ", true);
            compare(child(s.item, "polkitFieldLabel").text, "Verification code for test-user");
        }
        function test_aCheckShowsSuccess() {
            const s = scene();
            const check = child(s.item, "polkitSuccess");
            verify(!check.visible);
            s.agent.phase = "success";
            s.agent.inputReady = false;
            verify(check.visible);
            verify(!child(s.item, "polkitSubmit").visible);
            tryVerify(() => s.item.implicitHeight < 120);
            keyClick(Qt.Key_Escape);
            compare(s.agent.cancels, 1);
        }
        function test_surfaceUsesCenteredCardInsteadOfRequesterGeometry() {
            const s = scene(surfaceComponent);
            const card = child(s.item, "polkitPrompt");
            tryCompare(card, "width", 380);
            compare(s.item.fullScreen, true);
            const origin = card.mapToItem(s.item, 0, 0);
            fuzzyCompare(origin.x + card.width / 2, s.item.width / 2, 1);
            fuzzyCompare(origin.y + card.height / 2, s.item.height * 0.45, 1);
        }
        function test_shortDisplayScrollsLongDetailsAndKeepsActionsVisible() {
            verify(AppearanceStore.setValue("textScale", 115));
            const s = scene(surfaceComponent, {
                message: qsTr("This application needs authorization to update protected system settings. ").repeat(12),
                actionId: "org.example." + "long-policy-identifier-".repeat(18)
            }, {
                width: 800,
                height: 600
            });
            s.agent.requesterProgram = "/usr/libexec/" + "long-program-directory/".repeat(12) + "helper";
            const card = child(s.item, "polkitPrompt");
            const content = child(card, "polkitContent");
            const cancel = child(card, "polkitCancel");
            const submit = child(card, "polkitSubmit");
            tryVerify(() => content.contentHeight > content.height);
            const origin = card.mapToItem(s.item, 0, 0);
            verify(origin.y >= 0);
            verify(origin.y + card.height <= s.item.height);
            const cancelY = cancel.mapToItem(s.item, 0, 0).y;
            const submitY = submit.mapToItem(s.item, 0, 0).y;
            verify(cancelY >= 0 && cancelY + cancel.height <= s.item.height);
            verify(submitY >= 0 && submitY + submit.height <= s.item.height);
            content.contentY = content.contentHeight - content.height;
            const oldContentHeight = content.contentHeight;
            content.contentY = 0;
            mouseClick(child(card, "polkitDetails"));
            tryVerify(() => content.contentHeight > oldContentHeight);
            fuzzyCompare(cancel.mapToItem(s.item, 0, 0).y, cancelY, 1);
            fuzzyCompare(submit.mapToItem(s.item, 0, 0).y, submitY, 1);
            mouseClick(cancel);
            tryCompare(s.agent, "cancels", 1);
        }
        function test_narrowDisplayKeepsTheCardAndActionsWithinTheOutput() {
            const s = scene(surfaceComponent, {}, {
                width: 360,
                height: 640
            });
            const card = child(s.item, "polkitPrompt");
            tryVerify(() => card.width > 0 && card.width < s.item.width);
            for (const control of [card, child(card, "polkitCancel"), child(card, "polkitSubmit")]) {
                const point = control.mapToItem(s.item, 0, 0);
                verify(point.x >= 0 && point.x + control.width <= s.item.width);
                verify(point.y >= 0 && point.y + control.height <= s.item.height);
            }
            mouseClick(child(card, "polkitCancel"));
            tryCompare(s.agent, "cancels", 1);
        }
    }
}
