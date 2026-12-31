// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileShare.h>

#include "fileshareworker.h"
#include "keygate.h"
#include "nametext.h"
#include "workerthreads.h"

#include <QDir>

#include <atomic>
#include <chrono>
#include <optional>
#include <utility>

namespace PhosphorServiceFiles {

struct FileShare::Queue
{
    explicit Queue(std::chrono::milliseconds portalLimit)
        : worker(new FileShareWorker(wanted, canceled, gate, portalLimit))
    {
    }

    std::shared_ptr<std::atomic<quint64>> wanted = std::make_shared<std::atomic<quint64>>(0);
    /// The exit of the program sets it, also while a drag runs.
    std::shared_ptr<std::atomic<bool>> canceled = std::make_shared<std::atomic<bool>>(false);
    /// The worker has it too, because a worker that hangs can live longer than this.
    std::shared_ptr<KeyGate> gate = std::make_shared<KeyGate>();
    /// Lives in `thread`, and is deleted there.
    FileShareWorker* const worker;
    WorkerThread thread{worker, QStringLiteral("file-share"), canceled};
};

namespace {

std::optional<std::vector<SharedFile>> shareable(const QByteArrayList& names, const QStringList& ids)
{
    if (names.isEmpty() || names.size() > kMaxSharedFiles || names.size() != ids.size()) {
        return std::nullopt;
    }
    std::vector<SharedFile> files;
    files.reserve(names.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        const std::optional<NodeId> id = nodeIdFromText(ids[i]);
        if (!id || !checkNameOfEntry(names[i]) || !QUtf8StringView(names[i]).isValidUtf8()
            || names[i].toLower().endsWith(".desktop")) {
            return std::nullopt;
        }
        files.push_back({names[i], *id});
    }
    return files;
}

} // namespace

FileShare::FileShare(QObject* parent)
    : FileShare(std::chrono::seconds(2), parent)
{
}

FileShare::FileShare(std::chrono::milliseconds portalLimit, QObject* parent)
    : QObject(parent)
    , m_queue(std::make_unique<Queue>(portalLimit))
{
    // A signal can be on its way when the drag ends.
    connect(m_queue->worker, &FileShareWorker::keyReady, this, [this](quint64 id, const QByteArray& key) {
        if (id == m_id) {
            Q_EMIT keyReady(id, key);
        }
    });
    connect(m_queue->worker, &FileShareWorker::failed, this, [this](quint64 id, const QString& reason) {
        if (id == m_id) {
            Q_EMIT failed(id, reason);
        }
    });
}

FileShare::~FileShare()
{
    end(m_id);
}

QString FileShare::folder() const
{
    return m_folder;
}

void FileShare::setFolder(const QString& folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    Q_EMIT folderChanged();
}

quint64 FileShare::prepare(const QByteArrayList& fileNames, const QStringList& fileIds)
{
    end(m_id);
    m_lateId = 0;
    std::optional<std::vector<SharedFile>> files = shareable(fileNames, fileIds);
    if (!files) {
        return 0;
    }
    m_id = ++m_lastId;
    m_isShared = false;
    *m_queue->wanted = m_id;
    m_queue->gate->start(m_id);
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker,
         request =
             FileShareRequest{.id = m_id, .folder = m_folder, .home = QDir::homePath(), .files = std::move(*files)}] {
            worker->prepare(request);
        },
        Qt::QueuedConnection);
    return m_id;
}

void FileShare::share(quint64 id)
{
    if (id == 0 || id != m_id) {
        return;
    }
    m_isShared = true;
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, id] {
            worker->share(id);
        },
        Qt::QueuedConnection);
}

QByteArray FileShare::waitForKey(quint64 id, int limitMs)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(limitMs);
    if (id == 0 || id != m_id || !m_isShared) {
        return {};
    }
    const std::optional<QByteArray> key = m_queue->gate->wait(until);
    if (!key) {
        end(id);
        m_lateId = id;
        // The caller is not ready for a signal here.
        QMetaObject::invokeMethod(
            this,
            [this, id] {
                if (m_lateId == id) {
                    m_lateId = 0;
                    Q_EMIT failed(id, QStringLiteral("The portal did not take the files in time"));
                }
            },
            Qt::QueuedConnection);
    }
    return key.value_or(QByteArray());
}

void FileShare::end(quint64 id)
{
    if (id == m_lateId) {
        m_lateId = 0;
    }
    if (id == 0 || id != m_id) {
        return;
    }
    m_id = 0;
    *m_queue->wanted = 0;
    QMetaObject::invokeMethod(
        m_queue->worker,
        [worker = m_queue->worker, id] {
            worker->end(id);
        },
        Qt::QueuedConnection);
}

} // namespace PhosphorServiceFiles
