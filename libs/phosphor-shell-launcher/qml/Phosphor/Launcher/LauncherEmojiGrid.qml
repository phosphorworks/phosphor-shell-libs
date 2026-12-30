// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Phosphor.Design as Design
import Phosphor.Theme
import Phosphor.Widgets

Item {
    id: root

    required property QtObject provider
    property string query: ""
    property string category: "recent"
    property int currentIndex: 0
    property bool copied: false
    property int columns: 8

    signal emojiActivated(string glyph, string name, bool keepOpen)

    readonly property int safeColumns: Math.max(1, columns)
    readonly property string searchTerm: {
        const trimmed = query.trim();
        const body = trimmed.startsWith(":") ? trimmed.replace(/^:+/, "").trim() : trimmed;
        return body.endsWith(":") && body.length > 1 ? body.slice(0, -1).trim() : body;
    }
    readonly property bool searching: searchTerm.length > 0
    readonly property int providerTone: provider ? provider.tone : 0
    readonly property var categoryModel: provider && provider.categories ? provider.categories : []
    readonly property var recentRowItems: visible && provider && provider.recentItems ? provider.recentItems.slice(0, safeColumns) : []
    readonly property bool showRecentRow: !searching && category === "recent" && recentRowItems.length > 0
    readonly property int recentCount: showRecentRow ? recentRowItems.length : 0
    readonly property var browseItems: {
        // Re-evaluate when provider tone changes so glyph strings update.
        const _toneDep = providerTone;
        if (!visible || !provider || searching)
            return [];
        const target = category === "recent" ? "smileys" : category;
        return provider.itemsForCategory(target) ?? [];
    }
    readonly property var searchMatches: visible && provider && provider.searchItems ? provider.searchItems : []
    readonly property var gridItems: visible ? (searching ? searchMatches : browseItems) : []
    readonly property int totalItems: recentCount + gridItems.length
    readonly property var selectedEntry: {
        if (totalItems <= 0)
            return null;
        const clamped = Math.max(0, Math.min(currentIndex, totalItems - 1));
        if (clamped < recentCount)
            return recentRowItems[clamped] ?? null;
        return gridItems[clamped - recentCount] ?? null;
    }
    readonly property bool selectedSupportsSkinTone: selectedEntry !== null && selectedEntry.supportsSkinTone === true
    readonly property string activeCategoryName: {
        if (category === "recent")
            return qsTr("Smileys");
        for (let i = 0; i < categoryModel.length; ++i) {
            if (categoryModel[i] && categoryModel[i].id === category)
                return categoryModel[i].name ?? "";
        }
        return "";
    }
    readonly property int cellHeight: Appearance.compact ? 38 : 44
    readonly property list<string> toneNames: [qsTr("Default tone"), qsTr("Light tone"), qsTr("Medium-light tone"), qsTr("Medium tone"), qsTr("Medium-dark tone"), qsTr("Dark tone")]
    readonly property color successFill: Qt.alpha(Appearance.success, 0.2)
    readonly property color successText: Appearance.success

    function resetBrowse(): void {
        category = "recent";
        currentIndex = 0;
        copied = false;
        gridView.contentY = gridView.originY;
    }

    function selectCategory(categoryId: string): void {
        category = categoryId;
        currentIndex = 0;
        copied = false;
        gridView.contentY = gridView.originY;
    }

    function ensureCurrentVisible(): void {
        if (totalItems <= 0)
            return;
        if (currentIndex < recentCount) {
            gridView.contentY = gridView.originY;
        } else {
            const gridIdx = currentIndex - recentCount;
            if (gridIdx >= 0 && gridIdx < gridItems.length)
                gridView.positionViewAtIndex(gridIdx, GridView.Contain);
        }
    }

    function moveHorizontal(delta: int): void {
        if (totalItems <= 0)
            return;
        currentIndex = Math.max(0, Math.min(totalItems - 1, currentIndex + delta));
        copied = false;
        ensureCurrentVisible();
    }

    function moveVertical(rowDelta: int): void {
        if (totalItems <= 0)
            return;
        if (showRecentRow) {
            if (rowDelta > 0 && currentIndex < recentCount) {
                const col = currentIndex;
                currentIndex = Math.min(totalItems - 1, recentCount + col);
                copied = false;
                ensureCurrentVisible();
                return;
            }
            if (rowDelta < 0 && currentIndex >= recentCount && currentIndex < recentCount + safeColumns) {
                const col = currentIndex - recentCount;
                currentIndex = Math.min(recentCount - 1, col);
                copied = false;
                ensureCurrentVisible();
                return;
            }
        }
        const next = currentIndex + rowDelta * safeColumns;
        currentIndex = Math.max(0, Math.min(totalItems - 1, next));
        copied = false;
        ensureCurrentVisible();
    }

    function activateEntry(entry: var, keepOpen: bool): bool {
        if (!provider || !entry)
            return false;
        const prevRecent = recentCount;
        const wasInRecent = currentIndex < prevRecent;
        const glyph = entry.glyph ?? "";
        const name = entry.name ?? "";
        if (!provider.copyEmoji(entry.id))
            return false;
        if (showRecentRow)
            currentIndex = wasInRecent ? 0 : currentIndex + (recentCount - prevRecent);
        copied = true;
        emojiActivated(glyph, name, keepOpen);
        return true;
    }

    function activateCurrent(keepOpen: bool): bool {
        return activateEntry(selectedEntry, keepOpen);
    }

    function cycleTone(): bool {
        if (!provider || !selectedSupportsSkinTone)
            return false;
        provider.cycleTone();
        copied = false;
        return true;
    }

    onProviderToneChanged: Qt.callLater(ensureCurrentVisible)

    onQueryChanged: {
        currentIndex = 0;
        copied = false;
        gridView.contentY = gridView.originY;
    }

    onTotalItemsChanged: {
        if (totalItems <= 0)
            currentIndex = 0;
        else if (currentIndex >= totalItems)
            currentIndex = totalItems - 1;
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Tokens.spacing_s

        // 9-category strip in browse mode. Hidden while typing a search query.
        RowLayout {
            id: categoryStrip

            objectName: "emojiCategoryBar"
            visible: !root.searching
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: visible ? 34 : 0
            Layout.maximumHeight: visible ? 34 : 0
            spacing: 2

            Repeater {
                model: root.categoryModel

                AbstractButton {
                    id: catTab

                    required property var modelData
                    readonly property string categoryId: modelData ? (modelData.id ?? "") : ""
                    readonly property bool active: categoryId === root.category

                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    // No keyboard: the search field keeps it.
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: true
                    Accessible.name: modelData ? (modelData.name ?? "") : ""
                    Accessible.selected: active
                    onClicked: if (categoryId.length > 0)
                        root.selectCategory(categoryId)

                    background: Rectangle {
                        radius: Math.min(8, Appearance.radius * 0.5)
                        color: catTab.active ? Qt.tint(Appearance.recess, Qt.alpha(Appearance.accent, 0.22)) : "transparent"

                        HoverCover {
                            objectName: "emojiCategoryHover"
                            radius: parent.radius
                            shown: catTab.enabled && catTab.hovered && !catTab.active
                        }
                    }

                    contentItem: Text {
                        // No weight: an emoji has none.
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: catTab.modelData ? (catTab.modelData.glyph ?? "") : ""
                        renderType: Text.NativeRendering
                        opacity: catTab.active ? 1.0 : catTab.hovered ? 0.9 : 0.6
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Math.round(16 * Design.Metrics.textScale)
                    }
                }
            }
        }

        // Scrollable 8-column grid (browse or fuzzy search) and no-match state.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridView {
                id: gridView

                objectName: "emojiGridView"
                anchors.fill: parent
                visible: root.totalItems > 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                cellWidth: Math.max(1, Math.floor(width / root.safeColumns))
                cellHeight: root.cellHeight
                model: root.gridItems
                ScrollBar.vertical: ScrollBar {}
                onOriginYChanged: {
                    if (root.currentIndex <= root.recentCount)
                        contentY = originY;
                }

                header: Column {
                    width: gridView.width
                    spacing: Tokens.spacing_xs
                    visible: !root.searching && (root.showRecentRow || root.gridItems.length > 0)

                    Text {
                        visible: root.showRecentRow
                        leftPadding: Tokens.spacing_xs
                        topPadding: Tokens.spacing_xxs
                        text: qsTr("Recent")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightStrong
                    }

                    Grid {
                        objectName: "emojiRecentGrid"
                        visible: root.showRecentRow
                        width: parent.width
                        columns: root.safeColumns

                        Repeater {
                            model: root.showRecentRow ? root.recentRowItems : []

                            AbstractButton {
                                id: recentCell

                                required property int index
                                required property var modelData
                                readonly property bool isCurrent: index === root.currentIndex

                                width: gridView.cellWidth
                                height: root.cellHeight
                                // No keyboard: the search field keeps it.
                                focusPolicy: Qt.NoFocus
                                hoverEnabled: true
                                Accessible.role: Accessible.ListItem
                                Accessible.name: modelData ? (modelData.name ?? "") : ""
                                Accessible.selected: isCurrent

                                onHoveredChanged: {
                                    if (hovered) {
                                        root.currentIndex = index;
                                        root.copied = false;
                                    }
                                }
                                onClicked: {
                                    root.currentIndex = index;
                                    root.activateEntry(modelData, false);
                                }

                                background: Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    radius: Math.min(8, Appearance.radius * 0.5)
                                    color: recentCell.isCurrent ? Qt.tint(Appearance.recess, Qt.alpha(Appearance.accent, 0.22)) : "transparent"

                                    HoverCover {
                                        radius: parent.radius
                                        shown: recentCell.enabled && recentCell.hovered && !recentCell.isCurrent
                                    }
                                }

                                contentItem: Text {
                                    // No weight: an emoji has none.
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: recentCell.modelData ? (recentCell.modelData.glyph ?? "") : ""
                                    renderType: Text.NativeRendering
                                    font.family: Tokens.font_family_ui
                                    font.pixelSize: Math.round(22 * Design.Metrics.textScale)
                                }
                            }
                        }
                    }

                    Text {
                        visible: !root.searching && root.gridItems.length > 0
                        leftPadding: Tokens.spacing_xs
                        topPadding: root.showRecentRow ? Tokens.spacing_xs : Tokens.spacing_xxs
                        bottomPadding: Tokens.spacing_xxs
                        text: root.activeCategoryName
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightStrong
                    }
                }

                delegate: AbstractButton {
                    id: emojiCell

                    required property int index
                    required property var modelData
                    readonly property int flatIndex: root.recentCount + index
                    readonly property bool isCurrent: flatIndex === root.currentIndex

                    width: gridView.cellWidth
                    height: gridView.cellHeight
                    // No keyboard: the search field keeps it.
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: true
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData ? (modelData.name ?? "") : ""
                    Accessible.selected: isCurrent

                    onHoveredChanged: {
                        if (hovered) {
                            root.currentIndex = flatIndex;
                            root.copied = false;
                        }
                    }
                    onClicked: {
                        root.currentIndex = flatIndex;
                        root.activateEntry(modelData, false);
                    }

                    background: Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: Math.min(8, Appearance.radius * 0.5)
                        color: emojiCell.isCurrent ? Qt.tint(Appearance.recess, Qt.alpha(Appearance.accent, 0.22)) : "transparent"

                        HoverCover {
                            radius: parent.radius
                            shown: emojiCell.enabled && emojiCell.hovered && !emojiCell.isCurrent
                        }
                    }

                    contentItem: Text {
                        // No weight: an emoji has none.
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: emojiCell.modelData ? (emojiCell.modelData.glyph ?? "") : ""
                        renderType: Text.NativeRendering
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Math.round(22 * Design.Metrics.textScale)
                    }
                }
            }

            // No-match empty state matching the approved storybook.
            Item {
                objectName: "emojiEmptyState"
                visible: root.searching && root.totalItems === 0
                anchors.fill: parent

                ShellIcon {
                    anchors.centerIn: parent
                    source: "system-search"
                    implicitWidth: 28
                    implicitHeight: 28
                    color: Appearance.muted
                    opacity: 0.5
                }
            }
        }

        // Hairline-separated detail footer with preview tile, CLDR name,
        // mono shortcode, keywords, Fitzpatrick tone strip, and Copied feedback.
        ColumnLayout {
            id: detailFooter

            objectName: "emojiDetailFooter"
            visible: root.selectedEntry !== null
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: Tokens.spacing_s

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Appearance.outline
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                spacing: Tokens.spacing_m

                Rectangle {
                    id: previewTile

                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    radius: Design.Metrics.radiusControl
                    color: Design.Theme.field

                    Text {
                        // No weight: an emoji has none.
                        anchors.centerIn: parent
                        text: root.selectedEntry ? (root.selectedEntry.glyph ?? "") : ""
                        renderType: Text.NativeRendering
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Math.round(22 * Design.Metrics.textScale)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2

                    Text {
                        objectName: "emojiDetailName"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.selectedEntry ? (root.selectedEntry.name ?? "") : ""
                        textFormat: Text.PlainText
                        color: Appearance.text
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Design.Metrics.textBody
                        font.weight: Design.Metrics.weightStrong
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: Tokens.spacing_s

                        Text {
                            objectName: "emojiDetailShortcode"
                            Layout.fillWidth: true
                            Layout.maximumWidth: implicitWidth
                            Layout.minimumWidth: 0
                            text: root.selectedEntry ? (root.selectedEntry.shortcode ?? "") : ""
                            textFormat: Text.PlainText
                            color: Appearance.muted
                            font.family: Tokens.font_family_mono
                            font.pixelSize: Design.Metrics.textCaption
                            font.weight: Design.Metrics.weightBody
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: root.selectedEntry ? (root.selectedEntry.displayKeywords ?? "") : ""
                            textFormat: Text.PlainText
                            color: Appearance.muted
                            font.family: Tokens.font_family_ui
                            font.pixelSize: Design.Metrics.textCaption
                            font.weight: Design.Metrics.weightBody
                            elide: Text.ElideRight
                        }
                    }
                }

                // Copied success chip (shown on copy for both tone-capable and plain emoji).
                Rectangle {
                    id: copiedChip

                    objectName: "emojiCopiedChip"
                    visible: root.copied
                    Layout.preferredWidth: copiedRow.implicitWidth + 16
                    Layout.preferredHeight: 24
                    radius: 12
                    color: root.successFill

                    Row {
                        id: copiedRow

                        anchors.centerIn: parent
                        spacing: 4

                        ShellIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            source: "dialog-ok-apply"
                            implicitWidth: 12
                            implicitHeight: 12
                            color: root.successText
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Copied")
                            color: root.successText
                            font.family: Tokens.font_family_ui
                            font.pixelSize: Design.Metrics.textCaption
                            font.weight: Design.Metrics.weightStrong
                        }
                    }
                }

                // Compact Copy hint when not copied and emoji has no skin-tone bar below.
                Row {
                    visible: !root.copied && !root.selectedSupportsSkinTone
                    spacing: 4

                    Design.Keycap {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "↵"
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Copy")
                        color: Appearance.muted
                        font.family: Tokens.font_family_ui
                        font.pixelSize: Design.Metrics.textCaption
                        font.weight: Design.Metrics.weightBody
                    }
                }
            }

            // 6-tone Fitzpatrick selector and Alt+T / Copy keycaps for tone-capable emoji.
            RowLayout {
                id: toneRowLayout

                objectName: "emojiToneBar"
                visible: root.selectedSupportsSkinTone
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: visible ? 34 : 0
                Layout.maximumHeight: visible ? 34 : 0
                spacing: Tokens.spacing_s

                Rectangle {
                    Layout.preferredWidth: toneButtons.implicitWidth + 8
                    Layout.preferredHeight: 34
                    radius: Math.min(8, Appearance.radius * 0.5)
                    color: Appearance.recess

                    Row {
                        id: toneButtons

                        anchors.centerIn: parent
                        spacing: 2

                        Repeater {
                            model: 6

                            AbstractButton {
                                id: toneBtn

                                required property int index
                                readonly property bool active: index === root.providerTone

                                width: 30
                                height: 30
                                // No keyboard: the search field keeps it.
                                focusPolicy: Qt.NoFocus
                                hoverEnabled: true
                                Accessible.name: root.toneNames[index]
                                Accessible.selected: active
                                onClicked: {
                                    if (root.provider)
                                        root.provider.tone = index;
                                    root.copied = false;
                                }

                                background: Rectangle {
                                    radius: Math.min(6, Appearance.radius * 0.4)
                                    color: toneBtn.active ? Qt.tint(Appearance.card, Qt.alpha(Appearance.accent, 0.28)) : "transparent"

                                    HoverCover {
                                        radius: parent.radius
                                        shown: toneBtn.enabled && toneBtn.hovered && !toneBtn.active
                                    }
                                }

                                contentItem: Text {
                                    // No weight: an emoji has none.
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: root.provider && root.selectedEntry ? root.provider.glyphWithTone(root.selectedEntry.id, toneBtn.index) : ""
                                    renderType: Text.NativeRendering
                                    font.family: Tokens.font_family_ui
                                    font.pixelSize: Math.round(16 * Design.Metrics.textScale)
                                }
                            }
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                Row {
                    spacing: 8

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        Design.Keycap {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Alt")
                        }

                        Design.Keycap {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "T"
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Tone")
                            color: Appearance.muted
                            font.family: Tokens.font_family_ui
                            font.pixelSize: Design.Metrics.textCaption
                            font.weight: Design.Metrics.weightBody
                        }
                    }

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        Design.Keycap {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "↵"
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Copy")
                            color: Appearance.muted
                            font.family: Tokens.font_family_ui
                            font.pixelSize: Design.Metrics.textCaption
                            font.weight: Design.Metrics.weightBody
                        }
                    }
                }
            }
        }
    }
}
