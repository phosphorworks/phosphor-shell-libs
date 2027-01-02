// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "clipboardhistorymodel.h"

#include <QDateTime>

#include <algorithm>
#include <limits>
#include <utility>

namespace PhosphorServiceClipboard {

namespace {
constexpr qint64 kMaxEntryBytes = 100 * 1024 * 1024; // 100 MiB
}

ClipboardHistoryModel::ClipboardHistoryModel(QObject* parent)
    : QAbstractListModel(parent)
{
    m_grace.setSingleShot(true);
    m_grace.setInterval(std::chrono::seconds(5));
    connect(&m_grace, &QTimer::timeout, this, &ClipboardHistoryModel::giveUpRead);
}

ClipboardHistoryModel::~ClipboardHistoryModel() = default;

void ClipboardHistoryModel::setSource(IClipboardSource* source)
{
    if (m_source == source)
        return;
    cancelRead();
    if (m_source)
        m_source->disconnect(this);
    m_source = source;
    m_selectionChangedWhileReading = false;
    m_latestTypes.clear();
    m_readTypes.clear();
    m_readMime.clear();

    if (m_source) {
        connect(m_source, &IClipboardSource::selectionChanged, this, &ClipboardHistoryModel::onSelectionChanged);
        connect(m_source, &IClipboardSource::readFinished, this, &ClipboardHistoryModel::onReadFinished);
    }
}

void ClipboardHistoryModel::setReadGrace(std::chrono::milliseconds grace)
{
    m_grace.setInterval(grace);
}

void ClipboardHistoryModel::setMaxEntries(int max)
{
    const uint32_t clamped = max < 0 ? 0u : static_cast<uint32_t>(max);
    m_store.setMaxEntries(clamped);
    const uint32_t before = m_store.count();
    enforceCap();
    if (m_store.count() != before) {
        Q_EMIT countChanged();
        Q_EMIT historyChanged();
    }
}

const ClipboardHistoryStore& ClipboardHistoryModel::store() const noexcept
{
    return m_store;
}

int ClipboardHistoryModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_store.count());
}

QVariant ClipboardHistoryModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || static_cast<uint32_t>(index.row()) >= m_store.count())
        return {};

    const ClipboardHandle handle = m_store.handleAtRow(static_cast<uint32_t>(index.row()));
    const uint32_t dense = m_store.resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return {};

    const ClipboardCold& c = m_store.coldAtDense(dense);
    switch (role) {
    case Qt::DisplayRole:
    case PreviewRole:
        return c.preview;
    case MimeTypeRole:
        return c.mimeType;
    case OfferedTypesRole:
        return c.offeredTypes;
    case TimestampRole:
        return m_store.timestampAtDense(dense);
    case SizeRole:
        return c.content.size();
    default:
        return {};
    }
}

QHash<int, QByteArray> ClipboardHistoryModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {PreviewRole, QByteArrayLiteral("preview")},
        {MimeTypeRole, QByteArrayLiteral("mimeType")},
        {OfferedTypesRole, QByteArrayLiteral("offeredTypes")},
        {TimestampRole, QByteArrayLiteral("timestamp")},
        {SizeRole, QByteArrayLiteral("size")},
    };
    return kRoles;
}

ClipboardEntry ClipboardHistoryModel::entryAt(int row) const
{
    if (row < 0 || static_cast<uint32_t>(row) >= m_store.count())
        return {};
    const ClipboardHandle handle = m_store.handleAtRow(static_cast<uint32_t>(row));
    const uint32_t dense = m_store.resolveAliveDense(handle);
    if (dense == ClipboardHandle::kInvalidIndex)
        return {};
    const ClipboardCold& c = m_store.coldAtDense(dense);

    ClipboardEntry entry;
    entry.content = c.content;
    entry.mimeType = c.mimeType;
    entry.offeredTypes = c.offeredTypes;
    entry.preview = c.preview;
    entry.timestamp = m_store.timestampAtDense(dense);
    entry.sensitive = m_store.isSensitiveAtDense(dense);
    return entry;
}

QList<ClipboardEntry> ClipboardHistoryModel::entries() const
{
    const auto& order = m_store.ordered();
    QList<ClipboardEntry> list;
    list.reserve(static_cast<qsizetype>(order.size()));
    for (const ClipboardHandle handle : order) {
        const uint32_t dense = m_store.resolveAliveDense(handle);
        if (dense == ClipboardHandle::kInvalidIndex)
            continue;
        const ClipboardCold& c = m_store.coldAtDense(dense);
        ClipboardEntry entry;
        entry.content = c.content;
        entry.mimeType = c.mimeType;
        entry.offeredTypes = c.offeredTypes;
        entry.preview = c.preview;
        entry.timestamp = m_store.timestampAtDense(dense);
        entry.sensitive = m_store.isSensitiveAtDense(dense);
        list.append(std::move(entry));
    }
    return list;
}

void ClipboardHistoryModel::setEntries(const QList<ClipboardEntry>& entries)
{
    const uint32_t before = m_store.count();
    beginResetModel();
    m_store.clear();
    const uint32_t limit = static_cast<uint32_t>(std::min<qsizetype>(m_store.maxEntries(), entries.size()));
    const uint32_t reserveCap = limit > 0 && limit < std::numeric_limits<uint32_t>::max() ? limit + 1 : limit;
    m_store.reserve(reserveCap);
    for (uint32_t i = 0; i < limit; ++i) {
        const ClipboardEntry& e = entries.at(static_cast<qsizetype>(i));
        Q_UNUSED(m_store.appendExisting(e.content, e.mimeType, e.offeredTypes, e.preview,
                                        e.timestamp.toMSecsSinceEpoch(), e.sensitive));
    }
    endResetModel();
    if (m_store.count() != before)
        Q_EMIT countChanged();
}

void ClipboardHistoryModel::removeAt(int row)
{
    if (row < 0 || static_cast<uint32_t>(row) >= m_store.count())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_store.removeAtRow(static_cast<uint32_t>(row));
    endRemoveRows();
    Q_EMIT countChanged();
    Q_EMIT historyChanged();
}

void ClipboardHistoryModel::clear()
{
    if (m_store.isEmpty())
        return;
    beginResetModel();
    m_store.clear();
    endResetModel();
    Q_EMIT countChanged();
    Q_EMIT historyChanged();
}

void ClipboardHistoryModel::onSelectionChanged(const QStringList& mimeTypes)
{
    m_latestTypes =
        (mimeTypes.isEmpty() || ClipboardHistoryStore::isSensitiveSelection(mimeTypes)) ? QStringList() : mimeTypes;

    if (m_readId == 0) {
        startNextRead();
        return;
    }
    // The read goes on, so that two quick copies both come into the history. Only the
    // first change starts the time, or many copies would never let it end.
    m_selectionChangedWhileReading = true;
    if (!m_grace.isActive())
        m_grace.start();
}

void ClipboardHistoryModel::startNextRead()
{
    m_readTypes = m_latestTypes;
    m_selectionChangedWhileReading = false;
    if (m_readTypes.isEmpty() || !m_source)
        return;
    m_readMime = ClipboardHistoryStore::preferredMimeType(m_readTypes);
    if (!m_readMime.isEmpty())
        m_readId = m_source->read(m_readMime, kMaxEntryBytes);
}

void ClipboardHistoryModel::onReadFinished(quint64 id, bool ok, const QByteArray& data)
{
    if (id == 0 || id != m_readId)
        return;
    m_readId = 0;
    m_grace.stop();

    // A slot of the new entry can write to the clipboard, which can start the next read.
    if (ok && !data.isEmpty())
        recordEntry(data, QString(m_readMime), QStringList(m_readTypes));

    if (m_readId == 0 && m_selectionChangedWhileReading)
        startNextRead();
}

void ClipboardHistoryModel::cancelRead()
{
    m_grace.stop();
    const quint64 id = std::exchange(m_readId, 0);
    if (id != 0 && m_source)
        m_source->cancelRead(id);
}

/// The other program did not finish, and a newer selection waits.
void ClipboardHistoryModel::giveUpRead()
{
    cancelRead();
    startNextRead();
}

void ClipboardHistoryModel::recordEntry(const QByteArray& content, const QString& mimeType,
                                        const QStringList& offeredTypes)
{
    const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    const uint32_t beforeCount = m_store.count();
    const ClipboardHistoryStore::ContentKey key = ClipboardHistoryStore::makeContentKey(content, mimeType);

    const uint32_t existingRow = m_store.findDuplicateRow(content, mimeType, key);
    if (existingRow != ClipboardHandle::kInvalidIndex) {
        if (existingRow == 0) {
            m_store.promoteRowToFront(0, offeredTypes, nowMs);
            const QModelIndex top = index(0);
            Q_EMIT dataChanged(top, top, {OfferedTypesRole, TimestampRole});
        } else {
            const ClipboardHandle promotedHandle = m_store.handleAtRow(existingRow);
            const int srcRow = static_cast<int>(existingRow);
            if (beginMoveRows(QModelIndex(), srcRow, srcRow, QModelIndex(), 0)) {
                m_store.promoteRowToFront(existingRow, offeredTypes, nowMs);
                endMoveRows();
            }
            if (m_store.count() > 0 && m_store.handleAtRow(0) == promotedHandle) {
                const QModelIndex top = index(0);
                Q_EMIT dataChanged(top, top, {OfferedTypesRole, TimestampRole});
            }
        }
        enforceCap();
        if (m_store.count() != beforeCount)
            Q_EMIT countChanged();
        Q_EMIT historyChanged();
        return;
    }

    if (m_store.maxEntries() == 0) {
        // With a zero cap, history remains empty and unchanged.
        return;
    }

    const QString preview = ClipboardHistoryStore::makePreview(content, mimeType);
    beginInsertRows(QModelIndex(), 0, 0);
    Q_UNUSED(m_store.prependNew(content, mimeType, offeredTypes, preview, nowMs, key, false));
    endInsertRows();

    enforceCap();

    if (m_store.count() != beforeCount)
        Q_EMIT countChanged();
    Q_EMIT historyChanged();
}

void ClipboardHistoryModel::enforceCap()
{
    const uint32_t count = m_store.count();
    const uint32_t cap = m_store.maxEntries();
    if (count <= cap)
        return;

    const int first = static_cast<int>(cap);
    const int last = static_cast<int>(count - 1);
    beginRemoveRows(QModelIndex(), first, last);
    m_store.evictTailToCap();
    endRemoveRows();
}

} // namespace PhosphorServiceClipboard
