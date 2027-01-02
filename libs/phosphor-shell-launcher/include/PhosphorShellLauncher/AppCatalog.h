// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorShellLauncher/DesktopEntry.h>
#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QCollator>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringView>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <vector>

namespace PhosphorShellLauncher {

// Generational handle for an indexed application in AppCatalog.
struct PHOSPHORSHELLLAUNCHER_EXPORT AppHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const AppHandle&) const noexcept = default;
};

// One ranked application hit returned by AppCatalog::query().
struct PHOSPHORSHELLLAUNCHER_EXPORT ScoredApp
{
    AppHandle handle;
    uint32_t denseIndex = 0;
    int score = 0;
};

// QObject-free data-oriented application index with generational handles and
// structure-of-arrays hot scoring tables.
//
// Precomputes case-folded UTF-16 code units and fzf boundary bonuses once when
// the catalog loads. Per-keystroke queries scan contiguous arrays without
// repeating character classification.
class PHOSPHORSHELLLAUNCHER_EXPORT AppCatalog
{
public:
    AppCatalog();
    ~AppCatalog();

    AppCatalog(const AppCatalog&) = delete;
    AppCatalog& operator=(const AppCatalog&) = delete;
    AppCatalog(AppCatalog&&) noexcept = default;
    AppCatalog& operator=(AppCatalog&&) noexcept = default;

    // Replace all indexed applications. Invalidates all handles issued before
    // this call by advancing their slot generations.
    void replaceAll(QList<DesktopEntry> entries);

    [[nodiscard]] bool isValid(AppHandle handle) const noexcept;
    [[nodiscard]] const DesktopEntry* entry(AppHandle handle) const noexcept;
    [[nodiscard]] const DesktopEntry* entryAtDense(uint32_t denseIndex) const noexcept;
    [[nodiscard]] AppHandle findById(const QString& id) const noexcept;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool isEmpty() const noexcept;
    /// The other list has the same apps, in the same order, with the same name, icon, window class, categories and
    /// command (`exec`, `path` and `terminal`).
    [[nodiscard]] bool matchesSummary(const QList<DesktopEntry>& other) const noexcept;
    [[nodiscard]] QList<DesktopEntry> entries() const;

    // Score and rank up to maximumResults applications into out.
    // Patterns up to 128 UTF-16 code units and narrowed match windows up to
    // 6400 bytes (~512 code units) run on stack memory. Larger inputs fall
    // back to the default heap resource, and out uses its own memory resource.
    void query(QStringView pattern, bool listOnEmptyQuery, int maximumResults, int secondaryFieldPenalty,
               std::pmr::vector<ScoredApp>& out) const;

private:
    struct Slot
    {
        uint32_t denseIndex = AppHandle::kInvalidIndex;
        uint32_t generation = 1;
        bool alive = false;
    };

    struct FieldSpan
    {
        uint32_t offset = 0;
        uint32_t length = 0;
    };

    FieldSpan appendIndexedField(QStringView field);
    [[nodiscard]] AppHandle handleForDense(uint32_t denseIndex) const noexcept;

    // Generational slot map.
    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;
    std::vector<uint32_t> m_denseToSlot;

    // Hot SoA scoring pools (precomputed once per replaceAll).
    std::vector<char16_t> m_rawChars;
    std::vector<char16_t> m_foldedChars;
    std::vector<uint8_t> m_bonuses;
    std::vector<FieldSpan> m_nameSpans;
    std::vector<uint32_t> m_secondaryBegin;
    std::vector<uint32_t> m_secondaryEnd;
    std::vector<FieldSpan> m_secondarySpans;

    // Cold full entries and id index.
    std::vector<DesktopEntry> m_entries;
    QHash<QString, uint32_t> m_idToSlot;
    // The order of the names. A query must not make one, because that allocates.
    QCollator m_collator;
};

} // namespace PhosphorShellLauncher
