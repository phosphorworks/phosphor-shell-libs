// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceClipboard/ClipboardFormats.h>
#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>

#include "waylandclipboardsource.h"

#include <PhosphorWayland/ClipboardDevice.h>

#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QPointer>

#include <utility>

namespace PhosphorServiceClipboard {

struct ClipboardFormats::State
{
    std::unique_ptr<IClipboardSource> source;
    QStringList formats;

    /// The present content. The number is 0 before the first one.
    quint64 number = 0;
    QStringList offered;
    /// The formats that are not read yet, by the id of the read.
    QHash<quint64, QString> reads;
    /// The ones that are.
    QVariantMap contents;
};

ClipboardFormats::ClipboardFormats(QObject* parent)
    : ClipboardFormats(std::make_unique<WaylandClipboardSource>(), parent)
{
}

ClipboardFormats::ClipboardFormats(std::unique_ptr<IClipboardSource> source, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<State>())
{
    d->source = std::move(source);
    connect(d->source.get(), &IClipboardSource::selectionChanged, this, [this](const QStringList& mimeTypes) {
        d->offered = mimeTypes;
        begin();
    });
    connect(d->source.get(), &IClipboardSource::readFinished, this, &ClipboardFormats::finishRead);
}

ClipboardFormats::~ClipboardFormats() = default;

bool ClipboardFormats::isSupported() const
{
    return PhosphorWayland::ClipboardDevice::isSupported();
}

QStringList ClipboardFormats::formats() const
{
    return d->formats;
}

void ClipboardFormats::setFormats(const QStringList& formats)
{
    if (d->formats == formats) {
        return;
    }
    d->formats = formats;
    const QPointer<ClipboardFormats> guard(this);
    if (d->number > 0) {
        begin();
    }
    if (guard) {
        Q_EMIT formatsChanged();
    }
}

bool ClipboardFormats::write(const QVariantMap& contents)
{
    if (contents.isEmpty()) {
        d->source->clearSelection();
        return true;
    }
    QMap<QString, QByteArray> data;
    for (auto it = contents.cbegin(); it != contents.cend(); ++it) {
        data.insert(it.key(), it->toByteArray());
    }
    // It can also bring the news of another content, and a slot can delete this object.
    const QPointer<ClipboardFormats> guard(this);
    d->source->setSelection(data);
    return guard && d->source->ownsSelection();
}

bool ClipboardFormats::replaceOwn(const QVariantMap& contents)
{
    return d->source->ownsSelection() && write(contents);
}

/// The present content is new, or the formats are.
void ClipboardFormats::begin()
{
    stopReads();
    const quint64 number = ++d->number;
    const QPointer<ClipboardFormats> guard(this);
    Q_EMIT contentsChanged(number, {});
    // A slot can write, which brings the next content here.
    if (!guard || d->number != number || ClipboardHistoryStore::isSensitiveSelection(d->offered)) {
        return;
    }
    for (const QString& format : std::as_const(d->formats)) {
        if (!d->offered.contains(format)) {
            continue;
        }
        const quint64 id = d->source->read(format, MaxFormatBytes);
        if (id == 0) {
            stopReads();
            return;
        }
        d->reads.insert(id, format);
    }
}

void ClipboardFormats::finishRead(quint64 id, bool ok, const QByteArray& data)
{
    const QString format = d->reads.take(id);
    if (format.isEmpty()) {
        return;
    }
    // No bytes can also mean that the other program ended. The other formats alone could
    // mean something else, such as a copy and not a cut.
    if (!ok || data.isEmpty()) {
        stopReads();
        return;
    }
    d->contents.insert(format, data);
    if (d->reads.isEmpty()) {
        Q_EMIT contentsChanged(d->number, std::exchange(d->contents, {}));
    }
}

void ClipboardFormats::stopReads()
{
    for (auto it = d->reads.cbegin(); it != d->reads.cend(); ++it) {
        d->source->cancelRead(it.key());
    }
    d->reads.clear();
    d->contents.clear();
}

} // namespace PhosphorServiceClipboard
