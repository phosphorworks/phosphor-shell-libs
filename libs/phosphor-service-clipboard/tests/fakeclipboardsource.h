// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// A clipboard for the tests. It answers a read only when the test says so, as the
// real one never answers inside of read().

#include "iclipboardsource.h"

#include <QList>

#include <algorithm>
#include <limits>
#include <optional>

namespace PhosphorServiceClipboard {

class FakeClipboardSource : public IClipboardSource
{
public:
    struct Read
    {
        quint64 id = 0;
        QString type;
        QByteArray data; // of the selection at the start of the read
        qint64 maxBytes = 0;
    };

    [[nodiscard]] quint64 read(const QString& mimeType, qint64 maxBytes) override
    {
        if (types.indexOf(mimeType) < 0 || startsLeft-- <= 0) {
            return 0;
        }
        reads.append({++lastId, mimeType, data.value(mimeType), maxBytes});
        return lastId;
    }
    void cancelRead(quint64 id) override
    {
        if (reads.removeIf([id](const Read& read) {
                return read.id == id;
            })
            > 0) {
            canceled.append(id);
        }
    }
    [[nodiscard]] bool ownsSelection() const override
    {
        return own.has_value();
    }
    void setSelection(const QMap<QString, QByteArray>& contents) override
    {
        if (!isBroken) {
            own = contents;
        }
    }
    void clearSelection() override
    {
        if (own) {
            own.reset();
            ++clears;
        }
    }

    /// Another program copies.
    void pushSelection(const QStringList& mimeTypes, const QMap<QString, QByteArray>& contents)
    {
        own.reset();
        change(mimeTypes, contents);
    }
    /// The news of the selection of setSelection() or clearSelection().
    void pushOwn()
    {
        const auto contents = own.value_or(QMap<QString, QByteArray>());
        change(contents.keys(), contents);
    }
    /// Answers the read at @p index. False when there is none.
    bool answer(qsizetype index = 0, bool ok = true)
    {
        if (index >= reads.size()) {
            return false;
        }
        const Read read = reads.takeAt(index);
        const bool fits = ok && read.data.size() <= read.maxBytes;
        // A real failure has no bytes. This one has them, so that a test finds a use of them.
        Q_EMIT readFinished(read.id, fits, read.data);
        return true;
    }
    void answerAll()
    {
        while (answer()) { }
    }

    QStringList types;
    QMap<QString, QByteArray> data;
    QList<Read> reads;
    QList<quint64> canceled;
    quint64 lastId = 0;
    int startsLeft = std::numeric_limits<int>::max(); // a read after them does not start
    std::optional<QMap<QString, QByteArray>> own;
    bool isBroken = false;
    int clears = 0;

private:
    void change(const QStringList& mimeTypes, const QMap<QString, QByteArray>& contents)
    {
        types = mimeTypes;
        data = contents;
        Q_EMIT selectionChanged(mimeTypes);
    }
};

} // namespace PhosphorServiceClipboard
