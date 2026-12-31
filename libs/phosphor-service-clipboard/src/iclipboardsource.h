// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) seam for the clipboard that the history model and
// ClipboardFormats use. Production wraps PhosphorWayland::ClipboardDevice (a
// data-control client). Tests use a fake and need no live compositor.

#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

namespace PhosphorServiceClipboard {

class IClipboardSource : public QObject
{
    Q_OBJECT

public:
    explicit IClipboardSource(QObject* parent = nullptr)
        : QObject(parent)
    {
    }
    // Out-of-line (defined in iclipboardsource.cpp) so it anchors the vtable and
    // gives AUTOMOC a translation unit for the Q_OBJECT metaobject.
    ~IClipboardSource() override;

    /// Asynchronously read the current selection as @p mimeType. Returns the id of
    /// the read, or 0 when none started.
    ///
    /// Contract: each started read emits `readFinished()` with its id exactly once,
    /// never before this function returns, unless `cancelRead()` ends it. It emits
    /// no other signal before it returns. The other program can also never finish,
    /// so a caller that waits for the end must cancel.
    [[nodiscard]] virtual quint64 read(const QString& mimeType, qint64 maxBytes) = 0;
    /// End the read @p id with no signal. Other ids do nothing.
    virtual void cancelRead(quint64 id) = 0;

    /// The selection is the one of the last `setSelection()`, as far as this program
    /// knows. Another program can already have replaced it.
    [[nodiscard]] virtual bool ownsSelection() const = 0;
    virtual void setSelection(const QMap<QString, QByteArray>& data) = 0;
    /// Take only the selection of `setSelection()` away.
    virtual void clearSelection() = 0;

Q_SIGNALS:
    /// The clipboard selection changed; @p mimeTypes lists the offered types
    /// (empty when cleared).
    void selectionChanged(const QStringList& mimeTypes);
    /// The end of a read. @p data is empty when @p ok is false.
    void readFinished(quint64 id, bool ok, const QByteArray& data);
};

} // namespace PhosphorServiceClipboard
