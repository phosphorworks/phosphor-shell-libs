// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileProperties.h>

#include "propertyreader.h"
#include "workerthreads.h"

#include <QDir>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace PhosphorServiceFiles {

namespace {

/// The most threads at a time. Each one before the newest can hang on its disk.
constexpr std::size_t kMaxRuns = 4;

} // namespace

/// The threads of the reads. Only the newest read has a turn to speak. An older one ends when its disk lets it.
class FileProperties::Reads
{
public:
    explicit Reads(FileProperties* owner)
        : m_owner(owner)
    {
    }
    Q_DISABLE_COPY_MOVE(Reads)
    ~Reads()
    {
        // All at once, so that the end waits only one time for the disks that hang.
        for (const Run& run : m_runs) {
            run.thread->stop();
        }
    }

    [[nodiscard]] const QString& folder() const
    {
        return m_folder;
    }
    void setFolder(const QString& folder)
    {
        stop();
        m_folder = folder;
    }

    quint64 read(const QByteArrayList& fileNames, const QStringList& fileIds)
    {
        stop();
        m_present = ++m_lastId;
        m_waiting = PropertyRequest{m_present, m_folder, QDir::homePath(), fileNames, fileIds};
        startWaiting();
        return m_present;
    }

    void stop()
    {
        m_present = 0;
        m_waiting.reset();
        for (const Run& run : m_runs) {
            *run.canceled = true;
        }
    }

private:
    struct Run
    {
        quint64 id = 0;
        std::shared_ptr<std::atomic<bool>> canceled;
        std::unique_ptr<WorkerThread> thread;
    };

    void startWaiting()
    {
        if (!m_waiting || m_runs.size() >= kMaxRuns) {
            return;
        }
        PropertyRequest request = *std::exchange(m_waiting, std::nullopt);
        const quint64 id = request.id;
        const auto canceled = std::make_shared<std::atomic<bool>>(false);
        auto* const worker = new PropertyReader(canceled);
        // A signal of the thread can be in the queue at a stop(). So the number decides here, and not in the thread.
        connect(worker, &PropertyReader::found, m_owner, [this](const FilePropertiesResult& result) {
            if (result.id == m_present) {
                Q_EMIT m_owner->found(result);
            }
        });
        connect(worker, &PropertyReader::sized, m_owner, [this](quint64 number, quint64 size) {
            if (number == m_present) {
                Q_EMIT m_owner->sized(number, size);
            }
        });
        connect(worker, &PropertyReader::unsized, m_owner, [this](quint64 number) {
            if (number == m_present) {
                Q_EMIT m_owner->unsized(number);
            }
        });
        connect(worker, &PropertyReader::ended, m_owner, [this, id] {
            std::erase_if(m_runs, [id](const Run& run) {
                return run.id == id;
            });
            startWaiting();
        });
        QMetaObject::invokeMethod(
            worker,
            [worker, request = std::move(request)] {
                worker->read(request);
            },
            Qt::QueuedConnection);
        m_runs.push_back(
            {id, canceled, std::make_unique<WorkerThread>(worker, QStringLiteral("file-properties"), canceled)});
    }

    FileProperties* const m_owner;
    QString m_folder;
    quint64 m_lastId = 0;
    /// The read whose signals count, or 0.
    quint64 m_present = 0;
    /// The newest read, when there was no thread for it.
    std::optional<PropertyRequest> m_waiting;
    std::vector<Run> m_runs;
};

FileProperties::FileProperties(QObject* parent)
    : QObject(parent)
    , m_reads(std::make_unique<Reads>(this))
{
}

FileProperties::~FileProperties() = default;

QString FileProperties::folder() const
{
    return m_reads->folder();
}

void FileProperties::setFolder(const QString& folder)
{
    if (folder != m_reads->folder()) {
        m_reads->setFolder(folder);
        Q_EMIT folderChanged();
    }
}

quint64 FileProperties::read(const QByteArrayList& fileNames, const QStringList& fileIds)
{
    return m_reads->read(fileNames, fileIds);
}

void FileProperties::stop()
{
    m_reads->stop();
}

} // namespace PhosphorServiceFiles
