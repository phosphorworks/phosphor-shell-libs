// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) QAbstractListModel adapter over ClipboardHistoryStore.
// Watches an IClipboardSource, serializes asynchronous selection reads, and
// translates store mutations into QAbstractItemModel notifications.

#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>

#include "clipboardentry.h"
#include "iclipboardsource.h"

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QTimer>

#include <chrono>

namespace PhosphorServiceClipboard {

class ClipboardHistoryModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        PreviewRole = Qt::UserRole + 1,
        MimeTypeRole,
        OfferedTypesRole,
        TimestampRole,
        SizeRole,
    };

    explicit ClipboardHistoryModel(QObject* parent = nullptr);
    ~ClipboardHistoryModel() override;

    /// Watch @p source for selection changes and record each new selection.
    /// Passing nullptr detaches from the current source.
    void setSource(IClipboardSource* source);

    /// How long a read goes on after the next selection came. Default 5 seconds. The
    /// history has one read at a time, so another program that never finishes would
    /// else stop it.
    void setReadGrace(std::chrono::milliseconds grace);

    /// Maximum number of entries kept. Default 100. Lowering it evicts oldest rows immediately.
    void setMaxEntries(int max);

    /// Read-only access to the underlying data-oriented history store.
    [[nodiscard]] const ClipboardHistoryStore& store() const noexcept;

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Full entry at @p row, or a default-constructed entry when out of range.
    [[nodiscard]] ClipboardEntry entryAt(int row) const;
    /// Snapshot of all entries (most-recent first), for persistence.
    [[nodiscard]] QList<ClipboardEntry> entries() const;
    /// Replace the entries (most-recent first), e.g. seeding from disk on startup.
    /// Trims to the cap without emitting historyChanged.
    void setEntries(const QList<ClipboardEntry>& entries);

    /// Remove the entry at @p row. Out-of-range rows are ignored.
    void removeAt(int row);
    /// Remove every entry.
    void clear();

Q_SIGNALS:
    void countChanged();
    /// Emitted when history changes via capture, dedup move, removal, clear, or cap eviction.
    void historyChanged();

private:
    void onSelectionChanged(const QStringList& mimeTypes);
    void onReadFinished(quint64 id, bool ok, const QByteArray& data);
    void giveUpRead();
    void cancelRead();
    void startNextRead();
    void recordEntry(const QByteArray& content, const QString& mimeType, const QStringList& offeredTypes);
    void enforceCap();

    QPointer<IClipboardSource> m_source;
    ClipboardHistoryStore m_store;

    // One read at a time, so that the entries come in the order of the selections.
    QStringList m_latestTypes;
    QStringList m_readTypes;
    QString m_readMime;
    quint64 m_readId = 0; // 0 is no read
    bool m_selectionChangedWhileReading = false;
    QTimer m_grace; // runs from the first change during a read
};

} // namespace PhosphorServiceClipboard
