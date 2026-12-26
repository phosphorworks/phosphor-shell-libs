// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceClipboard/ClipboardService.h>

#include "clipboardhistorymodel.h"
#include "clipboardstore.h"
#include "waylandclipboardsource.h"

#include <QByteArray>
#include <QMap>

namespace PhosphorServiceClipboard {

class ClipboardService::Private
{
public:
    ClipboardHistoryModel model;
    ClipboardStore store{ClipboardStore::defaultDirectory()};
    WaylandClipboardSource source;
};

ClipboardService::ClipboardService(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    // Seed from disk first (setEntries does not emit historyChanged, so this does
    // not trigger an immediate re-save), then watch the live clipboard.
    d->model.setEntries(d->store.load());
    d->model.setSource(&d->source);

    connect(&d->model, &ClipboardHistoryModel::countChanged, this, &ClipboardService::countChanged);
    connect(&d->model, &ClipboardHistoryModel::historyChanged, this, [this] {
        d->store.save(d->model.entries());
    });
}

ClipboardService::~ClipboardService() = default;

bool ClipboardService::isSupported() const
{
    return PhosphorWayland::ClipboardDevice::isSupported();
}

QAbstractItemModel* ClipboardService::history() const
{
    return &d->model;
}

const ClipboardHistoryStore& ClipboardService::historyStore() const noexcept
{
    return d->model.store();
}

int ClipboardService::count() const
{
    return d->model.rowCount();
}

bool ClipboardService::copy(int index)
{
    const ClipboardEntry entry = d->model.entryAt(index);
    if (entry.content.isEmpty() || entry.mimeType.isEmpty())
        return false;
    // Re-offer the materialized type. A loopback selection event re-reads it, but
    // dedup just moves the entry to the front rather than duplicating it.
    d->source.setSelection({{entry.mimeType, entry.content}});
    return true;
}

bool ClipboardService::copyText(const QString& text)
{
    if (text.isEmpty() || !isSupported())
        return false;
    const QByteArray utf8 = text.toUtf8();
    d->source.setSelection({
        {QStringLiteral("text/plain;charset=utf-8"), utf8},
        {QStringLiteral("text/plain"), utf8},
    });
    return true;
}

bool ClipboardService::remove(int index)
{
    if (index < 0 || index >= d->model.rowCount())
        return false;
    // The files first, so that no text stays there without the user knowing.
    QList<ClipboardEntry> entries = d->model.entries();
    entries.removeAt(index);
    if (!d->store.save(entries))
        return false;
    d->model.removeAt(index);
    return true;
}

bool ClipboardService::clear()
{
    if (!d->store.save({}))
        return false;
    d->model.clear();
    return true;
}

} // namespace PhosphorServiceClipboard
