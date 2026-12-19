// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNotifications/NotificationServer.h>

#include <PhosphorServiceNotifications/Notification.h>
#include <PhosphorServiceNotifications/NotificationModel.h>

#include "NotificationsAdaptor.h"

#include <PhosphorServiceIconTheme/IconThemeResolver.h>

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <utility>
#include <vector>

namespace {
constexpr auto kServiceName = "org.freedesktop.Notifications";

/// The desktop file ID that a `desktop-entry` hint names, without a trailing
/// ".desktop", or empty when the hint is not one: 1 to 255 bytes of
/// [A-Za-z0-9._-]. Any program on the session bus sets the hint, and
/// consumers pass it on, for example as the app ID of an activation request.
QString desktopFileId(QString hint)
{
    if (hint.endsWith(QLatin1String(".desktop")))
        hint.chop(8);
    if (hint.isEmpty() || hint.size() > 255)
        return {};
    for (const QChar c : std::as_const(hint)) {
        const char16_t u = c.unicode();
        const bool allowed = (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z') || (u >= u'0' && u <= u'9')
            || u == u'.' || u == u'_' || u == u'-';
        if (!allowed)
            return {};
    }
    return hint;
}
constexpr auto kObjectPath = "/org/freedesktop/Notifications";

// GetServerInformation fields. The version tracks the library VERSION; the spec
// version is the level this server implements.
constexpr auto kServerName = "Phosphor";
constexpr auto kServerVendor = "phosphor-works";
constexpr auto kServerVersion = "0.1.0";
// The org.freedesktop.Notifications spec level this server is compliant with.
// 1.3 (Aug 2024) is the current spec; the ActivationToken signal we implement
// is its defining addition over 1.2.
constexpr auto kSpecVersion = "1.3";

// Default icon-resolution size for image-path-as-icon-name. The full-fidelity
// route is the image-data hint; a name resolves to a reasonable static size and
// the raw app_icon / hint strings stay available for a consumer that wants to
// re-resolve at its own scale.
constexpr int kIconResolveSize = 64;

Q_LOGGING_CATEGORY(lcNotificationServer, "phosphor.service.notifications")

// Decode the spec image-data struct `(iiibiiay)`: width, height, rowstride,
// has-alpha, bits-per-sample, channels, pixel bytes. Returns a deep-copied
// QImage (the byte array is owned by the QDBusArgument and goes out of scope),
// or a null image when the struct is malformed.
QImage decodeImageData(const QDBusArgument& arg)
{
    int width = 0;
    int height = 0;
    int rowstride = 0;
    bool hasAlpha = false;
    int bitsPerSample = 0;
    int channels = 0;
    QByteArray data;

    arg.beginStructure();
    arg >> width >> height >> rowstride >> hasAlpha >> bitsPerSample >> channels >> data;
    arg.endStructure();

    // width / height / rowstride / channels are attacker-controlled: any session
    // peer can call Notify. Bound the dimensions before any arithmetic.
    constexpr int kMaxImageDimension = 8192;
    if (width <= 0 || height <= 0 || width > kMaxImageDimension || height > kMaxImageDimension || bitsPerSample != 8
        || (channels != 3 && channels != 4))
        return {};

    // All size math in qsizetype: width is bounded above but rowstride is not, so
    // the products must not wrap. A negative rowstride also fails this check.
    const qsizetype minRowBytes = static_cast<qsizetype>(width) * channels;
    if (rowstride < minRowBytes)
        return {};
    if (data.size() < static_cast<qsizetype>(rowstride) * (height - 1) + minRowBytes)
        return {};

    const QImage::Format format = channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888;
    const QImage view(reinterpret_cast<const uchar*>(data.constData()), width, height, rowstride, format);
    return view.copy();
}

// Resolve the rich notification image: image-data hint first (full fidelity),
// then image-path (a file path / URI, or a freedesktop icon name).
QImage decodeImage(const QVariantMap& hints)
{
    for (const auto* key : {"image-data", "image_data", "icon_data"}) {
        const auto it = hints.constFind(QLatin1String(key));
        if (it != hints.cend() && it->canConvert<QDBusArgument>()) {
            const QImage image = decodeImageData(qvariant_cast<QDBusArgument>(*it));
            if (!image.isNull())
                return image;
        }
    }

    for (const auto* key : {"image-path", "image_path"}) {
        const auto it = hints.constFind(QLatin1String(key));
        if (it == hints.cend())
            continue;
        const QString path = it->toString();
        if (path.isEmpty())
            continue;

        QString local = path;
        if (local.startsWith(QLatin1String("file://")))
            local = QUrl(local).toLocalFile();
        if (local.startsWith(QLatin1Char('/'))) {
            QImage file;
            if (file.load(local))
                return file;
            continue;
        }
        const QImage themed =
            PhosphorServiceIconTheme::IconThemeResolver::instance()->iconForName(path, kIconResolveSize);
        if (!themed.isNull())
            return themed;
    }
    return {};
}

} // namespace

namespace PhosphorServiceNotifications {

class NotificationServer::Private
{
public:
    QDBusConnection connection;
    QString service;
    bool nameAcquired = false;

    NotificationStore store;
    QElapsedTimer clock;
    QTimer expiryTimer;
    int64_t armedDeadlineMs = NotificationStore::kNoDeadline;
    // The holders that pause the expiry of each id. Only paused ids have an
    // entry, and a close removes it.
    QHash<uint, QStringList> pauseHolders;
    bool inExpirySweep = false;

    // Slot-indexed table of lazily materialized Notification QObject facades.
    mutable std::vector<Notification*> facades;
    // Attached NotificationModel observers (notified directly with exact row indices).
    std::vector<NotificationModel*> models;

    explicit Private(QDBusConnection conn, QString svc)
        : connection(std::move(conn))
        , service(std::move(svc))
    {
        clock.start();
        expiryTimer.setSingleShot(true);
    }

    [[nodiscard]] Notification* existingFacade(NotificationHandle handle) const noexcept
    {
        if (!handle.isValid() || handle.index >= facades.size())
            return nullptr;
        Notification* facade = facades[handle.index];
        return (facade && facade->handle() == handle) ? facade : nullptr;
    }

    [[nodiscard]] Notification* ensureFacade(NotificationServer* owner, NotificationHandle handle) const
    {
        if (!store.isReadable(handle))
            return nullptr;
        if (handle.index >= facades.size())
            facades.resize(static_cast<size_t>(handle.index) + 1, nullptr);
        Notification*& slot = facades[handle.index];
        if (slot && slot->handle() != handle) {
            slot->detach();
            slot->deleteLater();
            slot = nullptr;
        }
        if (!slot)
            slot = new Notification(&store, handle, store.id(handle), owner);
        return slot;
    }

    [[nodiscard]] Notification* takeFacade(NotificationHandle handle) noexcept
    {
        if (!handle.isValid() || handle.index >= facades.size())
            return nullptr;
        Notification* facade = facades[handle.index];
        if (!facade || facade->handle() != handle)
            return nullptr;
        facades[handle.index] = nullptr;
        return facade;
    }

    template<typename Fn>
    void dispatchModels(const QPointer<NotificationServer>& guard, Fn&& fn)
    {
        if (models.empty())
            return;
        if (models.size() == 1) {
            fn(models[0]);
            return;
        }
        std::array<std::byte, 256> stackBuf;
        std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
        std::pmr::vector<NotificationModel*> snapshot(models.cbegin(), models.cend(), &arena);
        for (NotificationModel* model : snapshot) {
            if (!guard)
                return;
            if (std::find(models.cbegin(), models.cend(), model) != models.cend())
                fn(model);
        }
    }
};

NotificationServer::NotificationServer(QObject* parent)
    : NotificationServer(QDBusConnection::sessionBus(), serviceName(), parent)
{
}

NotificationServer::NotificationServer(QDBusConnection connection, QString service, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection), std::move(service)))
{
    connect(&d->expiryTimer, &QTimer::timeout, this, &NotificationServer::onExpiryTick);

    // The adaptor forwards the four spec methods to this object's slots and
    // auto-relays its NotificationClosed / ActionInvoked signals. It is parented
    // to this object, so its lifetime is ours.
    new NotificationsAdaptor(this);

    if (!d->connection.registerObject(objectPath(), this, QDBusConnection::ExportAdaptors)) {
        qCWarning(lcNotificationServer) << "failed to export the notifications object at" << objectPath();
        return;
    }

    if (!acquireName(false)) {
        qCInfo(lcNotificationServer) << "another notification daemon owns" << d->service << "- staying inert";
    }
}

bool NotificationServer::acquireName(bool replaceExisting)
{
    if (d->nameAcquired)
        return true;

    QDBusConnectionInterface* iface = d->connection.interface();
    if (!iface) {
        d->nameAcquired = d->connection.registerService(d->service);
    } else {
        const QDBusConnectionInterface::RegisterServiceReply reply =
            iface->registerService(d->service,
                                   replaceExisting ? QDBusConnectionInterface::ReplaceExistingService
                                                   : QDBusConnectionInterface::DontQueueService,
                                   QDBusConnectionInterface::DontAllowReplacement);
        d->nameAcquired = reply == QDBusConnectionInterface::ServiceRegistered;
    }

    if (d->nameAcquired)
        Q_EMIT nameAcquiredChanged();
    return d->nameAcquired;
}

NotificationServer::~NotificationServer()
{
    d->expiryTimer.stop();
    if (d->nameAcquired)
        d->connection.unregisterService(d->service);
    d->connection.unregisterObject(objectPath());

    while (!d->models.empty()) {
        NotificationModel* model = d->models.back();
        d->models.pop_back();
        model->handleServerDestroyed();
    }

    for (Notification* facade : d->facades) {
        if (facade)
            facade->detach();
    }
    d->facades.clear();
}

bool NotificationServer::nameAcquired() const
{
    return d->nameAcquired;
}

QString NotificationServer::serviceName()
{
    return QLatin1String(kServiceName);
}

QString NotificationServer::objectPath()
{
    return QLatin1String(kObjectPath);
}

const NotificationStore& NotificationServer::store() const noexcept
{
    return d->store;
}

QList<Notification*> NotificationServer::notifications() const
{
    const auto& ordered = d->store.ordered();
    QList<Notification*> result;
    result.reserve(static_cast<qsizetype>(ordered.size()));
    auto* mutableThis = const_cast<NotificationServer*>(this);
    for (const NotificationOrderEntry& entry : ordered) {
        if (Notification* facade = d->ensureFacade(mutableThis, entry.handle))
            result.append(facade);
    }
    return result;
}

void NotificationServer::attachModel(NotificationModel* model)
{
    if (!model)
        return;
    if (std::find(d->models.cbegin(), d->models.cend(), model) == d->models.cend())
        d->models.push_back(model);
}

void NotificationServer::detachModel(NotificationModel* model)
{
    const auto it = std::find(d->models.begin(), d->models.end(), model);
    if (it != d->models.end())
        d->models.erase(it);
}

Notification* NotificationServer::facadeForHandle(NotificationHandle handle) const
{
    return d->ensureFacade(const_cast<NotificationServer*>(this), handle);
}

uint NotificationServer::Notify(const QString& appName, uint replacesId, const QString& appIcon, const QString& summary,
                                const QString& body, const QStringList& actions, const QVariantMap& hints,
                                int expireTimeout, const QString& sender)
{
    NotificationInput input;
    input.replacesId = replacesId;
    input.appName = appName;
    input.appIcon = appIcon;
    input.summary = summary;
    input.body = body;
    input.actions = actions;
    input.hints = hints;
    input.sender = sender;
    input.expireTimeout = expireTimeout;

    if (!hints.isEmpty()) {
        if (const auto it = hints.constFind(QLatin1String("urgency")); it != hints.cend()) {
            const uint urgency = it->toUInt();
            input.urgency = urgency <= static_cast<uint>(NotificationUrgency::Critical)
                ? static_cast<NotificationUrgency>(urgency)
                : NotificationUrgency::Normal;
        }
        if (const auto it = hints.constFind(QLatin1String("category")); it != hints.cend())
            input.category = it->toString();
        if (const auto it = hints.constFind(QLatin1String("desktop-entry")); it != hints.cend())
            input.desktopEntry = desktopFileId(it->toString());
        if (const auto it = hints.constFind(QLatin1String("resident")); it != hints.cend())
            input.resident = it->toBool();
        if (const auto it = hints.constFind(QLatin1String("transient")); it != hints.cend())
            input.transient = it->toBool();
        if (const auto it = hints.constFind(QLatin1String("suppress-sound")); it != hints.cend())
            input.suppressSound = it->toBool();
        if (const auto it = hints.constFind(QLatin1String("value")); it != hints.cend())
            input.value = it->toInt();
        input.image = decodeImage(hints);
    }

    const int64_t nowMono = d->clock.elapsed();
    const int64_t nowEpoch = QDateTime::currentMSecsSinceEpoch();
    const IngestResult result = d->store.ingest(input, nowMono, nowEpoch);

    syncExpiryTimer(nowMono, d->store.deadlineMs(result.handle));

    QPointer<NotificationServer> guard(this);
    if (result.replaced) {
        d->dispatchModels(guard, [handle = result.handle, orderIdx = result.orderIndex](NotificationModel* model) {
            model->handleUpdated(handle, orderIdx);
        });
        if (!guard)
            return result.id;
        if (Notification* facade = d->existingFacade(result.handle))
            Q_EMIT facade->changed();
    } else {
        d->dispatchModels(
            guard, [id = result.id, handle = result.handle, orderIdx = result.orderIndex](NotificationModel* model) {
                model->handleInserted(id, handle, orderIdx);
            });
        if (!guard)
            return result.id;
        static const QMetaMethod addedSignal = QMetaMethod::fromSignal(&NotificationServer::notificationAdded);
        if (isSignalConnected(addedSignal) && d->store.isAlive(result.handle)) {
            if (Notification* facade = d->ensureFacade(this, result.handle))
                Q_EMIT notificationAdded(facade);
        }
    }

    return result.id;
}

void NotificationServer::CloseNotification(uint id)
{
    const NotificationHandle handle = d->store.findById(id);
    if (handle.isValid())
        closeInternal(handle, CloseReason::ClosedByCall);
}

void NotificationServer::dismissNotification(uint id)
{
    const NotificationHandle handle = d->store.findById(id);
    if (handle.isValid())
        closeInternal(handle, CloseReason::Dismissed);
}

void NotificationServer::invokeAction(uint id, const QString& actionKey, const QString& activationToken)
{
    const NotificationHandle handle = d->store.findById(id);
    const ActionCheckResult check = d->store.checkAction(handle, actionKey);
    if (!check.valid)
        return;

    QPointer<NotificationServer> guard(this);
    if (!activationToken.isEmpty())
        Q_EMIT ActivationToken(id, activationToken);
    if (!guard)
        return;
    Q_EMIT ActionInvoked(id, actionKey);
    if (!guard)
        return;

    if (d->store.isAlive(handle) && !d->store.isResident(handle))
        closeInternal(handle, CloseReason::Dismissed);
}

bool NotificationServer::reply(uint id, const QString& text)
{
    const NotificationHandle handle = d->store.findById(id);
    const ActionCheckResult check = d->store.checkReply(handle, text);
    if (!check.valid)
        return false;

    const NotificationCold* c = d->store.cold(handle);
    if (!c)
        return false;

    // Never broadcast a user's message to unrelated session clients. An empty
    // sender is allowed only on the injected two-party transport used in tests.
    const QString sender = c->sender;
    if (sender.isEmpty() && d->connection.interface())
        return false;

    auto message =
        QDBusMessage::createTargetedSignal(sender, objectPath(), serviceName(), QStringLiteral("NotificationReplied"));
    message.setArguments({id, text});
    if (!d->connection.send(message))
        return false;

    QPointer<NotificationServer> guard(this);
    Q_EMIT replySent(id, text);
    if (guard && d->store.isAlive(handle) && !d->store.isResident(handle))
        closeInternal(handle, CloseReason::Dismissed);
    return true;
}

void NotificationServer::setExpiryPaused(uint id, bool paused, const QString& holder)
{
    const NotificationHandle handle = d->store.findById(id);
    if (!handle.isValid())
        return;
    bool held = false;
    if (paused) {
        QStringList& holders = d->pauseHolders[id];
        if (!holders.contains(holder))
            holders.append(holder);
        held = true;
    } else if (const auto it = d->pauseHolders.find(id); it != d->pauseHolders.end()) {
        it->removeAll(holder);
        held = !it->isEmpty();
        if (!held)
            d->pauseHolders.erase(it);
    }
    const int64_t nowMono = d->clock.elapsed();
    if (d->store.setExpiryPaused(handle, held, nowMono))
        syncExpiryTimer(nowMono, held ? NotificationStore::kNoDeadline : d->store.deadlineMs(handle));
}

int NotificationServer::pauseHolderCount(uint id) const
{
    const auto it = d->pauseHolders.constFind(id);
    return it == d->pauseHolders.constEnd() ? 0 : static_cast<int>(it->size());
}

void NotificationServer::closeInternal(NotificationHandle handle, CloseReason reason)
{
    uint32_t id = 0;
    uint32_t orderIdx = NotificationHandle::kInvalidIndex;
    if (!d->store.beginClose(handle, &id, &orderIdx))
        return;
    d->pauseHolders.remove(id);

    if (!d->inExpirySweep)
        syncExpiryTimer(d->clock.elapsed());

    // Keep any facade in d->facades across model dispatch and NotificationClosed.
    // The slot stays in SlotClosing until finalizeClose, so handle.index cannot
    // be reused, NotificationRole reads return the same facade, and ~NotificationServer
    // cleans it up safely if a listener destroys the server synchronously.
    QPointer<NotificationServer> guard(this);
    if (orderIdx != NotificationHandle::kInvalidIndex) {
        d->dispatchModels(guard, [handle, orderIdx](NotificationModel* model) {
            model->handleRemoved(handle, orderIdx);
        });
    }
    if (!guard)
        return;

    // Announce the close before detaching and finalizing, so consumers can still
    // read notification fields during the NotificationClosed signal.
    Q_EMIT NotificationClosed(id, static_cast<uint>(reason));
    if (!guard)
        return;

    if (Notification* facade = d->takeFacade(handle)) {
        facade->detach();
        facade->deleteLater();
    }
    d->store.finalizeClose(handle);
}

void NotificationServer::syncExpiryTimer(int64_t nowMonotonicMs, int64_t candidateDeadlineMs)
{
    if (d->store.activeExpiryCount() == 0) {
        if (d->armedDeadlineMs != NotificationStore::kNoDeadline) {
            d->expiryTimer.stop();
            d->armedDeadlineMs = NotificationStore::kNoDeadline;
        }
        return;
    }

    // Keep an already-armed earlier timer during batch closes and pauses.
    // onExpiryTick re-syncs the timer if it wakes up early.
    if (d->armedDeadlineMs != NotificationStore::kNoDeadline
        && (candidateDeadlineMs == NotificationStore::kNoDeadline || d->armedDeadlineMs <= candidateDeadlineMs)) {
        return;
    }

    const int64_t earliest =
        (candidateDeadlineMs != NotificationStore::kNoDeadline && d->armedDeadlineMs != NotificationStore::kNoDeadline)
        ? candidateDeadlineMs
        : d->store.nextDeadlineMs();
    if (earliest == NotificationStore::kNoDeadline)
        return;

    const int64_t delta = std::clamp<int64_t>(earliest - nowMonotonicMs, 0, std::numeric_limits<int>::max());
    d->armedDeadlineMs = earliest;
    d->expiryTimer.setTimerType(delta < 2000 ? Qt::PreciseTimer : Qt::CoarseTimer);
    d->expiryTimer.start(static_cast<int>(delta));
}

void NotificationServer::onExpiryTick()
{
    d->armedDeadlineMs = NotificationStore::kNoDeadline;
    const int64_t nowMono = d->clock.elapsed();

    std::array<std::byte, 1024> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<NotificationHandle> expired(&arena);
    d->store.collectExpired(nowMono, expired);

    QPointer<NotificationServer> guard(this);
    d->inExpirySweep = true;
    for (const NotificationHandle handle : expired) {
        if (!guard)
            return;
        if (d->store.isAlive(handle))
            closeInternal(handle, CloseReason::Expired);
    }

    if (guard) {
        d->inExpirySweep = false;
        syncExpiryTimer(d->clock.elapsed());
    }
}

int NotificationServer::defaultExpireTimeout() const
{
    return d->store.defaultExpireTimeout();
}

void NotificationServer::setDefaultExpireTimeout(int ms)
{
    if (d->store.defaultExpireTimeout() == ms)
        return;
    d->store.setDefaultExpireTimeout(ms);
    Q_EMIT defaultExpireTimeoutChanged();
}

QStringList NotificationServer::GetCapabilities()
{
    static const QStringList kCapabilities = {
        QStringLiteral("body"),        QStringLiteral("actions"),     QStringLiteral("icon-static"),
        QStringLiteral("persistence"), QStringLiteral("body-images"), QStringLiteral("inline-reply"),
    };
    return kCapabilities;
}

QString NotificationServer::GetServerInformation(QString& vendor, QString& version, QString& specVersion)
{
    vendor = QLatin1String(kServerVendor);
    version = QLatin1String(kServerVersion);
    specVersion = QLatin1String(kSpecVersion);
    return QLatin1String(kServerName);
}

} // namespace PhosphorServiceNotifications
