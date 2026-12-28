// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/TrashState.h>

#include "trashwatcher.h"
#include "workerthreads.h"

#include <QLoggingCategory>

#include <atomic>
#include <utility>

namespace PhosphorServiceFiles {

namespace {
Q_LOGGING_CATEGORY(lcTrash, "phosphor.service.files.trash", QtWarningMsg)
}

struct TrashState::Watch
{
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// Lives in `thread`, and is deleted there.
    TrashWatcher* worker = new TrashWatcher(readTrashEnvironment(), canceled);
    WorkerThread thread{worker, QStringLiteral("trash-state"), canceled};
};

TrashState::TrashState(QObject* parent)
    : QObject(parent)
    , m_watch(std::make_unique<Watch>())
{
    connect(m_watch->worker, &TrashWatcher::counted, this, &TrashState::setCount);
    // Logged here, because a message from another thread is not safe with each
    // message handler.
    connect(m_watch->worker, &TrashWatcher::failed, this, [](const QString& reason) {
        qCWarning(lcTrash).noquote() << reason;
    });
    QMetaObject::invokeMethod(m_watch->worker, &TrashWatcher::scan, Qt::QueuedConnection);
}

TrashState::~TrashState() = default;

qint64 TrashState::count() const
{
    return m_count;
}

bool TrashState::isEmpty() const
{
    return m_count == 0;
}

void TrashState::setCount(qint64 count)
{
    const qint64 before = std::exchange(m_count, count);
    if (before == count) {
        return;
    }
    Q_EMIT countChanged();
    if ((before == 0) != (count == 0)) {
        Q_EMIT isEmptyChanged();
    }
}

} // namespace PhosphorServiceFiles
