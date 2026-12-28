// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"
#include "trashfolder.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>

class QSocketNotifier;

namespace PhosphorServiceFiles {

/// Counts the entries of each trash, and again after a change, in a thread of
/// its own.
///
/// A trash can come later: with a new disk, or with the first file that a
/// program moves there. So each folder above a trash has a watch too, and it
/// tells only the names on the way to the trash. The kernel tells when the
/// list of the disks changes.
class TrashWatcher : public QObject
{
    Q_OBJECT

public:
    TrashWatcher(TrashEnvironment environment, std::shared_ptr<const std::atomic<bool>> canceled);
    ~TrashWatcher() override;

    void scan();

Q_SIGNALS:
    void counted(qint64 count);
    /// The changes cannot be followed. Told once until a watch works again.
    void failed(const QString& reason);

private:
    /// The names that count in each watched folder. An empty name is each one.
    using Watches = QHash<int, QByteArrayList>;

    void open();
    void readEvents();
    void watchAll();
    void watchPlace(const TrashPlace& place, Watches& watches);
    void watch(const QByteArray& path, const QByteArray& name, Watches& watches);

    const TrashEnvironment m_environment;
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    QTimer m_scanTimer;
    Descriptor m_inotify;
    std::unique_ptr<QSocketNotifier> m_changes;
    /// The list of the disks. The kernel tells its change on this descriptor.
    Descriptor m_mounts;
    std::unique_ptr<QSocketNotifier> m_mountChanges;
    Watches m_watches;
    /// The `errno` value of the last watch that failed.
    int m_watchError = 0;
    bool m_warned = false;
};

} // namespace PhosphorServiceFiles
