// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <PhosphorServiceFiles/NodeId.h>

#include <QByteArray>
#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QDBusMessage;

namespace PhosphorServiceFiles {

class KeyGate;

struct SharedFile
{
    QByteArray name;
    NodeId id;
};

/// One drag. It holds all that the worker needs.
struct FileShareRequest
{
    quint64 id = 0;
    QString folder;
    QString home;
    std::vector<SharedFile> files;
};

/// Talks to the portal for one drag at a time, in a thread of its own. It never waits for an
/// answer. The files that it opened are closed when the portal got them.
class FileShareWorker : public QObject
{
    Q_OBJECT

public:
    /// `wanted` is the id of the drag that runs. Another thread can change it.
    /// `canceled` tells that the program ends. `prepare()` then opens no more files and makes no first call to the
    /// portal. The other calls wait for nothing.
    /// `gate` gets the key or the failure of each drag.
    /// `portalLimit` is how long the portal can take for the transfer, and then for all the files.
    FileShareWorker(std::shared_ptr<const std::atomic<quint64>> wanted,
                    std::shared_ptr<const std::atomic<bool>> canceled, std::shared_ptr<KeyGate> gate,
                    std::chrono::milliseconds portalLimit);
    ~FileShareWorker() override;

    void prepare(const FileShareRequest& request);
    void share(quint64 id);
    void end(quint64 id);

Q_SIGNALS:
    void keyReady(quint64 id, const QByteArray& key);
    void failed(quint64 id, const QString& reason);

private:
    enum class Step : quint8 {
        /// The portal makes the empty transfer.
        Starting,
        /// The transfer is there, with no file.
        Empty,
        /// The portal looks at the files.
        Adding,
        Shared,
    };
    struct Transfer
    {
        quint64 id = 0;
        Step step = Step::Starting;
        std::vector<Descriptor> files;
        /// The drag has left before the transfer was there.
        bool isWanted = false;
        QString key;
    };

    [[nodiscard]] bool isWanted(quint64 id) const;
    [[nodiscard]] bool isAt(quint64 id, Step step) const;
    bool connectToBus();
    /// No answer comes after it, and nothing keeps a file open.
    void leaveBus();
    /// The step waits for the portal, for `m_portalLimit` at most.
    void goTo(Step step);
    /// Calls the portal. `answer` gets each answer, also a late one.
    void call(const QDBusMessage& message, std::function<void(const QDBusMessage&)> answer);
    void startTransfer();
    /// Gives the next files, and calls itself again until the portal has all of them.
    void addFiles();
    void stopTransfer(const QString& key);
    void fail(const QString& reason);

    const std::shared_ptr<const std::atomic<quint64>> m_wanted;
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    const std::shared_ptr<KeyGate> m_gate;
    const std::chrono::milliseconds m_portalLimit;
    /// Of this object only. When it closes, the portal drops the transfers that it has.
    QDBusConnection m_bus;
    QString m_busName;
    /// The calls on this connection that have files and no answer. They keep the files open.
    int m_openCalls = 0;
    std::optional<Transfer> m_transfer;
};

} // namespace PhosphorServiceFiles
