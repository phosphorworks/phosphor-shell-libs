// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppCatalog.h>

#include "fuzzyinternal_p.h"

#include <PhosphorNameOrder/NameCollator.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <algorithm>
#include <span>

namespace PhosphorShellLauncher {

AppCatalog::AppCatalog()
    : m_collator(PhosphorNameOrder::nameCollator())
{
}

AppCatalog::~AppCatalog() = default;

AppCatalog::FieldSpan AppCatalog::appendIndexedField(QStringView field)
{
    const uint32_t len = static_cast<uint32_t>(std::min<qsizetype>(field.size(), Detail::kMaxCandidateChars));
    const uint32_t offset = static_cast<uint32_t>(m_rawChars.size());
    if (len == 0) {
        return {offset, 0};
    }

    m_rawChars.resize(static_cast<std::size_t>(offset) + len);
    m_foldedChars.resize(static_cast<std::size_t>(offset) + len);
    m_bonuses.resize(static_cast<std::size_t>(offset) + len);

    const QChar* src = field.constData();
    char16_t* rawDst = m_rawChars.data() + offset;
    char16_t* foldedDst = m_foldedChars.data() + offset;
    uint8_t* bonusDst = m_bonuses.data() + offset;

    Detail::CharClass prev = Detail::CharClass::White;
    for (uint32_t i = 0; i < len; ++i) {
        const char16_t codeUnit = src[i].unicode();
        rawDst[i] = codeUnit;
        foldedDst[i] = Detail::foldCodeUnit(codeUnit, false);
        const Detail::CharClass cur = Detail::classOf(codeUnit);
        bonusDst[i] = Detail::bonusFor(prev, cur);
        prev = cur;
    }
    return {offset, len};
}

AppHandle AppCatalog::handleForDense(uint32_t denseIndex) const noexcept
{
    const uint32_t slotIdx = m_denseToSlot[denseIndex];
    return {slotIdx, m_slots[slotIdx].generation};
}

void AppCatalog::replaceAll(QList<DesktopEntry> entries)
{
    // Invalidate all previously live handles by advancing their generations.
    for (uint32_t slotIdx : m_denseToSlot) {
        Slot& slot = m_slots[slotIdx];
        slot.alive = false;
        slot.denseIndex = AppHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeSlots.push_back(slotIdx);
    }

    m_denseToSlot.clear();
    m_rawChars.clear();
    m_foldedChars.clear();
    m_bonuses.clear();
    m_nameSpans.clear();
    m_secondaryBegin.clear();
    m_secondaryEnd.clear();
    m_secondarySpans.clear();
    m_entries.clear();
    m_idToSlot.clear();

    const std::size_t count = static_cast<std::size_t>(entries.size());
    if (count == 0) {
        return;
    }

    // Estimate total indexed characters and secondary spans up front to avoid
    // repeated vector growth during indexing.
    std::size_t totalChars = 0;
    std::size_t totalSecondary = 0;
    for (const DesktopEntry& e : entries) {
        totalChars += static_cast<std::size_t>(std::min<qsizetype>(e.name.size(), Detail::kMaxCandidateChars));
        if (!e.genericName.isEmpty()) {
            totalChars +=
                static_cast<std::size_t>(std::min<qsizetype>(e.genericName.size(), Detail::kMaxCandidateChars));
            ++totalSecondary;
        }
        for (const QString& kw : e.keywords) {
            if (!kw.isEmpty()) {
                totalChars += static_cast<std::size_t>(std::min<qsizetype>(kw.size(), Detail::kMaxCandidateChars));
                ++totalSecondary;
            }
        }
    }

    m_denseToSlot.reserve(count);
    m_nameSpans.reserve(count);
    m_secondaryBegin.reserve(count);
    m_secondaryEnd.reserve(count);
    m_secondarySpans.reserve(totalSecondary);
    m_rawChars.reserve(totalChars);
    m_foldedChars.reserve(totalChars);
    m_bonuses.reserve(totalChars);
    m_entries.reserve(count);
    m_idToSlot.reserve(static_cast<qsizetype>(count));

    for (qsizetype i = 0; i < entries.size(); ++i) {
        uint32_t slotIdx = 0;
        if (!m_freeSlots.empty()) {
            slotIdx = m_freeSlots.back();
            m_freeSlots.pop_back();
        } else {
            slotIdx = static_cast<uint32_t>(m_slots.size());
            m_slots.push_back(Slot{});
        }

        const uint32_t denseIdx = static_cast<uint32_t>(m_entries.size());
        Slot& slot = m_slots[slotIdx];
        slot.denseIndex = denseIdx;
        slot.alive = true;

        m_denseToSlot.push_back(slotIdx);

        DesktopEntry& entry = entries[i];
        m_nameSpans.push_back(appendIndexedField(entry.name));

        const uint32_t secBegin = static_cast<uint32_t>(m_secondarySpans.size());
        if (!entry.genericName.isEmpty()) {
            m_secondarySpans.push_back(appendIndexedField(entry.genericName));
        }
        for (const QString& kw : std::as_const(entry.keywords)) {
            if (!kw.isEmpty()) {
                m_secondarySpans.push_back(appendIndexedField(kw));
            }
        }
        const uint32_t secEnd = static_cast<uint32_t>(m_secondarySpans.size());
        m_secondaryBegin.push_back(secBegin);
        m_secondaryEnd.push_back(secEnd);

        if (!m_idToSlot.contains(entry.id)) {
            m_idToSlot.insert(entry.id, slotIdx);
        }
        m_entries.push_back(std::move(entry));
    }
}

bool AppCatalog::isValid(AppHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_slots.size()) {
        return false;
    }
    const Slot& slot = m_slots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

const DesktopEntry* AppCatalog::entry(AppHandle handle) const noexcept
{
    if (!isValid(handle)) {
        return nullptr;
    }
    return &m_entries[m_slots[handle.index].denseIndex];
}

const DesktopEntry* AppCatalog::entryAtDense(uint32_t denseIndex) const noexcept
{
    if (denseIndex >= m_entries.size()) {
        return nullptr;
    }
    return &m_entries[denseIndex];
}

AppHandle AppCatalog::findById(const QString& id) const noexcept
{
    const auto it = m_idToSlot.constFind(id);
    if (it == m_idToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_slots.size() || !m_slots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_slots[slotIdx].generation};
}

std::size_t AppCatalog::size() const noexcept
{
    return m_entries.size();
}

bool AppCatalog::isEmpty() const noexcept
{
    return m_entries.empty();
}

bool AppCatalog::matchesSummary(const QList<DesktopEntry>& other) const noexcept
{
    if (m_entries.size() != static_cast<std::size_t>(other.size())) {
        return false;
    }
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const DesktopEntry& a = m_entries[i];
        const DesktopEntry& b = other.at(static_cast<qsizetype>(i));
        if (a.id != b.id || a.name != b.name || a.icon != b.icon || a.startupWMClass != b.startupWMClass
            || a.categories != b.categories || a.exec != b.exec || a.path != b.path || a.terminal != b.terminal) {
            return false;
        }
    }
    return true;
}

QList<DesktopEntry> AppCatalog::entries() const
{
    QList<DesktopEntry> out;
    out.reserve(static_cast<qsizetype>(m_entries.size()));
    for (const DesktopEntry& e : m_entries) {
        out.append(e);
    }
    return out;
}

void AppCatalog::query(QStringView pattern, bool listOnEmptyQuery, int maximumResults, int secondaryFieldPenalty,
                       std::pmr::vector<ScoredApp>& out) const
{
    out.clear();
    if (maximumResults <= 0 || (pattern.isEmpty() && !listOnEmptyQuery) || m_entries.empty()) {
        return;
    }

    const std::size_t limit = static_cast<std::size_t>(maximumResults);
    const uint32_t count = static_cast<uint32_t>(m_entries.size());

    if (pattern.isEmpty()) {
        out.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            out.push_back({handleForDense(i), i, 0});
        }
    } else {
        const bool smartCase = FuzzyMatcher::patternIsCaseSensitive(pattern);
        const Detail::PreparedPattern prepared(pattern, smartCase);
        const char16_t* charPool = smartCase ? m_rawChars.data() : m_foldedChars.data();
        const uint8_t* bonusPool = m_bonuses.data();

        for (uint32_t i = 0; i < count; ++i) {
            int best = -1;
            const FieldSpan nameSpan = m_nameSpans[i];
            if (nameSpan.length > 0) {
                const auto nameScore = Detail::matchScorePreindexed(
                    prepared, std::span<const char16_t>(charPool + nameSpan.offset, nameSpan.length),
                    std::span<const uint8_t>(bonusPool + nameSpan.offset, nameSpan.length));
                if (nameScore) {
                    best = *nameScore;
                }
            }

            const uint32_t secBegin = m_secondaryBegin[i];
            const uint32_t secEnd = m_secondaryEnd[i];
            for (uint32_t s = secBegin; s < secEnd; ++s) {
                const FieldSpan span = m_secondarySpans[s];
                const auto secScore = Detail::matchScorePreindexed(
                    prepared, std::span<const char16_t>(charPool + span.offset, span.length),
                    std::span<const uint8_t>(bonusPool + span.offset, span.length));
                if (secScore) {
                    best = std::max(best, *secScore - secondaryFieldPenalty);
                }
            }

            if (best >= 0) {
                out.push_back({handleForDense(i), i, best});
            }
        }
    }

    const auto cmp = [this](const ScoredApp& a, const ScoredApp& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        const int nameCmp =
            PhosphorNameOrder::compareNames(m_collator, m_entries[a.denseIndex].name, m_entries[b.denseIndex].name);
        if (nameCmp != 0) {
            return nameCmp < 0;
        }
        return a.denseIndex < b.denseIndex;
    };

    if (out.size() > limit) {
        std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(limit), out.end(), cmp);
        out.resize(limit);
    } else {
        std::sort(out.begin(), out.end(), cmp);
    }
}

} // namespace PhosphorShellLauncher
