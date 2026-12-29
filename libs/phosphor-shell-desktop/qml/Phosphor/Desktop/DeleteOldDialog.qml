// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import "texts.js" as Texts

// The question after "Replace", when the disk of the old file has no trash. `deletion` is the data of the question:
// `question`, `label` and `existing`.
//
// It comes for each file on its own, also after an answer for all files. It can come twice for one file, when the old
// file changed while the question was open. Each signal has the number of the question that the user saw. Return and
// Escape keep the old file.
DesktopDialog {
    id: root

    property var deletion: null

    signal deleteRequested(real question)
    signal keepRequested(real question)

    title: !deletion ? "" : Texts.fill(qsTr("Delete the old %1?"), deletion.label)
    text: deletion?.existing?.kind === IconKind.Folder ? qsTr("This disk has no trash, so the old folder cannot come back.") : qsTr("This disk has no trash, so the old file cannot come back.")
    acceptText: qsTr("Delete and replace")
    onRejected: if (deletion)
        keepRequested(deletion.question)
    onAccepted: if (_isCalm && deletion)
        deleteRequested(deletion.question)
    onDeletionChanged: _ask()
}
