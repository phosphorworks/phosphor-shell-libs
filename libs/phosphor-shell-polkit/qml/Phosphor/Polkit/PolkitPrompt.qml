// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Style as Style
import Phosphor.Theme
import Phosphor.Widgets

FocusScope {
    id: root
    objectName: "polkitPrompt"
    property var agent: null
    // Capture this request when opening. A closing card must never act on its successor.
    property var request: null
    property var keyboard: null
    property string requester: ""
    property string requesterProgram: agent && agent.requesterProgram !== undefined ? agent.requesterProgram : ""
    property string resourceText: agent && agent.requesterResource !== undefined ? agent.requesterResource : ""
    property string errorText: agent ? agent.lastError : ""
    property Component decoration: null
    property alias password: passwordField.text
    property bool detailsOpen: false
    property bool errorDismissed: false
    property bool submissionPending: false
    readonly property bool current: !!request && !!agent && agent.activeRequest === request
    readonly property string phase: agent ? agent.phase : "idle"
    readonly property bool inputReady: current && agent.inputReady && !submissionPending
    readonly property bool busy: current && agent.busy
    readonly property bool canRetry: current && agent.canRetry
    readonly property bool success: phase === "success"
    // The request takes no answer now, so a line takes the place of the field.
    readonly property bool stopped: !inputReady && (phase === "unavailable" || phase === "failed")
    readonly property bool hasError: errorText !== "" && !errorDismissed
    readonly property real contentPadding: Design.Metrics.padCard
    readonly property color errorColor: Design.Theme.danger
    readonly property color successColor: Design.Theme.success
    readonly property string message: request ? request.message : ""
    readonly property string actionId: request ? request.actionId : ""
    readonly property string fieldPrompt: {
        const label = request ? String(request.prompt).trim().replace(/:$/, "") : "";
        return label || qsTr("Password");
    }
    readonly property bool echo: !!request && request.echo
    readonly property var identities: request ? request.identities : []
    readonly property int selectedIdentity: request ? request.selectedIdentity : 0
    readonly property string identityName: identities.length > selectedIdentity ? String(identities[selectedIdentity]).replace(/^unix-user:/, "") : qsTr("Administrator")
    readonly property Item firstControl: identityChoice.visible && identityChoice.enabled ? identityChoice : passwordField.enabled ? passwordField.field : detailsButton
    // Only what the user must know or do: the spinner shows a check.
    readonly property string statusText: {
        if (hasError)
            return errorText;
        if (agent && agent.info !== "")
            return agent.info;
        if (phase === "unavailable")
            return qsTr("The authentication service does not answer");
        if (phase === "failed")
            return qsTr("Authentication failed.");
        return "";
    }
    implicitWidth: 380
    implicitHeight: success ? successMark.height + 2 * Design.Metrics.space32 : content.implicitHeight + footer.implicitHeight
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Authentication required")
    Accessible.description: message
    signal submitted
    signal cancelled

    function focusInput(): void {
        if (!current)
            return;
        if (inputReady)
            passwordField.field.forceActiveFocus();
        else
            cancelButton.forceActiveFocus();
    }
    function resetInput(): void {
        if (passwordField)
            passwordField.clear();
        submissionPending = false;
        errorDismissed = false;
    }
    function submit(): void {
        if (!inputReady || passwordField.text.length === 0)
            return;
        const response = passwordField.text;
        passwordField.clear();
        submissionPending = true;
        agent.respond(response);
        submitted();
        focusInput();
    }
    function cancel(): void {
        passwordField.clear();
        if (current)
            agent.cancel();
        cancelled();
    }
    onRequestChanged: {
        resetInput();
        detailsOpen = false;
    }
    onErrorTextChanged: if (errorText !== "") {
        passwordField.clear();
        errorDismissed = false;
    }
    onInputReadyChanged: if (inputReady)
        Qt.callLater(focusInput)
    // The field and the buttons can go, and the keys must stay in the dialog.
    onStoppedChanged: if (stopped)
        Qt.callLater(focusInput)
    onSuccessChanged: if (success)
        successMark.forceActiveFocus()
    Keys.onEscapePressed: cancel()
    Component.onCompleted: Qt.callLater(focusInput)
    Component.onDestruction: passwordField.clear()
    Connections {
        target: root.agent
        function onPromptRequested(prompt: string, echo: bool): void {
            if (!root.current)
                return;
            root.resetInput();
            Qt.callLater(root.focusInput);
        }
    }
    Connections {
        target: root.request
        function onSelectedIdentityChanged(): void {
            root.resetInput();
        }
    }
    component AuthText: Text {
        property real size: Design.Metrics.textLabel
        color: Design.Theme.text
        font.family: Design.Metrics.fontUi
        font.pixelSize: Math.round(size * Appearance.textScale)
        font.weight: Design.Metrics.weightBody
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    // An empty Surface: the decoration takes one plate, and the content
    // stays above it.
    Design.Surface {
        id: ground
        property bool shaderAnchor: true
        anchors.fill: parent
    }
    DecorationSlot {
        anchors.fill: parent
        component: root.decoration
        contentItem: ground
        surfacePath: "shell.phosphor.popout"
        layeredStages: true
    }
    Flickable {
        id: content
        objectName: "polkitContent"
        anchors.top: parent.top
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right
        implicitHeight: body.implicitHeight + topMargin + bottomMargin
        contentWidth: width
        contentHeight: body.implicitHeight
        topMargin: root.contentPadding
        bottomMargin: Design.Metrics.gapLoose
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        function revealFocus(): void {
            const item = root.Window.window ? root.Window.window.activeFocusItem : null;
            if (!item || !root.activeFocus)
                return;
            let ancestor = item;
            while (ancestor && ancestor !== content.contentItem)
                ancestor = ancestor.parent;
            if (!ancestor)
                return;
            const top = item.mapToItem(content.contentItem, 0, 0).y;
            const bottom = top + item.height;
            if (bottom > contentY + height - bottomMargin)
                contentY = bottom - height + bottomMargin;
            if (top < contentY + topMargin)
                contentY = top - topMargin;
        }
        onHeightChanged: Qt.callLater(revealFocus)
        Connections {
            target: root.Window.window
            function onActiveFocusItemChanged(): void {
                Qt.callLater(content.revealFocus);
            }
        }
        ColumnLayout {
            id: body
            x: root.contentPadding
            width: Math.max(0, content.width - 2 * root.contentPadding)
            spacing: Design.Metrics.gapLoose
            // The check takes the place of the form.
            visible: !root.success
            RowLayout {
                Layout.fillWidth: true
                spacing: Design.Metrics.gapLoose
                Rectangle {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    Layout.alignment: Qt.AlignTop
                    radius: Design.Metrics.radiusControl + 2
                    color: Design.Theme.tint(Design.Theme.accent, 0.16)
                    ShellIcon {
                        anchors.centerIn: parent
                        width: 22
                        height: 22
                        isMask: false
                        // Icon names from policies are theme identifiers, never remote URLs.
                        source: root.request && /^[a-zA-Z0-9._-]+$/.test(root.request.iconName) ? root.request.iconName : "security-high"
                        color: Design.Theme.accent
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Design.Metrics.space2
                    // The whole message of the policy: it says what the user approves.
                    AuthText {
                        objectName: "polkitDescription"
                        text: root.message
                        size: Design.Metrics.textHeading
                        font.weight: Design.Metrics.weightStrong
                        Layout.fillWidth: true
                    }
                    AuthText {
                        objectName: "polkitRequester"
                        text: root.requester || qsTr("System service")
                        color: Design.Theme.muted
                        Layout.fillWidth: true
                    }
                }
                Design.IconButton {
                    id: detailsButton
                    objectName: "polkitDetails"
                    Layout.alignment: Qt.AlignTop
                    checkable: true
                    checked: root.detailsOpen
                    iconName: root.detailsOpen ? "chevronUp" : "chevronDown"
                    text: qsTr("Request details")
                    onClicked: root.detailsOpen = !root.detailsOpen
                    KeyNavigation.tab: cancelButton
                    KeyNavigation.backtab: passwordField.enabled ? (passwordField.revealButton.visible ? passwordField.revealButton : passwordField.field) : root.firstControl === identityChoice ? identityChoice : submitButton.enabled ? submitButton : cancelButton
                }
            }
            Rectangle {
                visible: root.resourceText !== ""
                Layout.fillWidth: true
                implicitHeight: Math.max(Design.Metrics.controlHeight + Design.Metrics.space4, resourceLabel.implicitHeight + 2 * Design.Metrics.space8)
                color: Design.Theme.field
                radius: Design.Metrics.radiusControl
                AuthText {
                    id: resourceLabel
                    objectName: "polkitResource"
                    anchors.fill: parent
                    anchors.margins: Design.Metrics.space8
                    anchors.leftMargin: Design.Metrics.space12
                    anchors.rightMargin: Design.Metrics.space12
                    text: root.resourceText
                    verticalAlignment: Text.AlignVCenter
                    font.family: Design.Metrics.fontMono
                    wrapMode: Text.WrapAnywhere
                }
            }
            GridLayout {
                visible: root.detailsOpen
                Layout.fillWidth: true
                columns: 2
                columnSpacing: Design.Metrics.gapLoose
                rowSpacing: Design.Metrics.space4
                AuthText {
                    text: qsTr("Action")
                    color: Design.Theme.muted
                    Layout.alignment: Qt.AlignTop
                }
                AuthText {
                    text: root.actionId
                    font.family: Design.Metrics.fontMono
                    wrapMode: Text.WrapAnywhere
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                AuthText {
                    text: qsTr("Application")
                    color: Design.Theme.muted
                    Layout.alignment: Qt.AlignTop
                }
                AuthText {
                    text: root.requesterProgram || qsTr("Application information unavailable")
                    font.family: root.requesterProgram ? Design.Metrics.fontMono : Design.Metrics.fontUi
                    wrapMode: root.requesterProgram ? Text.WrapAnywhere : Text.Wrap
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
            }
            RowLayout {
                // A different account can still answer a request that stopped.
                visible: !root.stopped || (root.current && root.identities.length > 1)
                Layout.fillWidth: true
                spacing: Design.Metrics.gap
                Design.Avatar {
                    visible: !identityChoice.visible
                    size: Design.Metrics.fieldHeight
                    name: root.identityName
                }
                // With more than one account, the plate opens the list of accounts.
                Style.ComboBox {
                    id: identityChoice
                    objectName: "polkitIdentity"
                    Layout.preferredWidth: Design.Metrics.fieldHeight
                    Layout.preferredHeight: Design.Metrics.fieldHeight
                    visible: root.identities.length > 1
                    enabled: root.current && !root.busy && !root.success
                    model: root.identities.map(identity => String(identity).replace(/^unix-user:/, ""))
                    currentIndex: root.selectedIdentity
                    displayText: root.identityName
                    padding: 0
                    leftPadding: 0
                    rightPadding: 0
                    popup.width: 220
                    // The size of the names in the list.
                    font.pixelSize: Math.round(Design.Metrics.textBody * Appearance.textScale)
                    Accessible.name: qsTr("Authenticate as")
                    onActivated: index => {
                        if (!root.current)
                            return;
                        root.resetInput();
                        root.agent.selectIdentity(index);
                    }
                    KeyNavigation.tab: passwordField.field
                    KeyNavigation.backtab: submitButton.enabled ? submitButton : cancelButton
                    contentItem: Design.Avatar {
                        size: Design.Metrics.fieldHeight
                        name: root.identityName
                        Rectangle {
                            objectName: "polkitIdentityHover"
                            anchors.fill: parent
                            radius: parent.radius
                            color: (identityChoice.enabled && identityChoice.hovered) || identityChoice.popup.visible ? Design.Theme.hover : "transparent"
                            Behavior on color {
                                Design.Tint {}
                            }
                        }
                    }
                    indicator: Rectangle {
                        x: identityChoice.width - width + 3
                        y: identityChoice.height - height + 3
                        width: 16
                        height: 16
                        radius: 8
                        color: Design.Theme.track
                        Design.Icon {
                            anchors.centerIn: parent
                            name: "chevronDown"
                            size: 12
                            color: Design.Theme.text
                        }
                    }
                    background: Item {
                        FocusRing {
                            control: identityChoice
                            controlRadius: Design.Metrics.radiusControl + 2
                        }
                    }
                }
                // A question of the module, such as a code to answer, stays on the
                // screen while the user types. The field names a password itself.
                AuthText {
                    objectName: "polkitPromptText"
                    visible: !root.stopped && root.fieldPrompt.toLowerCase() !== "password" && root.fieldPrompt !== qsTr("Password")
                    text: root.fieldPrompt
                    color: Design.Theme.text
                    Layout.fillWidth: true
                }
                PolkitPasswordField {
                    id: passwordField
                    visible: !root.stopped
                    Layout.fillWidth: true
                    enabled: root.inputReady
                    echo: root.echo
                    label: root.fieldPrompt
                    // The module that asks sets the prompt, for example for a code.
                    placeholder: qsTr("%1 for %2").replace(/%[12]/g, mark => mark === "%1" ? root.fieldPrompt : root.identityName)
                    capsLock: !!root.keyboard && root.keyboard.capsLock
                    invalid: root.hasError
                    nextFocusItem: detailsButton
                    previousFocusItem: identityChoice.visible && identityChoice.enabled ? identityChoice : submitButton.enabled ? submitButton : cancelButton
                    onAccepted: root.submit()
                    onEdited: root.errorDismissed = true
                }
            }
            RowLayout {
                visible: root.statusText !== ""
                Layout.fillWidth: true
                spacing: Design.Metrics.gap
                Design.Icon {
                    objectName: "polkitLock"
                    visible: root.stopped
                    Layout.alignment: Qt.AlignTop
                    name: "lock"
                    color: Design.Theme.warning
                }
                AuthText {
                    objectName: "polkitMessage"
                    text: root.statusText
                    size: root.stopped ? Design.Metrics.textBody : Design.Metrics.textLabel
                    color: root.stopped ? Design.Theme.text : root.hasError ? root.errorColor : Design.Theme.muted
                    Layout.fillWidth: true
                    Accessible.role: Accessible.StaticText
                }
            }
        }
    }
    Rectangle {
        id: successMark
        objectName: "polkitSuccess"
        anchors.centerIn: parent
        visible: root.success
        width: 44
        height: 44
        radius: 22
        color: root.successColor
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Authenticated")
        Design.Icon {
            anchors.centerIn: parent
            name: "check"
            color: Design.Theme.ink
        }
    }
    Item {
        id: footer
        visible: !root.success
        anchors.bottom: parent.bottom
        width: parent.width
        implicitHeight: actions.implicitHeight + root.contentPadding
        height: implicitHeight
        RowLayout {
            id: actions
            anchors.fill: parent
            anchors.leftMargin: root.contentPadding
            anchors.rightMargin: root.contentPadding
            anchors.bottomMargin: root.contentPadding
            spacing: Design.Metrics.gap
            // With one layout there is nothing to mix up.
            Design.Icon {
                name: "keyboard"
                color: Design.Theme.muted
                visible: layout.text !== ""
            }
            AuthText {
                id: layout
                objectName: "polkitKeyboard"
                text: root.keyboard && root.keyboard.layoutCount > 1 ? root.keyboard.layoutCode || root.keyboard.layoutName : ""
                color: Design.Theme.muted
                font.family: Design.Metrics.fontMono
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
                Layout.fillWidth: true
                Accessible.ignored: text === ""
                Accessible.name: qsTr("Keyboard layout") + ": " + (root.keyboard?.layoutName ?? "")
            }
            Design.Spinner {
                objectName: "polkitSpinner"
                visible: root.busy && !root.hasError
                Accessible.role: Accessible.StaticText
                Accessible.name: root.phase === "starting" ? qsTr("Preparing authentication…") : qsTr("Checking your credentials…")
            }
            PolkitAction {
                id: cancelButton
                objectName: "polkitCancel"
                text: root.phase === "failed" ? qsTr("Close") : qsTr("Cancel")
                Layout.minimumWidth: 0
                onClicked: root.cancel()
                KeyNavigation.tab: submitButton.enabled ? submitButton : root.firstControl
                KeyNavigation.backtab: detailsButton
            }
            PolkitAction {
                id: submitButton
                objectName: "polkitSubmit"
                primary: true
                visible: !root.stopped || root.canRetry
                text: root.canRetry ? qsTr("Try again") : qsTr("Authenticate")
                Layout.minimumWidth: 0
                enabled: root.canRetry || (root.inputReady && passwordField.text.length > 0)
                onClicked: {
                    if (root.canRetry) {
                        root.resetInput();
                        root.agent.retry();
                    } else
                        root.submit();
                }
                KeyNavigation.tab: root.firstControl
                KeyNavigation.backtab: cancelButton
            }
        }
    }
}
