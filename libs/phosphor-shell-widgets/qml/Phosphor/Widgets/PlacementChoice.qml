// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import Phosphor.Design as Design

// The choice of the placement mode of a map. With placement off, no mode is on.
Design.Segmented {
    id: root

    // Duck-typed: a PlacementMapScreen.
    property var map: null
    readonly property var _defaultOptions: [
        {
            "value": "snapping",
            "text": qsTr("Snapping")
        },
        {
            "value": "autotile",
            "text": qsTr("Tiling")
        },
        {
            "value": "scrolling",
            "text": qsTr("Scrolling")
        }
    ]
    readonly property string current: map ? (typeof map.modeId === "string" ? _canonicalId(map.modeId) : _legacyIntToId(map.mode)) : ""
    readonly property string _refusedModeId: map ? (typeof map.refusedModeId === "string" ? _canonicalId(map.refusedModeId) : _legacyIntToId(map.refusedMode)) : ""
    // Why the placement service refused the last choice. The owner shows it near the choice.
    readonly property string refusal: refusalText(map?.modeFault ?? "", _refusedModeId)

    function _legacyIntToId(mode: var): string {
        if (mode === 0)
            return "snapping";
        if (mode === 1)
            return "autotile";
        if (mode === 2)
            return "scrolling";
        return "";
    }

    function _legacyIdToInt(modeId: string): int {
        switch (modeId) {
        case "snapping":
            return 0;
        case "autotile":
        case "tiling":
            return 1;
        case "scrolling":
            return 2;
        default:
            return -1;
        }
    }

    function _canonicalId(mode: var): string {
        if (typeof mode === "string") {
            const lower = mode.trim().toLowerCase();
            if (lower === "" || lower === "off" || lower === "none")
                return "";
            return lower === "tiling" ? "autotile" : lower;
        }
        return _legacyIntToId(mode);
    }

    function refusalText(fault: string, modeId: var): string {
        const id = _canonicalId(modeId);
        const optionName = options.find(option => option.value === id)?.text ?? "";
        const descriptorName = id !== "" && typeof map?.modeDescriptorFor === "function" ? String(map.modeDescriptorFor(id)?.name ?? "") : "";
        const fallbackName = _defaultOptions.find(option => option.value === id)?.text ?? "";
        const name = optionName || descriptorName || fallbackName || qsTr("Placement");
        switch (fault) {
        case "":
            return "";
        case "mode_off":
            return qsTr("%1 is off in the settings").arg(name);
        case "screen_off":
            return qsTr("%1 is off for this screen").arg(name);
        case "activity_off":
            return qsTr("%1 is off for this activity").arg(name);
        case "mode_rule":
            return qsTr("A rule sets the mode");
        case "no_layout":
            return qsTr("No layout for this mode");
        case "mode_unavailable":
            return qsTr("%1 is not available").arg(name);
        default:
            return qsTr("Could not save the mode");
        }
    }

    label: qsTr("Placement")
    visible: options.length > 0
    enabled: options.length > 0
    activeFocusOnTab: options.length > 0
    options: {
        if (map && map.modesKnown === true) {
            const loaded = Array.from(map.availableModes ?? []);
            return loaded.filter(entry => entry && String(entry.id ?? "") !== "").map(entry => ({
                        "value": _canonicalId(String(entry.id)),
                        "text": String(entry.name || entry.id)
                    })).filter(option => option.value !== "");
        }
        return _defaultOptions;
    }
    value: current
    Accessible.description: {
        if (current === "")
            return qsTr("Placement off");
        return options.find(option => option.value === current)?.text || String(map?.modeDescriptorFor?.(current)?.name || map?.modeDescriptor?.name || current);
    }
    onPicked: next => {
        // The press replaced the binding, and the placement service can refuse the change.
        value = Qt.binding(() => root.current);
        if (typeof map?.setPlacementModeId === "function")
            map.setPlacementModeId(String(next));
        else if (typeof map?.setPlacementMode === "function")
            map.setPlacementMode(_legacyIdToInt(String(next)));
    }
}
