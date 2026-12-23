// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtTest
import Phosphor.Widgets

// The edge checks need effects, so they run with a GPU API only, for example
// OpenGL in Xvfb. The software renderer must show the content with square corners.
TestCase {
    id: testCase
    readonly property bool effects: GraphicsInfo.api !== GraphicsInfo.Software
    name: "RoundClip"
    when: windowShown
    visible: true
    width: 300
    height: 200
    Component {
        id: clipComponent
        Rectangle {
            property alias active: clip.active
            property alias clip: clip
            property alias clipScale: clip.scale
            width: 120
            height: 80
            color: "white"
            RoundClip {
                id: clip
                anchors.fill: parent
                radius: 20
                transformOrigin: Item.TopLeft
                Rectangle {
                    anchors.fill: parent
                    color: "red"
                }
            }
        }
    }
    Component {
        id: mediaComponent
        MediaCard {
            width: 260
            player: QtObject {
                property string trackTitle: "Title"
                property string trackArtist: "Artist"
                property string trackAlbum: ""
                property string identity: "Player"
                property bool canControl: true
                property bool isPlaying: false
                property bool canPause: false
                property bool canPlay: false
                property url trackArtUrl: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='64' height='64'%3E%3Crect width='64' height='64' fill='%23f00'/%3E%3C/svg%3E"
            }
        }
    }
    // The part of the pixel (x, y) that a corner of this radius covers.
    function coverage(x: int, y: int, radius: real): real {
        let inside = 0;
        for (let i = 0; i < 8; ++i)
            for (let j = 0; j < 8; ++j)
                inside += Math.hypot(radius - x - (i + 0.5) / 8, radius - y - (j + 0.5) / 8) <= radius ? 1 : 0;
        return inside / 64;
    }
    // The mean difference between the content in an edge pixel and its coverage.
    // `ground` is the blue channel below the corner, and the content has 0.
    function edgeError(item: Item, radius: real, ground: real): real {
        const shot = grabImage(item);
        if (shot.width !== item.width)
            skip("The check reads the pixels at a scale of 1.");
        let count = 0, error = 0;
        for (let y = 0; y < radius; ++y) {
            for (let x = 0; x < radius; ++x) {
                const inside = coverage(x, y, radius);
                if (inside > 0 && inside < 1) {
                    ++count;
                    const color = shot.pixel(x, y);
                    error += Math.abs((color.b - ground) / (0 - ground) - inside);
                }
            }
        }
        return error / count;
    }
    function test_theContentShowsWithEachRenderer() {
        const item = createTemporaryObject(clipComponent, testCase);
        verify(Qt.colorEqual(grabImage(item).pixel(60, 40), "red"));
        item.active = false;
        verify(Qt.colorEqual(grabImage(item).pixel(60, 40), "red"));
        verify(Qt.colorEqual(grabImage(item).pixel(0, 0), "red"), "no mask cuts the content");
    }
    // This check needs no GPU API, so it also runs offscreen.
    function test_theMaskKeepsTheCoverageOfTheEdge() {
        const item = createTemporaryObject(clipComponent, testCase);
        const effect = createTemporaryObject(item.clip.layer.effect, item);
        verify(effect.maskEnabled);
        compare(effect.maskThresholdMin, 0.5);
        compare(effect.maskSpreadAtMin, 1);
        verify(effect.maskSource.layer.smooth, "a scaled mask has a smooth edge");
    }
    function test_theEdgeIsSmoothAtTheRadius() {
        if (!effects)
            skip("The software renderer has no effects.");
        const item = createTemporaryObject(clipComponent, testCase);
        const error = edgeError(item, 20, 1);
        verify(error < 0.1, "mean error of an edge pixel: " + error);
        // A press makes a control smaller.
        item.clipScale = 0.94;
        const scaled = edgeError(item, 20 * 0.94, 1);
        console.info("mean error of an edge pixel:", error, "scaled:", scaled);
        verify(scaled < 0.1, "mean error of an edge pixel of a scaled item: " + scaled);
    }
    function test_theCoverOfTheMediaCardShowsAndIsRound() {
        const card = createTemporaryObject(mediaComponent, testCase);
        let cover = null;
        const find = item => {
            for (const child of item.children) {
                if (child instanceof Image && String(child.source) === String(card.player.trackArtUrl))
                    cover = child;
                find(child);
            }
        };
        find(card);
        verify(cover);
        tryCompare(cover, "status", Image.Ready);
        let shot = null, at = null;
        tryVerify(() => {
            waitForItemPolished(card);
            at = cover.mapToItem(card, 0, 0);
            shot = grabImage(card);
            return Qt.colorEqual(shot.pixel(Math.round(at.x) + 25, Math.round(at.y) + 25), "red");
        }, 5000, "the cover shows");
        if (!effects || shot.width !== card.width)
            skip("The check needs effects and a scale of 1.");
        // The corner of radius 7 covers a small part of this pixel.
        const corner = shot.pixel(Math.round(at.x), Math.round(at.y) + 3);
        verify(coverage(0, 3, 7) < 0.3);
        verify(corner.r < 0.5, "the corner shows the card: " + corner);
    }
}
