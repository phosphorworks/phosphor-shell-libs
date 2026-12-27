// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace PhosphorShellDashboard {

enum class ShortcutScope : uint8_t {
    Tiling = 0,
    Scrolling = 1,
    Snapping = 2,
    General = 3,
    Shell = 4,
};

enum class ShortcutGroup : uint8_t {
    Focus = 0,
    Arrange = 1,
    Zones = 2,
    Columns = 3,
    Sizing = 4,
    View = 5,
    Tabs = 6,
    ColumnSize = 7,
    WindowSize = 8,
    Layouts = 9,
    General = 10,
    VirtualScreens = 11,
    Shell = 12,
    Count = 13,
};

struct ShortcutParsedQuery
{
    bool empty = true;
    std::vector<QString> keys;
    std::vector<QString> words;

    void clear() noexcept
    {
        empty = true;
        keys.clear();
        words.clear();
    }
};

// QObject-free data-oriented store for the shortcut reference catalog.
// Pre-classifies, pre-sorts, and pre-normalizes entries on ingest into dense
// structure-of-arrays tables so interactive search and scope filtering perform
// a single linear scan without sorting or regular-expression passes.
class ShortcutReferenceStore
{
public:
    static constexpr std::size_t kGroupCount = static_cast<std::size_t>(ShortcutGroup::Count);
    static constexpr std::size_t kFamilyCount = 8;

    ShortcutReferenceStore();
    ~ShortcutReferenceStore() = default;

    ShortcutReferenceStore(const ShortcutReferenceStore&) = delete;
    ShortcutReferenceStore& operator=(const ShortcutReferenceStore&) = delete;
    ShortcutReferenceStore(ShortcutReferenceStore&&) noexcept = default;
    ShortcutReferenceStore& operator=(ShortcutReferenceStore&&) noexcept = default;

    // Parses a scope name ("tiling", "scrolling", "snapping", "general", "shell").
    [[nodiscard]] static std::optional<ShortcutScope> parseScope(const QString& scope) noexcept;

    // Splits and translates a shortcut trigger into display keycap labels.
    [[nodiscard]] static QStringList keyPartsForTrigger(const QString& trigger);

    // Normalizes query or trigger text using word-boundary aliases and arrow symbols.
    [[nodiscard]] static QString normalizeText(QString text);

    // Tokenizes a user search string into key tokens and text words, reusing out's buffers.
    static void parseQuery(const QString& query, ShortcutParsedQuery& out);

    // Replaces the native catalog rows and rebuilds the pre-sorted SoA index.
    void setSourceRows(const QVariantList& nativeRows);

    // Replaces the compositor-provided shell bindings and rebuilds the pre-sorted SoA index.
    void setShellBindings(const QVariantMap& shellBindings);

    // False leaves the action of the overview out, for a compositor that has none.
    void setOverviewAvailable(bool available);

    // Rebuilds translated labels, descriptions, keycaps, and search haystacks after QEvent::LanguageChange.
    void retranslate();

    // Filters entry indices into outIndices (already sorted in group/reference order).
    // Performs zero heap allocations once outIndices and parsedQuery capacities are warmed up.
    void filterIndices(ShortcutScope scope, const ShortcutParsedQuery& parsedQuery, bool assignedOnly,
                       bool layoutsAvailable, std::vector<uint32_t>& outIndices, bool everywhere = false) const;

    // With everywhere, the actions of all the modes are in the view, and scope only chooses the texts: a row
    // shows its texts for scope, or its other texts when only those match the query.
    // Builds the QML grouped view and returns the total matching action count.
    [[nodiscard]] int buildGroups(ShortcutScope scope, const QString& query, bool assignedOnly, bool layoutsAvailable,
                                  QVariantList& outGroups, bool everywhere = false);

    [[nodiscard]] std::size_t entryCount() const noexcept
    {
        return m_group.size();
    }

private:
    enum EntryFlag : uint8_t {
        FlagAssigned = 1u << 0,
        FlagLayoutsMode = 1u << 1,
        FlagCompressible = 1u << 2,
    };

    void rebuildIndex();
    [[nodiscard]] bool matchesEntry(uint32_t entryIdx, const QString& haystack,
                                    const ShortcutParsedQuery& parsedQuery) const noexcept;
    [[nodiscard]] QStringList compressedPartsForFamily(int familyIndex, const std::vector<uint32_t>& members) const;

    // Retained source rows and shell bindings for retranslate() and incremental updates.
    QVariantList m_nativeRows;
    QVariantMap m_shellBindings;
    bool m_overviewAvailable = true;

    // Hot SoA columns scanned on every query or scope update (pre-sorted in reference order).
    std::vector<uint8_t> m_group;
    std::vector<int8_t> m_family;
    std::vector<uint8_t> m_scopeMask;
    std::vector<uint8_t> m_flags;
    std::vector<uint32_t> m_triggerOffset;
    std::vector<uint32_t> m_triggerCount;

    // Pre-normalized search columns (cold relative to bitmask/flag filtering, hot for text queries).
    std::vector<QString> m_haystackDefault;
    std::vector<QString> m_haystackScrolling;
    std::vector<QString> m_normTrigger;
    std::vector<uint32_t> m_keyPartOffset;
    std::vector<uint32_t> m_keyPartCount;
    std::vector<QString> m_normTriggerKeyParts;

    // Pre-parsed family compression metadata (cold, read only when collapsing a family).
    std::vector<uint32_t> m_compressMods;
    std::vector<QStringList> m_compressPrefix;

    // Cold ready-to-publish QML row maps (COW shared unless templatesDescription differs).
    std::vector<QVariantMap> m_rowMapDefault;
    std::vector<QVariantMap> m_rowMapScrolling;

    // Reusable scratch buffers for buildGroups() so steady-state queries avoid vector reallocations.
    ShortcutParsedQuery m_scratchQuery;
    std::vector<uint32_t> m_scratchMatched;
    std::array<std::vector<uint32_t>, kGroupCount> m_scratchByGroup;
    std::array<std::vector<uint32_t>, kFamilyCount> m_scratchFamilyMembers;
};

} // namespace PhosphorShellDashboard
