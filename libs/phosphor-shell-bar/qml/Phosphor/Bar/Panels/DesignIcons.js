// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
.pragma library

// The icon of Phosphor.Design for the icon name that a service gives, for
// example "audio-headphones" of BlueZ. The first part of a name that matches
// gives the icon, so the order goes from the special name to the general one.
const parts = [
    ["headphone", "headphones"],
    ["headset", "headphones"],
    ["keyboard", "keyboard"],
    ["mouse", "mouse"],
    ["tablet", "mouse"],
    ["touchpad", "mouse"],
    ["gaming", "game"],
    ["joystick", "game"],
    ["gamepad", "game"],
    ["microphone", "microphone"],
    ["input-audio", "microphone"],
    ["phone", "phone"],
    // Not a part of "update".
    [/\bpda\b/, "phone"],
    ["camera", "camera"],
    ["video-display", "screen"],
    ["hdmi", "screen"],
    ["monitor", "screen"],
    ["computer", "screen"],
    ["laptop", "screen"],
    ["speaker", "volume"],
    ["audio-card", "volume"],
    ["battery", "battery"],
    ["firefox", "globe"],
    ["chrom", "globe"],
    ["browser", "globe"],
    ["chat", "chat"],
    ["discord", "chat"],
    ["terminal", "terminal"]
];

function named(name, fallback) {
    const key = String(name || "").toLowerCase();
    const match = parts.find(part => key.search(part[0]) >= 0);
    return match ? match[1] : fallback;
}
