// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
.pragma library

// The icon of the set for each status indicator. The entry has an icon name of
// the desktop theme, which tells the strength or the level.
function glyph(entry) {
    const name = String(entry.iconName || "");
    switch (entry.id) {
    case "wifi":
        return entry.off ? "wifiOff" : "wifi";
    case "audio":
        return entry.off || name.includes("muted") ? "volumeMute" : name.includes("low") ? "volumeLow" : "volume";
    case "bluetooth":
        return "bluetooth";
    case "battery":
        return name.includes("charging") ? "batteryCharging" : "battery";
    case "microphone":
        return entry.off ? "micOff" : "microphone";
    case "nightlight":
        return "bulb";
    case "focus":
        return "bellOff";
    case "awake":
        return "cup";
    case "airplane":
        return "airplane";
    case "power":
        return "bolt";
    default:
        return "tune";
    }
}

// The set has no picture for the off state of these, so the icon is dim.
function dim(entry) {
    return !!entry.off && ["bluetooth", "nightlight", "focus", "awake", "airplane"].includes(entry.id);
}

// The icons of the status chip of one bar: `shown`, `overflow` (behind "more") and `told`, which
// also has the icon that gave its place. `bell` tells where the bell of the notification chip is:
// "shown", "none" when the bar does not have that chip, or "crowded" when the chip has no room.
//
// The bell shows that do not disturb is on. When the setting of that icon is "When on", the status
// chip has it only with no bell. The controller puts it in `shownIcons`, and its limit does not count it.
//
// In a crowded bar the status chip keeps its width, because a different width can hide or show
// other chips, and the bell with them. Another icon then gives its place: the last one that does
// not need attention, and the battery only after the others. When all need attention, a microphone
// in use stays before a low battery. Keep awake is the last one to go while it is on, because it
// tells why the screen does not lock. `heldPercent` is the text of a battery that gave its place,
// and its room stays.
function chipIcons(controller, bell) {
    const shown = controller ? Array.from(controller.shownIcons ?? []) : [];
    const overflow = controller ? Array.from(controller.overflowIcons ?? []) : [];
    const result = (icons, behind, given) => ({
                shown: icons,
                overflow: behind,
                told: icons.concat(given, behind)
            });
    const isState = entry => entry.id === "focus" && entry.visibility === "auto";
    const others = shown.filter(entry => !isState(entry));
    const rest = others.filter(entry => entry.id !== "awake" || entry.off);
    const movable = rest.length > 0 ? rest : others;
    if (bell === "shown")
        return result(others, overflow, []);
    if (bell !== "crowded" || others.length === shown.length || others.length === 0)
        return result(shown, overflow, []);
    // The last icon that `test` accepts.
    const last = test => movable.filter(test).pop();
    const given = last(entry => !entry.attention && entry.id !== "battery") ?? last(entry => !entry.attention) ?? last(entry => entry.id !== "microphone") ?? movable[0];
    const icons = shown.filter(entry => entry.id !== given.id).map(entry => isState(entry) && given.id === "battery" ? Object.assign({}, entry, {
            heldPercent: given.percent
        }) : entry);
    // When the chip has "more" already, the icon goes there.
    return overflow.length > 0 ? result(icons, [given].concat(overflow), []) : result(icons, overflow, [given]);
}
