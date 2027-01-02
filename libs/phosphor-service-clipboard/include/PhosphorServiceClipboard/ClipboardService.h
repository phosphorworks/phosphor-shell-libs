// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>
#include <PhosphorServiceClipboard/phosphorserviceclipboard_export.h>

#include <QAbstractItemModel>
#include <QObject>

#include <memory>

namespace PhosphorServiceClipboard {

/**
 * @brief Clipboard-history host for Phosphor-based desktop shells.
 *
 * Watches the session clipboard through `phosphor-wayland`'s `ClipboardDevice`
 * (a data-control client), keeps a de-duplicated, capped, on-disk history,
 * and can re-apply any entry. It is the policy / history / persistence layer over
 * the raw device; it composes the device rather than binding the protocol itself,
 * so its public surface is a clean Qt/QML type with no Wayland types leaking out.
 *
 * The history loads from disk on construction and persists on every change. A
 * dialog binds `history` (a model with `preview` / `mimeType` / `offeredTypes` /
 * `timestamp` / `size` roles, most-recent first) and calls `copy(index)` to paste an entry
 * back. Sensitive selections (password-manager hints) are never read or kept.
 */
class PHOSPHORSERVICECLIPBOARD_EXPORT ClipboardService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool supported READ isSupported CONSTANT)
    Q_PROPERTY(QAbstractItemModel* history READ history CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit ClipboardService(QObject* parent = nullptr);
    ~ClipboardService() override;

    /// Whether the compositor advertises a data-control protocol this service
    /// builds on (`ext-data-control-v1`, or the older `wlr-data-control`). When false the service constructs but stays
    /// inert (the persisted history still loads and is readable).
    [[nodiscard]] bool isSupported() const;

    /// The history list model (most-recent first). Owned by the service.
    [[nodiscard]] QAbstractItemModel* history() const;

    /// Read-only access to the underlying data-oriented history store.
    [[nodiscard]] const ClipboardHistoryStore& historyStore() const noexcept;

    /// Number of entries in the history.
    [[nodiscard]] int count() const;

    /// Re-apply the entry at @p index to the clipboard selection.
    ///
    /// Returns false when the index is out of range or the entry carries no
    /// content or mime type, so a caller can tell a real copy from a silently
    /// ignored one. The launcher needs that distinction: it keeps its surface
    /// open on a refused activation rather than closing on a no-op.
    Q_INVOKABLE bool copy(int index);
    /// Offer @p text directly on the Wayland clipboard selection as UTF-8
    /// plain text. Returns false when @p text is empty or data-control is
    /// unavailable.
    Q_INVOKABLE bool copyText(const QString& text);
    /// Remove the entry at @p index from the history (and disk). Returns
    /// false when the index is out of range or the files could not be changed,
    /// and then the history keeps the entry.
    Q_INVOKABLE bool remove(int index);
    /// Clear the entire history (and disk). Returns false when the files could
    /// not be cleared, and then the history keeps its entries. A part of the
    /// files can be gone then, and the next call tries the rest.
    Q_INVOKABLE bool clear();

Q_SIGNALS:
    void countChanged();

private:
    Q_DISABLE_COPY_MOVE(ClipboardService)

    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceClipboard
