// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

import QtQuick
import QtTest
import Phosphor.Design as Design
import Phosphor.Widgets

TestCase {
    id: testCase

    name: "NotificationIcon"
    when: windowShown
    visible: true
    width: 120
    height: 120

    Component {
        id: iconComp

        NotificationIcon {}
    }

    function icon(source: string): Item {
        const item = createTemporaryObject(iconComp, testCase, {
            "source": source,
            "color": "#ff0000"
        });
        verify(waitForRendering(item));
        return item;
    }

    // The width and the height of what the icon draws.
    function ink(item: Item): size {
        const image = grabImage(item);
        let left = image.width, top = image.height, right = -1, bottom = -1;
        for (let y = 0; y < image.height; ++y) {
            for (let x = 0; x < image.width; ++x) {
                if (image.red(x, y) - image.blue(x, y) < 80)
                    continue;
                left = Math.min(left, x);
                right = Math.max(right, x);
                top = Math.min(top, y);
                bottom = Math.max(bottom, y);
            }
        }
        return Qt.size(right - left + 1, bottom - top + 1);
    }

    function test_a_known_name_is_an_icon_of_the_design() {
        const names = IconNames._names;
        for (const name in names)
            verify(Design.Icons.has(names[name]), name);
        compare(icon("drive-harddisk").glyph, "disk");
        compare(icon("drive-harddisk-symbolic").glyph, "disk");
        compare(icon("internet-chat").glyph, "chat");
        compare(icon("dialog-error").glyph, "error");
        compare(IconNames.ofDesign("toString"), "");
    }

    function test_no_icon_shows_the_fallback() {
        const item = icon("");
        compare(item.glyph, "bell");
        item.fallback = "warning";
        compare(item.glyph, "warning");
        item.source = "org.example.missing-icon";
        tryCompare(item, "glyph", "warning");
    }

    // A picture fills its box. It is smaller than the box of a drawing, so both look the same size.
    function test_a_picture_is_smaller_than_its_box() {
        const picture = icon(Qt.resolvedUrl("full-box.svg").toString());
        tryCompare(picture, "glyph", "");
        tryVerify(() => ink(picture).width > 0);
        compare(ink(picture), Qt.size(Design.Metrics.iconSmall, Design.Metrics.iconSmall));
    }

    function test_a_drawing_has_the_size_of_the_design() {
        const disk = ink(icon("drive-harddisk"));
        verify(disk.width > 0 && disk.width <= 15, "disk is " + disk.width);
        verify(disk.height > 0 && disk.height <= 13, "disk is " + disk.height);
    }
}
