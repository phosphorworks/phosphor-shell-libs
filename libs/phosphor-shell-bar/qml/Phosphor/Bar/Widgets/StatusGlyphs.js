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
        return "moon";
    case "focus":
        return entry.off ? "bell" : "bellOff";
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
    return !!entry.off && ["bluetooth", "nightlight", "airplane"].includes(entry.id);
}
