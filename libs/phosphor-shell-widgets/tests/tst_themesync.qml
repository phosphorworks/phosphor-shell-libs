// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// ThemeSync gives the shell the focus of Phosphor.Design, and the focus
// choice of the user reaches it.
import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

TestCase {
    id: testCase
    name: "ThemeSync"

    Component {
        id: syncComponent
        ThemeSync {}
    }

    function cleanup() {
        AppearanceStore.setValue("focusStop", -1);
    }

    function test_theFocusChoiceReachesTheShell() {
        createTemporaryObject(syncComponent, testCase);
        verify(Qt.colorEqual(Appearance.focus, Design.Theme.focus));
        verify(Qt.colorEqual(Appearance.target, Design.Theme.target));
        compare(Design.Theme.palette, AppearanceStore.roles);
        const auto = Qt.color(Appearance.focus.toString());
        verify(AppearanceStore.setValue("focusStop", 2));
        compare(Design.Theme.focusStop, 2);
        verify(Qt.colorEqual(Appearance.focus, Design.Theme.focus));
        verify(!Qt.colorEqual(Appearance.focus, auto), "the focus choice changes the focus of the shell");
    }

    // The holder of the store is the source of the colors: the theme does
    // not follow a desktop shell while it holds one.
    function test_theHolderOfTheStoreDoesNotFollowTheDesktop() {
        // The default of a host with no ThemeSync. A ThemeSync of an earlier
        // test keeps its values after it goes, as a Binding does.
        Design.Theme.followDesktop = true;
        createTemporaryObject(syncComponent, testCase);
        verify(!Design.Theme.followDesktop);
    }

    // The reduced motion of the host reaches both motion singletons.
    function test_theReducedMotionOfTheHostReachesBothThemes() {
        verify(AppearanceStore.setValue("motion", true));
        const sync = createTemporaryObject(syncComponent, testCase);
        verify(!Motion.reducedMotion);
        verify(!Design.Motion.reduced);
        sync.reducedMotion = true;
        verify(Motion.reducedMotion);
        verify(Design.Motion.reduced);
        sync.reducedMotion = false;
    }
}
