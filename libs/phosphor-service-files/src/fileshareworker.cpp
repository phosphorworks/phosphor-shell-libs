// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fileshareworker.h"

#include "actionfolder.h"
#include "entrymove.h"
#include "keygate.h"
#include "nametext.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <expected>
#include <iterator>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

namespace PhosphorServiceFiles {

namespace {

/// Longer than each key of the portal.
constexpr qsizetype kMaxKeyLength = 1024;
/// The reference bus takes no message with more open files.
constexpr std::ptrdiff_t kFilesOfAMessage = 16;

QDBusMessage portalCall(const QString& method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Documents"),
                                          QStringLiteral("/org/freedesktop/portal/documents"),
                                          QStringLiteral("org.freedesktop.portal.FileTransfer"), method);
}

/// Opens the regular file with this id. It follows no link.
std::expected<Descriptor, QString> openShared(const Descriptor& folder, const SharedFile& file)
{
    const auto check = [&file](const std::expected<Node, int>& node) -> std::expected<void, QString> {
        if (!node) {
            return std::unexpected(quotedName(file.name) + QLatin1String(" cannot be read: ")
                                   + errorText(node.error()));
        }
        if (!S_ISREG(node->mode)) {
            return std::unexpected(quotedName(file.name) + QLatin1String(" is not a regular file"));
        }
        if (node->id != file.id) {
            return std::unexpected(quotedName(file.name) + QLatin1String(" is another file now"));
        }
        return {};
    };
    // First with no open: the open of a device can do something.
    if (const auto fits = check(nodeAt(folder.get(), file.name)); !fits) {
        return std::unexpected(fits.error());
    }
    Descriptor opened(::openat(folder.get(), file.name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!opened.isValid()) {
        return std::unexpected(quotedName(file.name) + QLatin1String(" cannot be opened: ") + errorText(errno));
    }
    if (const auto fits = check(nodeOf(opened.get())); !fits) {
        return std::unexpected(fits.error());
    }
    return opened;
}

} // namespace

FileShareWorker::FileShareWorker(std::shared_ptr<const std::atomic<quint64>> wanted,
                                 std::shared_ptr<const std::atomic<bool>> canceled, std::shared_ptr<KeyGate> gate,
                                 std::chrono::milliseconds portalLimit)
    : m_wanted(std::move(wanted))
    , m_canceled(std::move(canceled))
    , m_gate(std::move(gate))
    , m_portalLimit(portalLimit)
    , m_bus(QString()) // not connected
{
    qDBusRegisterMetaType<QList<QDBusUnixFileDescriptor>>();
}

FileShareWorker::~FileShareWorker()
{
    if (m_transfer) {
        end(m_transfer->id);
    }
    leaveBus();
}

void FileShareWorker::prepare(const FileShareRequest& request)
{
    // The portal hangs with the files of an earlier drag. Without a new connection, each drag would keep more of them.
    if (m_openCalls > 0) {
        leaveBus();
    }
    m_transfer.emplace().id = request.id;
    const auto folder = openActionFolder(request.folder, request.home);
    if (!folder) {
        fail(folder.error().reason);
        return;
    }
    for (const SharedFile& file : request.files) {
        // A slow disk can need longer than the drag.
        if (!isWanted(request.id)) {
            m_transfer.reset();
            return;
        }
        auto opened = openShared(*folder, file);
        if (!opened) {
            fail(opened.error());
            return;
        }
        m_transfer->files.push_back(std::move(*opened));
    }
    if (!isWanted(request.id)) {
        m_transfer.reset();
        return;
    }
    startTransfer();
}

void FileShareWorker::share(quint64 id)
{
    if (isAt(id, Step::Empty)) {
        goTo(Step::Adding);
        addFiles();
    } else if (isAt(id, Step::Starting)) {
        m_transfer->isWanted = true;
    }
}

void FileShareWorker::end(quint64 id)
{
    if (!m_transfer || m_transfer->id != id) {
        return;
    }
    // With no key yet, the answer of the portal ends the transfer.
    if (!m_transfer->key.isEmpty()) {
        stopTransfer(m_transfer->key);
    }
    m_transfer.reset();
}

bool FileShareWorker::isWanted(quint64 id) const
{
    return *m_wanted == id && !*m_canceled;
}

bool FileShareWorker::isAt(quint64 id, Step step) const
{
    return m_transfer && m_transfer->id == id && m_transfer->step == step;
}

bool FileShareWorker::connectToBus()
{
    if (m_bus.isConnected()) {
        return true;
    }
    static std::atomic<int> s_count = 0;
    leaveBus();
    m_busName = QStringLiteral("phosphor-file-share-%1").arg(++s_count);
    m_bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_busName);
    return m_bus.isConnected();
}

void FileShareWorker::leaveBus()
{
    if (!m_busName.isEmpty()) {
        m_bus = QDBusConnection(QString());
        QDBusConnection::disconnectFromBus(m_busName);
        m_busName.clear();
    }
    // A call that waits keeps its message, with the files.
    const auto watchers = findChildren<QDBusPendingCallWatcher*>();
    for (QDBusPendingCallWatcher* const watcher : watchers) {
        watcher->disconnect(this);
        watcher->deleteLater();
    }
    m_openCalls = 0;
}

void FileShareWorker::goTo(Step step)
{
    m_transfer->step = step;
    QTimer::singleShot(m_portalLimit, this, [this, id = m_transfer->id, step] {
        if (isAt(id, step)) {
            fail(QStringLiteral("The portal does not answer"));
        }
    });
}

void FileShareWorker::call(const QDBusMessage& message, std::function<void(const QDBusMessage&)> answer)
{
    // With a time limit in the call, Qt drops a late answer, and a late transfer would never end.
    auto* const watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, INT_MAX), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, answer = std::move(answer)] {
        watcher->deleteLater();
        answer(watcher->reply());
    });
}

void FileShareWorker::startTransfer()
{
    if (!connectToBus()) {
        fail(QStringLiteral("There is no session bus"));
        return;
    }
    QDBusMessage message = portalCall(QStringLiteral("StartTransfer"));
    // More than one read of a key must work, because a drag can enter a window again.
    message.setArguments({QVariantMap{{QStringLiteral("writable"), false}, {QStringLiteral("autostop"), false}}});
    goTo(Step::Starting);
    call(message, [this, id = m_transfer->id](const QDBusMessage& answer) {
        const QString key =
            answer.type() == QDBusMessage::ReplyMessage ? answer.arguments().value(0).toString() : QString();
        if (!isAt(id, Step::Starting)) {
            if (!key.isEmpty()) {
                stopTransfer(key);
            }
            return;
        }
        if (key.size() > kMaxKeyLength) {
            stopTransfer(key);
        }
        if (key.isEmpty() || key.size() > kMaxKeyLength) {
            fail(QLatin1String("The portal gives no transfer: ") + displayText(answer.errorMessage()));
            return;
        }
        m_transfer->key = key;
        m_transfer->step = Step::Empty;
        if (m_transfer->isWanted) {
            goTo(Step::Adding);
            addFiles();
        }
    });
}

void FileShareWorker::addFiles()
{
    std::vector<Descriptor>& left = m_transfer->files;
    const auto end = left.begin() + std::min(std::ssize(left), kFilesOfAMessage);
    QList<QDBusUnixFileDescriptor> files;
    for (auto file = left.begin(); file != end; ++file) {
        QDBusUnixFileDescriptor given;
        given.giveFileDescriptor(file->release());
        files.append(given);
    }
    left.erase(left.begin(), end);
    QDBusMessage message = portalCall(QStringLiteral("AddFiles"));
    message.setArguments({m_transfer->key, QVariant::fromValue(files), QVariantMap()});
    ++m_openCalls;
    call(message, [this, id = m_transfer->id](const QDBusMessage& answer) {
        --m_openCalls;
        if (!isAt(id, Step::Adding)) {
            return; // the transfer has ended
        }
        if (answer.type() != QDBusMessage::ReplyMessage) {
            fail(QLatin1String("The portal does not take the files: ") + displayText(answer.errorMessage()));
        } else if (!m_transfer->files.empty()) {
            addFiles();
        } else {
            m_transfer->step = Step::Shared;
            const QByteArray key = m_transfer->key.toUtf8();
            m_gate->open(id, key);
            Q_EMIT keyReady(id, key);
        }
    });
}

void FileShareWorker::stopTransfer(const QString& key)
{
    QDBusMessage message = portalCall(QStringLiteral("StopTransfer"));
    message.setArguments({key});
    m_bus.asyncCall(message);
}

void FileShareWorker::fail(const QString& reason)
{
    const quint64 id = m_transfer->id;
    // The files before the bad one are in the transfer.
    end(id);
    m_gate->open(id, {});
    Q_EMIT failed(id, reason);
}

} // namespace PhosphorServiceFiles
