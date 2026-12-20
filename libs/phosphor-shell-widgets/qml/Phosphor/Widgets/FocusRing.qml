// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Phosphor.Widgets.FocusRing, the keyboard focus of a filled control.
//
// A fill can be the focus color (a chosen swatch, a switch that is on, a
// checked box), so the ring never reuses the border of the fill. It is a
// 2 px ring in the focus role (Appearance.focus) outside the control, with
// a 2 px gap of the ground between them: the geometry of the FocusRing of
// Phosphor.Design, in the focus role of the shell. Put it in the control's
// background. It shows while `control` has visual focus.
//
//   FocusRing { control: root; controlRadius: parent.radius }
import QtQuick
import Phosphor.Design as Design
import Phosphor.Theme

Rectangle {
    // The control whose keyboard focus the ring shows.
    property Item control: parent
    // The radius of the control. The ring follows it at its own distance.
    property real controlRadius: 0
    anchors.fill: parent
    anchors.margins: -Design.Metrics.focusOffset
    radius: controlRadius > 0 ? controlRadius + Design.Metrics.focusOffset : 0
    color: "transparent"
    border.width: Design.Metrics.focusWidth
    border.color: Appearance.focus
    visible: control !== null && control.visualFocus === true
}
