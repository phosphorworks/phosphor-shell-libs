// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>

#include <QHashFunctions>

#include <algorithm>
#include <array>
#include <utility>

namespace PhosphorServiceClipboard {

namespace {

constexpr QLatin1String kPasswordHint{"x-kde-passwordManagerHint"};
constexpr int kPreviewMaxChars = 120;

[[nodiscard]] bool isTextType(const QString& mimeType) noexcept
{
    return mimeType.startsWith(QLatin1String("text/")) || mimeType == QLatin1String("UTF8_STRING")
        || mimeType == QLatin1String("STRING") || mimeType == QLatin1String("TEXT");
}

[[nodiscard]] bool isAsciiSpace(unsigned char ch) noexcept
{
    return ch == ' ' || (ch >= '\t' && ch <= '\r');
}

} // namespace

void ClipboardHistoryStore::reserve(uint32_t capacity)
{
    m_slots.reserve(capacity);
    m_freeSlots.reserve(capacity);
    m_handles.reserve(capacity);
    m_contentHashes.reserve(capacity);
    m_mimeHashes.reserve(capacity);
    m_contentSizes.reserve(capacity);
    m_timestampsMs.reserve(capacity);
    m_flags.reserve(capacity);
    m_cold.reserve(capacity);
    m_cachedTimestamps.reserve(capacity);
    m_order.reserve(capacity);
}

uint32_t ClipboardHistoryStore::count() const noexcept
{
    return static_cast<uint32_t>(m_order.size());
}

bool ClipboardHistoryStore::isEmpty() const noexcept
{
    return m_order.empty();
}

uint32_t ClipboardHistoryStore::maxEntries() const noexcept
{
    return m_maxEntries;
}

void ClipboardHistoryStore::setMaxEntries(uint32_t max) noexcept
{
    m_maxEntries = max;
}

bool ClipboardHistoryStore::isAlive(ClipboardHandle handle) const noexcept
{
    return resolveAliveDense(handle) != ClipboardHandle::kInvalidIndex;
}

const std::vector<ClipboardHandle>& ClipboardHistoryStore::ordered() const noexcept
{
    return m_order;
}

ClipboardHandle ClipboardHistoryStore::handleAtRow(uint32_t row) const noexcept
{
    if (row >= m_order.size())
        return {};
    return m_order[row];
}

ClipboardHistoryStore::ContentKey ClipboardHistoryStore::makeContentKey(const QByteArray& content,
                                                                        const QString& mimeType) noexcept
{
    return ContentKey{content.size(), qHash(content), qHash(mimeType)};
}

uint32_t ClipboardHistoryStore::findDuplicateRow(const QByteArray& content, const QString& mimeType) const noexcept
{
    if (m_handles.empty())
        return ClipboardHandle::kInvalidIndex;
    return findDuplicateRow(content, mimeType, makeContentKey(content, mimeType));
}

uint32_t ClipboardHistoryStore::findDuplicateRow(const QByteArray& content, const QString& mimeType,
                                                 ContentKey key) const noexcept
{
    if (m_handles.empty())
        return ClipboardHandle::kInvalidIndex;

    const std::size_t n = m_handles.size();
    ClipboardHandle matched{};
    for (std::size_t i = 0; i < n; ++i) {
        if (m_contentSizes[i] == key.size && m_contentHashes[i] == key.contentHash && m_mimeHashes[i] == key.mimeHash
            && m_cold[i].mimeType == mimeType && m_cold[i].content == content) {
            matched = m_handles[i];
            break;
        }
    }

    if (!matched.isValid())
        return ClipboardHandle::kInvalidIndex;

    const auto it = std::find(m_order.cbegin(), m_order.cend(), matched);
    if (it == m_order.cend())
        return ClipboardHandle::kInvalidIndex;
    return static_cast<uint32_t>(it - m_order.cbegin());
}

bool ClipboardHistoryStore::promoteRowToFront(uint32_t row, const QStringList& offeredTypes,
                                              int64_t timestampMs) noexcept
{
    if (row >= m_order.size())
        return false;

    const ClipboardHandle handle = m_order[row];
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return false;

    m_timestampsMs[dense] = timestampMs;
    m_cold[dense].offeredTypes = offeredTypes;
    m_cachedTimestamps[dense] = QDateTime{};

    if (row > 0) {
        std::rotate(m_order.begin(), m_order.begin() + row, m_order.begin() + row + 1);
    }
    return true;
}

void ClipboardHistoryStore::ensureInsertCapacity()
{
    const std::size_t denseSize = m_handles.size();
    if (denseSize == m_handles.capacity() || denseSize == m_contentHashes.capacity()
        || denseSize == m_mimeHashes.capacity() || denseSize == m_contentSizes.capacity()
        || denseSize == m_timestampsMs.capacity() || denseSize == m_flags.capacity() || denseSize == m_cold.capacity()
        || denseSize == m_cachedTimestamps.capacity()) {
        const std::size_t nextCap = std::max<std::size_t>(16, std::max(denseSize + 1, m_handles.capacity() * 2));
        m_handles.reserve(nextCap);
        m_contentHashes.reserve(nextCap);
        m_mimeHashes.reserve(nextCap);
        m_contentSizes.reserve(nextCap);
        m_timestampsMs.reserve(nextCap);
        m_flags.reserve(nextCap);
        m_cold.reserve(nextCap);
        m_cachedTimestamps.reserve(nextCap);
    }

    if (m_order.size() == m_order.capacity()) {
        const std::size_t nextOrder = std::max<std::size_t>(16, std::max(m_order.size() + 1, m_order.capacity() * 2));
        m_order.reserve(nextOrder);
    }

    if (m_freeSlots.empty() && m_slots.size() == m_slots.capacity()) {
        const std::size_t nextSlots = std::max<std::size_t>(16, std::max(m_slots.size() + 1, m_slots.capacity() * 2));
        m_slots.reserve(nextSlots);
        m_freeSlots.reserve(nextSlots);
    } else if (m_freeSlots.capacity() < m_slots.size() + (m_freeSlots.empty() ? 1 : 0)) {
        m_freeSlots.reserve(std::max(m_slots.capacity(), m_slots.size() + 1));
    }
}

ClipboardHandle ClipboardHistoryStore::allocateSlot(uint32_t denseIndex) noexcept
{
    if (!m_freeSlots.empty()) {
        const uint32_t slotIndex = m_freeSlots.back();
        m_freeSlots.pop_back();
        Slot& slot = m_slots[slotIndex];
        slot.denseIndex = denseIndex;
        slot.state = SlotAlive;
        return ClipboardHandle{slotIndex, slot.generation};
    }

    const uint32_t slotIndex = static_cast<uint32_t>(m_slots.size());
    m_slots.push_back(Slot{1, denseIndex, SlotAlive});
    return ClipboardHandle{slotIndex, 1};
}

ClipboardHandle ClipboardHistoryStore::insertDense(const QByteArray& content, const QString& mimeType,
                                                   const QStringList& offeredTypes, const QString& preview,
                                                   int64_t timestampMs, ContentKey key, bool sensitive)
{
    ensureInsertCapacity();

    const uint32_t dense = static_cast<uint32_t>(m_handles.size());
    const ClipboardHandle handle = allocateSlot(dense);

    m_handles.push_back(handle);
    m_contentHashes.push_back(key.contentHash);
    m_mimeHashes.push_back(key.mimeHash);
    m_contentSizes.push_back(key.size);
    m_timestampsMs.push_back(timestampMs);
    m_flags.push_back(sensitive ? static_cast<uint8_t>(ClipboardFlagSensitive)
                                : static_cast<uint8_t>(ClipboardFlagNone));
    m_cold.push_back(ClipboardCold{content, mimeType, offeredTypes, preview});
    m_cachedTimestamps.emplace_back();
    return handle;
}

ClipboardHandle ClipboardHistoryStore::prependNew(const QByteArray& content, const QString& mimeType,
                                                  const QStringList& offeredTypes, const QString& preview,
                                                  int64_t timestampMs, bool sensitive)
{
    return prependNew(content, mimeType, offeredTypes, preview, timestampMs, makeContentKey(content, mimeType),
                      sensitive);
}

ClipboardHandle ClipboardHistoryStore::prependNew(const QByteArray& content, const QString& mimeType,
                                                  const QStringList& offeredTypes, const QString& preview,
                                                  int64_t timestampMs, ContentKey key, bool sensitive)
{
    const ClipboardHandle handle = insertDense(content, mimeType, offeredTypes, preview, timestampMs, key, sensitive);
    m_order.insert(m_order.begin(), handle);
    return handle;
}

ClipboardHandle ClipboardHistoryStore::appendExisting(const QByteArray& content, const QString& mimeType,
                                                      const QStringList& offeredTypes, const QString& preview,
                                                      int64_t timestampMs, bool sensitive)
{
    const ClipboardHandle handle = insertDense(content, mimeType, offeredTypes, preview, timestampMs,
                                               makeContentKey(content, mimeType), sensitive);
    m_order.push_back(handle);
    return handle;
}

void ClipboardHistoryStore::removeDense(uint32_t denseIndex) noexcept
{
    const ClipboardHandle handle = m_handles[denseIndex];
    const uint32_t last = static_cast<uint32_t>(m_handles.size() - 1);
    if (denseIndex != last) {
        const ClipboardHandle movedHandle = m_handles[last];
        m_handles[denseIndex] = movedHandle;
        m_contentHashes[denseIndex] = m_contentHashes[last];
        m_mimeHashes[denseIndex] = m_mimeHashes[last];
        m_contentSizes[denseIndex] = m_contentSizes[last];
        m_timestampsMs[denseIndex] = m_timestampsMs[last];
        m_flags[denseIndex] = m_flags[last];
        m_cold[denseIndex] = std::move(m_cold[last]);
        m_cachedTimestamps[denseIndex] = std::move(m_cachedTimestamps[last]);
        m_slots[movedHandle.index].denseIndex = denseIndex;
    }

    m_handles.pop_back();
    m_contentHashes.pop_back();
    m_mimeHashes.pop_back();
    m_contentSizes.pop_back();
    m_timestampsMs.pop_back();
    m_flags.pop_back();
    m_cold.pop_back();
    m_cachedTimestamps.pop_back();

    Slot& slot = m_slots[handle.index];
    ++slot.generation;
    if (slot.generation == 0)
        slot.generation = 1;
    slot.denseIndex = ClipboardHandle::kInvalidIndex;
    slot.state = SlotFree;
    m_freeSlots.push_back(handle.index);
}

bool ClipboardHistoryStore::removeAtRow(uint32_t row) noexcept
{
    if (row >= m_order.size())
        return false;

    const ClipboardHandle handle = m_order[row];
    m_order.erase(m_order.begin() + row);

    const uint32_t dense = resolveAliveDense(handle);
    if (dense != ClipboardHandle::kInvalidIndex)
        removeDense(dense);
    return true;
}

uint32_t ClipboardHistoryStore::evictTailToCap() noexcept
{
    if (m_order.size() <= m_maxEntries)
        return 0;

    const uint32_t evicted = static_cast<uint32_t>(m_order.size() - m_maxEntries);
    while (m_order.size() > m_maxEntries) {
        const ClipboardHandle handle = m_order.back();
        m_order.pop_back();
        const uint32_t dense = resolveAliveDense(handle);
        if (dense != ClipboardHandle::kInvalidIndex)
            removeDense(dense);
    }
    return evicted;
}

void ClipboardHistoryStore::clear() noexcept
{
    for (const ClipboardHandle handle : m_handles) {
        Slot& slot = m_slots[handle.index];
        ++slot.generation;
        if (slot.generation == 0)
            slot.generation = 1;
        slot.denseIndex = ClipboardHandle::kInvalidIndex;
        slot.state = SlotFree;
        m_freeSlots.push_back(handle.index);
    }
    m_handles.clear();
    m_contentHashes.clear();
    m_mimeHashes.clear();
    m_contentSizes.clear();
    m_timestampsMs.clear();
    m_flags.clear();
    m_cold.clear();
    m_cachedTimestamps.clear();
    m_order.clear();
}

std::optional<int64_t> ClipboardHistoryStore::timestampMs(ClipboardHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return std::nullopt;
    return m_timestampsMs[dense];
}

QDateTime ClipboardHistoryStore::timestamp(ClipboardHandle handle) const
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return {};
    return timestampAtDense(dense);
}

std::optional<qsizetype> ClipboardHistoryStore::contentSize(ClipboardHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return std::nullopt;
    return m_contentSizes[dense];
}

std::optional<bool> ClipboardHistoryStore::isSensitive(ClipboardHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return std::nullopt;
    return isSensitiveAtDense(dense);
}

const ClipboardCold* ClipboardHistoryStore::cold(ClipboardHandle handle) const noexcept
{
    const uint32_t dense = resolveAliveDense(handle);
    return dense != ClipboardHandle::kInvalidIndex ? &m_cold[dense] : nullptr;
}

QString ClipboardHistoryStore::preferredMimeType(const QStringList& mimeTypes)
{
    static const QStringList kTextPreference = {
        QStringLiteral("text/plain;charset=utf-8"),
        QStringLiteral("text/plain"),
        QStringLiteral("UTF8_STRING"),
        QStringLiteral("STRING"),
    };
    for (const QString& candidate : kTextPreference) {
        if (mimeTypes.contains(candidate))
            return candidate;
    }
    for (const QString& mime : mimeTypes) {
        if (isTextType(mime))
            return mime;
    }
    if (mimeTypes.contains(QLatin1String("image/png")))
        return QStringLiteral("image/png");
    for (const QString& mime : mimeTypes) {
        if (mime.startsWith(QLatin1String("image/")))
            return mime;
    }
    return mimeTypes.isEmpty() ? QString() : mimeTypes.first();
}

bool ClipboardHistoryStore::isSensitiveSelection(const QStringList& mimeTypes)
{
    return mimeTypes.contains(kPasswordHint);
}

QString ClipboardHistoryStore::makePreview(const QByteArray& content, const QString& mimeType)
{
    if (!isTextType(mimeType))
        return QStringLiteral("[%1, %2 bytes]").arg(mimeType).arg(content.size());

    // Fast ASCII path collapses whitespace into a small stack buffer and stops
    // immediately once kPreviewMaxChars + 1 simplified characters are confirmed.
    // Falls back to QString::fromUtf8().simplified() if a non-ASCII byte appears
    // before truncation is confirmed.
    std::array<QChar, kPreviewMaxChars + 3> buf{};
    int outLen = 0;
    bool pendingSpace = false;
    bool sawNonAscii = false;

    const auto* bytes = reinterpret_cast<const unsigned char*>(content.constData());
    const qsizetype size = content.size();
    for (qsizetype i = 0; i < size; ++i) {
        const unsigned char ch = bytes[i];
        if (ch >= 0x80) {
            sawNonAscii = true;
            break;
        }
        if (isAsciiSpace(ch)) {
            if (outLen > 0)
                pendingSpace = true;
            continue;
        }
        if (pendingSpace) {
            if (outLen == kPreviewMaxChars) {
                buf[kPreviewMaxChars] = QChar(u'.');
                buf[kPreviewMaxChars + 1] = QChar(u'.');
                buf[kPreviewMaxChars + 2] = QChar(u'.');
                return QString(buf.data(), kPreviewMaxChars + 3);
            }
            buf[static_cast<std::size_t>(outLen++)] = QChar(u' ');
            pendingSpace = false;
        }
        if (outLen == kPreviewMaxChars) {
            buf[kPreviewMaxChars] = QChar(u'.');
            buf[kPreviewMaxChars + 1] = QChar(u'.');
            buf[kPreviewMaxChars + 2] = QChar(u'.');
            return QString(buf.data(), kPreviewMaxChars + 3);
        }
        buf[static_cast<std::size_t>(outLen++)] = QChar(static_cast<char16_t>(ch));
    }

    if (!sawNonAscii)
        return QString(buf.data(), outLen);

    QString text = QString::fromUtf8(content).simplified();
    if (text.size() > kPreviewMaxChars)
        text = text.left(kPreviewMaxChars) + QStringLiteral("...");
    return text;
}

} // namespace PhosphorServiceClipboard
