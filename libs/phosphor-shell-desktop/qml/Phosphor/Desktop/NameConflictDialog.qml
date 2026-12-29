// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import Phosphor.Design
import "texts.js" as Texts

// The question about a name that is taken. `conflict` is the data of the question, as
// `FileConflict` of phosphor-service-files: `question`, `label`, `existing`, `incoming` and `others`. Each file has
// `place`, `kind`, `isSymlink`, `size`, `modified` and `isNewer`.
//
// Escape is "Skip" and Return is "Keep both". The two change no file that is there. Each signal has the number of the
// question that the user saw. `forAll` is the switch for the next files, which is off in each new question.
//
//   NameConflictDialog {
//       anchors.centerIn: parent
//       conflict: root.conflict
//       onKeepBothRequested: (question, forAll) => root.keepBoth(question, forAll)
//   }
DesktopDialog {
    id: root

    property var conflict: null
    // False for a name in another folder than that of the desktop.
    property bool onDesktop: true
    // "Replace" is possible.
    property bool canReplace: false

    signal skipRequested(real question, bool forAll)
    signal keepBothRequested(real question, bool forAll)
    signal replaceRequested(real question, bool forAll)

    readonly property real _others: conflict?.others ?? 0

    function _card(file: var): var {
        return {
            "place": file.place,
            "size": file.isSymlink === true ? qsTr("Link") : file.kind === IconKind.Folder ? qsTr("Folder") : Texts.size(file.size),
            "time": Texts.time(file.modified),
            "newer": file.isNewer === true
        };
    }

    width: 460
    title: !conflict ? "" : onDesktop ? Texts.fill(qsTr("%1 is already on the desktop"), conflict.label) : Texts.fill(qsTr("%1 is already in %2"), conflict.label, conflict.existing.place)
    extraText: canReplace ? qsTr("Replace") : ""
    rejectText: qsTr("Skip")
    acceptText: qsTr("Keep both")
    defaultAnswer: "accept"
    onRejected: if (conflict)
        skipRequested(conflict.question, next.checked)
    onAccepted: if (conflict)
        keepBothRequested(conflict.question, next.checked)
    onExtraClicked: if (_isCalm && conflict)
        replaceRequested(conflict.question, next.checked)
    onConflictChanged: {
        next.checked = false;
        _ask();
    }

    FileConflict {
        width: parent.width
        files: !root.conflict ? [] : [root._card(root.conflict.existing), root._card(root.conflict.incoming)]
    }

    SettingGroup {
        width: parent.width
        visible: root._others > 0

        SwitchRow {
            id: next

            label: root._others === 1 ? qsTr("The same for the next file") : qsTr("The same for the next %n files", "", root._others)
        }
    }
}
