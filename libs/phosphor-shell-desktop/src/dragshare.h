// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "icondrag.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>

class QDrag;

namespace PhosphorShellDesktop {

/// The longest wait of the interface for a key, one time for each drag.
inline constexpr int kKeyWaitMs = 20;

/// Lets browsers in a sandbox read the files of one drag. It lives as long as the drag.
///
/// The service of the app does the work, for example `FileShare` of phosphor-service-files. This
/// library does not know its class, so it calls these methods by their names:
///
///   - `quint64 prepare(QByteArrayList names, QStringList fileIds)` at the start. With 0, the drag
///     offers no key.
///   - `share(quint64 id)` when the drag has left the windows of this program, one time at most.
///   - `QByteArray waitForKey(quint64 id, int limitMs)` when another program asks for the key before
///     it is there, one time at most. It gives the key, or nothing when the time is over.
///   - `end(quint64 id)` at the end of the drag, however it ends.
///   - The signal `keyReady(quint64 id, QByteArray key)` gives the key for the other programs.
///
/// Some programs ask only at the moment when the drag enters their window, which is before the key
/// is there. Qt needs the answer at once, so the thread of the interface waits then. After one wait
/// with no key, the drag gives none any more, and the other program can take the list of the files.
class DragShare : public QObject
{
    Q_OBJECT

public:
    /// Without a service, nothing happens. The same is true for an object with no such `prepare()`,
    /// and Qt writes a warning to the log then. `data` belongs to the drag.
    DragShare(QObject* service, const QDrag* drag, IconDragData* data);
    ~DragShare() override;

    bool eventFilter(QObject* watched, QEvent* event) override;

private Q_SLOTS:
    void takeKey(quint64 id, const QByteArray& key);

private:
    /// Gives the files to the service, one time.
    void share();
    /// Does that when the drag is not above this program.
    void look();
    /// The answer to a program that asks for the key.
    QByteArray keyForQuestion();

    QPointer<QObject> m_service;
    QPointer<IconDragData> m_data;
    quint64 m_id = 0;
    QByteArray m_key;
    /// The window of this program below the drag. A fast drag never has one: the first event can come
    /// when it is above another program. No leave comes from a window that goes away.
    QPointer<QObject> m_window;
    bool m_isShared = false;
    /// The drop was on this program.
    bool m_isDropped = false;
    bool m_hasWaited = false;
};

} // namespace PhosphorShellDesktop
