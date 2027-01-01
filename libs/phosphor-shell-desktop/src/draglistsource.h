// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorWayland/DragOfferReader.h>

#include <QByteArray>
#include <QObject>
#include <QString>

#include <expected>
#include <memory>

QT_BEGIN_NAMESPACE
class QDropEvent;
class QWindow;
QT_END_NAMESPACE

namespace PhosphorShellDesktop {

/// The answer for the end of a read: the list, or the reason for the log. The reason is empty when the drag ended.
[[nodiscard]] std::expected<QByteArray, QString> dragListFrom(PhosphorWayland::DragOfferReader::End end,
                                                              const QByteArray& data);

/// Reads the "text/uri-list" of a drag that comes from another program. The offscreen platform has no such drag, so
/// the tests have a source of their own.
class DragListSource : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// The number of the read, never 0, or the reason for the log. The answer comes later, with `finished()`.
    [[nodiscard]] virtual std::expected<quint64, QString> read(const QDropEvent& event) = 0;
    /// True when the read `id` is the last one, and `event` belongs to its drag.
    [[nodiscard]] virtual bool isReadOf(quint64 id, const QDropEvent& event) const = 0;
    virtual void cancel() = 0;
    /// Tells the compositor that the desktop can only copy. Call it last in the handler of each enter and each move
    /// that the desktop accepts for the drag of the last read. Without it, the other program can hear "move" with
    /// Shift, and delete its files.
    virtual void answerOnlyCopy(const QDropEvent& event) = 0;

    /// The source for the drags over a window.
    [[nodiscard]] static std::unique_ptr<DragListSource> make(QWindow* window);

Q_SIGNALS:
    /// `list` is as from dragListFrom(). A slot can delete this object.
    void finished(quint64 id, const std::expected<QByteArray, QString>& list);
};

} // namespace PhosphorShellDesktop
