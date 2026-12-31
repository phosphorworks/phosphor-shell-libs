// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierItem.h>

#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorWayland/XdgActivation.h>

#include "dbusmenuhelpers.h"
#include "dbustypes.h"
#include "sniinternal_p.h"
#include "statusnotifieritem_interface.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>
#include <QtEndian>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace {
Q_LOGGING_CATEGORY(lcSniItem, "phosphor.service.sni.item")
} // namespace

namespace PhosphorServiceSni {

namespace {

constexpr int kActionTimeoutMs = 2000;
/// An app that starts slowly or hangs answers late, or loses the read. So a read that gets no answer in this time comes
/// again, and each next one waits twice as long, up to the limit.
constexpr int kReadTimeoutMs = 10000;
constexpr int kLongestReadTimeoutMs = 320000;
/// An app can register before its object is there. Its first read then fails, and comes again a few times.
constexpr int kFirstRetryMs = 250;
constexpr int kMostRetries = 5;
constexpr qsizetype kMaxPendingActivations = 8;

/// A value with another type than the interface says counts as empty.
QString stringProperty(const QVariantMap& properties, const QString& name)
{
    const QVariant value = properties.value(name);
    return value.typeId() == QMetaType::QString ? value.toString() : QString();
}

template<typename T>
T structuredProperty(const QVariantMap& properties, const QString& name)
{
    const QVariant value = properties.value(name);
    if (value.metaType() != QMetaType::fromType<QDBusArgument>()) {
        return {};
    }
    const auto argument = value.value<QDBusArgument>();
    const char* const signature = QDBusMetaType::typeToSignature(QMetaType::fromType<T>());
    if (argument.currentSignature() != QLatin1String(signature)) {
        return {};
    }
    return qdbus_cast<T>(argument);
}

QString menuProperty(const QVariantMap& properties)
{
    const QVariant value = properties.value(QStringLiteral("Menu"));
    if (value.metaType() == QMetaType::fromType<QDBusObjectPath>()) {
        return value.value<QDBusObjectPath>().path();
    }
    return value.typeId() == QMetaType::QString ? value.toString() : QString();
}

QImage argbBytesToImage(int width, int height, const QByteArray& bytes)
{
    static constexpr int kMaxIconDim = 4096;
    if (width <= 0 || height <= 0 || width > kMaxIconDim || height > kMaxIconDim) {
        return {};
    }
    const qint64 expected = qint64(width) * qint64(height) * 4;
    if (bytes.size() < expected) {
        return {};
    }

    QImage img(width, height, QImage::Format_ARGB32);
    const char* src = bytes.constData();
    for (int y = 0; y < height; ++y) {
        auto* dstRow = reinterpret_cast<quint32*>(img.scanLine(y));
        for (int x = 0; x < width; ++x) {
            dstRow[x] = qFromBigEndian<quint32>(src + (qsizetype(y) * width + x) * 4);
        }
    }
    return img;
}

QImage pixmapListToImage(const DBusImageList& pixmaps, int desiredSize)
{
    if (pixmaps.isEmpty()) {
        return {};
    }
    const DBusImage* best = &pixmaps.first();
    int bestScore = -1;
    for (const auto& p : pixmaps) {
        const int dim = qMax(p.width, p.height);
        const int score = (dim >= desiredSize) ? (dim - desiredSize) : ((desiredSize - dim) + 1000);
        if (bestScore < 0 || score < bestScore) {
            bestScore = score;
            best = &p;
        }
    }
    return argbBytesToImage(best->width, best->height, best->data);
}

} // namespace

class StatusNotifierItem::Private
{
public:
    explicit Private(StatusNotifierItem* q)
        : q(q)
    {
    }

    StatusNotifierItem* q;
    QPointer<StatusNotifierHost> host;
    SniItemHandle handle;

    QString service;
    QString path;
    std::unique_ptr<OrgKdeStatusNotifierItemInterface> proxy;

    QString id;
    QString title;
    QString category;
    Status status = Status::Passive;
    QString iconName;
    QString attentionIconName;
    QString overlayIconName;
    QString iconThemePath;
    DBusImageList iconPixmap;
    DBusImageList attentionIconPixmap;
    DBusImageList overlayIconPixmap;
    DBusToolTip toolTip;
    QString menuPath;
    bool itemIsMenu = false;
    qint32 windowId = 0;
    int preferredIconSize = 22;
    bool valid = false;

    enum class ActionKind {
        Activate,
        SecondaryActivate,
        ContextMenu,
        /// `x` is the ID of the entry.
        MenuEntry,
    };
    struct Action
    {
        ActionKind kind;
        int x = 0;
        int y = 0;
        /// The menu of a MenuEntry at the time of the click. The app can give another menu while the token is on its
        /// way, and the ID can be another entry there.
        QString menuPath;
    };

    ActivationTokenSource tokenSource;
    std::unique_ptr<PhosphorWayland::XdgActivation> standaloneActivation;
    std::chrono::milliseconds activationTimeout = kActivationTimeout;
    quint64 nextActivationGeneration = 0;
    /// The read of the properties that is on its way, or null.
    QPointer<QDBusPendingCallWatcher> pendingRead;
    /// The app reported a change after the call of `pendingRead`.
    bool readAgain = false;
    int readTimeout = kReadTimeoutMs;
    /// The reads that failed before the first answer.
    int failedReads = 0;
    /// The host has removed the item. Only its deletion is left.
    bool gone = false;
    QHash<quint64, QFuture<QString>> pendingActivations;

    struct IconCache
    {
        QImage image;
        bool isMask = false;
    };
    mutable IconCache iconCache;
    mutable IconCache overlayIconCache;
    mutable IconCache attentionIconCache;

    void invalidateIconCache()
    {
        iconCache = {};
        overlayIconCache = {};
        attentionIconCache = {};
    }

    const IconCache& renderIcon(const QString& themedName, const DBusImageList& pixmaps, IconCache& cache) const
    {
        if (!cache.image.isNull()) {
            return cache;
        }
        cache.isMask = false;
        if (!themedName.isEmpty()) {
            using PhosphorServiceIconTheme::IconThemeResolver;
            const auto* resolver = IconThemeResolver::instance();
            cache.image = resolver->iconForName(themedName, preferredIconSize, 1, iconThemePath);
            cache.isMask = IconThemeResolver::isMask(cache.image)
                && resolver->followsTextColor(themedName, preferredIconSize, 1, iconThemePath);
        }
        if (cache.image.isNull() && !pixmaps.isEmpty()) {
            cache.image = pixmapListToImage(pixmaps, preferredIconSize);
        }
        return cache;
    }

    [[nodiscard]] std::optional<QFuture<QString>> requestActivationToken(QWindow* window);
    void cancelPendingActivations();
    void dispatchAction(const Action& action, const QString& token);
    void invokeAction(const Action& action, QWindow* window);
    void finishActivation(quint64 generation, const Action& action, const QString& token);

    void refresh();
    void applyProperties(const QVariantMap& properties);
    void cancelRead();
};

std::optional<QFuture<QString>> StatusNotifierItem::Private::requestActivationToken(QWindow* window)
{
    QWindow* const targetWindow = window ? window : QGuiApplication::focusWindow();
    if (tokenSource) {
        return tokenSource(targetWindow, id);
    }
    if (host) {
        return Detail::HostAccess::requestActivationToken(host, targetWindow, id);
    }
    if (!standaloneActivation) {
        standaloneActivation = std::make_unique<PhosphorWayland::XdgActivation>(q);
    }
    if (standaloneActivation->isSupported()) {
        return standaloneActivation->requestToken(targetWindow, id);
    }
    return std::nullopt;
}

void StatusNotifierItem::Private::cancelPendingActivations()
{
    auto pending = std::move(pendingActivations);
    pendingActivations.clear();
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        it.value().cancel();
    }
}

void StatusNotifierItem::Private::dispatchAction(const Action& action, const QString& token)
{
    if (!proxy) {
        return;
    }
    if (!token.isEmpty()) {
        proxy->ProvideXdgActivationToken(token);
    }
    switch (action.kind) {
    case ActionKind::Activate:
        proxy->Activate(action.x, action.y);
        break;
    case ActionKind::SecondaryActivate:
        proxy->SecondaryActivate(action.x, action.y);
        break;
    case ActionKind::ContextMenu:
        proxy->ContextMenu(action.x, action.y);
        break;
    case ActionKind::MenuEntry: {
        QDBusMessage click = QDBusMessage::createMethodCall(
            service, action.menuPath, QStringLiteral("com.canonical.dbusmenu"), QStringLiteral("Event"));
        click << action.x << QStringLiteral("clicked") << QVariant::fromValue(QDBusVariant(0)) << dbusmenuTimestamp();
        proxy->connection().asyncCall(click);
        break;
    }
    }
}

void StatusNotifierItem::Private::invokeAction(const Action& action, QWindow* window)
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    std::optional<QFuture<QString>> futureOpt = requestActivationToken(window);
    if (!guard) {
        return;
    }
    if (!futureOpt.has_value()) {
        dispatchAction(action, QString());
        return;
    }

    while (pendingActivations.size() >= kMaxPendingActivations) {
        quint64 oldestGeneration = std::numeric_limits<quint64>::max();
        for (auto it = pendingActivations.cbegin(); it != pendingActivations.cend(); ++it) {
            if (it.key() < oldestGeneration) {
                oldestGeneration = it.key();
            }
        }
        const auto oldestIt = pendingActivations.find(oldestGeneration);
        if (oldestIt == pendingActivations.end()) {
            break;
        }
        QFuture<QString> evicted = oldestIt.value();
        pendingActivations.erase(oldestIt);
        evicted.cancel();
        if (!guard) {
            return;
        }
    }

    QFuture<QString> request = std::move(*futureOpt);
    const quint64 generation = ++nextActivationGeneration;
    pendingActivations.insert(generation, request);

    const auto scheduleFinish = [this, guard, generation, action](const QString& token) {
        if (!guard) {
            return;
        }
        QMetaObject::invokeMethod(
            q,
            [this, guard, generation, action, token] {
                if (!guard) {
                    return;
                }
                finishActivation(generation, action, token);
            },
            Qt::QueuedConnection);
    };

    request
        .then(q,
              [scheduleFinish](const QFuture<QString>& finished) {
                  const QString token =
                      (!finished.isCanceled() && finished.resultCount() > 0) ? finished.result() : QString();
                  scheduleFinish(token);
              })
        .onCanceled(q, [scheduleFinish] {
            scheduleFinish(QString());
        });

    QTimer::singleShot(activationTimeout, q, [this, guard, generation, action] {
        if (!guard) {
            return;
        }
        const auto it = pendingActivations.find(generation);
        if (it == pendingActivations.end()) {
            return;
        }
        QFuture<QString> timedOut = it.value();
        pendingActivations.erase(it);
        timedOut.cancel();
        if (!guard) {
            return;
        }
        dispatchAction(action, QString());
    });
}

void StatusNotifierItem::Private::finishActivation(quint64 generation, const Action& action, const QString& token)
{
    const auto it = pendingActivations.find(generation);
    if (it == pendingActivations.end()) {
        return;
    }
    pendingActivations.erase(it);
    dispatchAction(action, token);
}

void StatusNotifierItem::Private::cancelRead()
{
    readAgain = false;
    if (pendingRead) {
        pendingRead->disconnect(q);
        pendingRead->deleteLater();
        pendingRead.clear();
    }
}

void StatusNotifierItem::Private::refresh()
{
    if (!proxy || gone) {
        return;
    }
    // One read at a time keeps the values in the order in which the app changed them. A flood of signals, such as
    // from an animated icon, makes one more read and not a queue of them.
    if (pendingRead) {
        readAgain = true;
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                       QStringLiteral("GetAll"));
    call << QStringLiteral("org.kde.StatusNotifierItem");
    // A read must not start an app that has ended.
    call.setAutoStartService(false);
    auto* const read = new QDBusPendingCallWatcher(proxy->connection().asyncCall(call, readTimeout), q);
    pendingRead = read;
    QObject::connect(read, &QDBusPendingCallWatcher::finished, q, [this, read] {
        read->deleteLater();
        pendingRead.clear();
        if (std::exchange(readAgain, false)) {
            refresh();
        }
        const QDBusPendingReply<QVariantMap> reply(*read);
        if (reply.isError()) {
            // The last good values stay.
            qCDebug(lcSniItem) << "no properties from" << service << path << ":" << reply.error().message();
            const auto type = reply.error().type();
            if (type == QDBusError::NoReply || type == QDBusError::Timeout || type == QDBusError::TimedOut) {
                readTimeout = std::min(readTimeout * 2, kLongestReadTimeoutMs);
                if (!pendingRead) {
                    // An app can also send this error itself, at once.
                    QTimer::singleShot(kFirstRetryMs, q, [this] {
                        refresh();
                    });
                }
            } else if (!valid && failedReads < kMostRetries) {
                QTimer::singleShot(kFirstRetryMs << failedReads++, q, [this] {
                    refresh();
                });
            }
            return;
        }
        readTimeout = kReadTimeoutMs;
        applyProperties(reply.value());
    });
}

void StatusNotifierItem::Private::applyProperties(const QVariantMap& properties)
{
    const QPointer<StatusNotifierItem> guard(q);

    const QString newId = stringProperty(properties, QStringLiteral("Id"));
    const bool changedId = std::exchange(id, newId) != newId;

    const QString newTitle = stringProperty(properties, QStringLiteral("Title"));
    const bool changedTitle = std::exchange(title, newTitle) != newTitle;

    const QString newCategory = stringProperty(properties, QStringLiteral("Category"));
    const bool changedCategory = std::exchange(category, newCategory) != newCategory;

    const Status newStatus = SniItemStore::statusFromString(stringProperty(properties, QStringLiteral("Status")));
    const bool changedStatus = std::exchange(status, newStatus) != newStatus;

    const QString newThemePath = stringProperty(properties, QStringLiteral("IconThemePath"));
    const QString newIconName = stringProperty(properties, QStringLiteral("IconName"));
    const QString newOverlayName = stringProperty(properties, QStringLiteral("OverlayIconName"));
    const QString newAttentionName = stringProperty(properties, QStringLiteral("AttentionIconName"));
    const auto newIconPixmap = structuredProperty<DBusImageList>(properties, QStringLiteral("IconPixmap"));
    const auto newOverlayPixmap = structuredProperty<DBusImageList>(properties, QStringLiteral("OverlayIconPixmap"));
    const auto newAttentionPixmap =
        structuredProperty<DBusImageList>(properties, QStringLiteral("AttentionIconPixmap"));
    const bool changedIcon = newThemePath != iconThemePath || newIconName != iconName
        || newOverlayName != overlayIconName || newAttentionName != attentionIconName || newIconPixmap != iconPixmap
        || newOverlayPixmap != overlayIconPixmap || newAttentionPixmap != attentionIconPixmap;
    if (changedIcon) {
        iconThemePath = newThemePath;
        iconName = newIconName;
        overlayIconName = newOverlayName;
        attentionIconName = newAttentionName;
        iconPixmap = newIconPixmap;
        overlayIconPixmap = newOverlayPixmap;
        attentionIconPixmap = newAttentionPixmap;
        invalidateIconCache();
    }

    const auto newTip = structuredProperty<DBusToolTip>(properties, QStringLiteral("ToolTip"));
    const bool changedToolTip =
        newTip.title != toolTip.title || newTip.body != toolTip.body || newTip.iconName != toolTip.iconName;
    if (changedToolTip) {
        toolTip = newTip;
    }

    const QString newMenu = menuProperty(properties);
    const QVariant isMenuValue = properties.value(QStringLiteral("ItemIsMenu"));
    const bool newIsMenu = isMenuValue.typeId() == QMetaType::Bool && isMenuValue.toBool();
    const bool changedMenu = newMenu != menuPath || newIsMenu != itemIsMenu;
    menuPath = newMenu;
    itemIsMenu = newIsMenu;

    const qint32 newWindowId = SniItemStore::windowIdFromVariant(properties.value(QStringLiteral("WindowId")));
    const bool changedWindowId = std::exchange(windowId, newWindowId) != newWindowId;

    const bool becameValid = !std::exchange(valid, true);

    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemMetadata(host, handle, id, title, category, status, toolTip.title, toolTip.body,
                                             menuPath, itemIsMenu, valid, windowId, changedIcon);
        if (!guard || gone) {
            return;
        }
    }

    if (changedId) {
        Q_EMIT q->idChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedTitle) {
        Q_EMIT q->titleChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedCategory) {
        Q_EMIT q->categoryChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedStatus) {
        Q_EMIT q->statusChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedIcon) {
        Q_EMIT q->iconChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedToolTip) {
        Q_EMIT q->toolTipChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedMenu) {
        Q_EMIT q->menuPathChanged();
        if (!guard || gone) {
            return;
        }
    }
    if (changedWindowId) {
        Q_EMIT q->windowIdChanged();
        if (!guard || gone) {
            return;
        }
    }
    // The last signal of the first read: the host shows the item then, and its views get no more changes from it.
    if (becameValid) {
        Q_EMIT q->validChanged();
    }
}

StatusNotifierItem::StatusNotifierItem(const QString& dbusService, const QString& dbusPath, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(this))
{
    registerDBusTypes();
    d->service = dbusService;
    d->path = dbusPath;
    d->proxy =
        std::make_unique<OrgKdeStatusNotifierItemInterface>(dbusService, dbusPath, QDBusConnection::sessionBus(), this);
    d->proxy->setTimeout(kActionTimeoutMs);

    const auto refresh = [this] {
        d->refresh();
    };
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewIcon, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewAttentionIcon, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewOverlayIcon, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewToolTip, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewTitle, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewStatus, this, refresh);
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewMenu, this, refresh);

    d->refresh();
}

StatusNotifierItem::~StatusNotifierItem()
{
    if (d) {
        d->cancelRead();
        d->cancelPendingActivations();
    }
}

QString StatusNotifierItem::id() const
{
    return d->id;
}
QString StatusNotifierItem::title() const
{
    return d->title;
}
QString StatusNotifierItem::category() const
{
    return d->category;
}
StatusNotifierItem::Status StatusNotifierItem::status() const
{
    return d->status;
}
QString StatusNotifierItem::toolTipTitle() const
{
    return d->toolTip.title;
}
QString StatusNotifierItem::toolTipBody() const
{
    return d->toolTip.body;
}
QString StatusNotifierItem::menuPath() const
{
    return d->menuPath;
}
bool StatusNotifierItem::itemIsMenu() const
{
    return d->itemIsMenu;
}
qint32 StatusNotifierItem::windowId() const
{
    return d->windowId;
}
QString StatusNotifierItem::dbusService() const
{
    return d->service;
}
QString StatusNotifierItem::dbusPath() const
{
    return d->path;
}
bool StatusNotifierItem::isValid() const
{
    return d->valid;
}

QImage StatusNotifierItem::iconImage() const
{
    return d->renderIcon(d->iconName, d->iconPixmap, d->iconCache).image;
}

QImage StatusNotifierItem::overlayIconImage() const
{
    return d->renderIcon(d->overlayIconName, d->overlayIconPixmap, d->overlayIconCache).image;
}

QImage StatusNotifierItem::attentionIconImage() const
{
    return d->renderIcon(d->attentionIconName, d->attentionIconPixmap, d->attentionIconCache).image;
}

bool StatusNotifierItem::iconIsMask() const
{
    return d->renderIcon(d->iconName, d->iconPixmap, d->iconCache).isMask;
}

bool StatusNotifierItem::overlayIconIsMask() const
{
    return d->renderIcon(d->overlayIconName, d->overlayIconPixmap, d->overlayIconCache).isMask;
}

bool StatusNotifierItem::attentionIconIsMask() const
{
    return d->renderIcon(d->attentionIconName, d->attentionIconPixmap, d->attentionIconCache).isMask;
}

void StatusNotifierItem::setPreferredIconSize(int size)
{
    static constexpr int kMinIconSize = 8;
    static constexpr int kMaxIconSize = 256;
    if (size < kMinIconSize || size > kMaxIconSize || size == d->preferredIconSize) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(this);
    d->preferredIconSize = size;
    d->invalidateIconCache();
    if (d->host && d->handle.isValid()) {
        Detail::HostAccess::syncItemIcon(d->host, d->handle, d->preferredIconSize);
        if (!guard) {
            return;
        }
    }
    Q_EMIT iconChanged();
}

int StatusNotifierItem::preferredIconSize() const
{
    return d->preferredIconSize;
}

void StatusNotifierItem::setActivationTokenSource(ActivationTokenSource source)
{
    d->tokenSource = std::move(source);
}

void StatusNotifierItem::setActivationTimeout(std::chrono::milliseconds timeout)
{
    d->activationTimeout = std::max(std::chrono::milliseconds::zero(), timeout);
}

void StatusNotifierItem::activate(int x, int y, QWindow* window)
{
    d->invokeAction({Private::ActionKind::Activate, x, y, {}}, window);
}

void StatusNotifierItem::secondaryActivate(int x, int y, QWindow* window)
{
    d->invokeAction({Private::ActionKind::SecondaryActivate, x, y, {}}, window);
}

void StatusNotifierItem::contextMenu(int x, int y, QWindow* window)
{
    d->invokeAction({Private::ActionKind::ContextMenu, x, y, {}}, window);
}

void StatusNotifierItem::activateWithToken(int x, int y, const QString& activationToken)
{
    d->dispatchAction({Private::ActionKind::Activate, x, y, {}}, activationToken);
}

void StatusNotifierItem::secondaryActivateWithToken(int x, int y, const QString& activationToken)
{
    d->dispatchAction({Private::ActionKind::SecondaryActivate, x, y, {}}, activationToken);
}

void StatusNotifierItem::contextMenuWithToken(int x, int y, const QString& activationToken)
{
    d->dispatchAction({Private::ActionKind::ContextMenu, x, y, {}}, activationToken);
}

void StatusNotifierItem::clickMenuEntry(int menuId, QWindow* window)
{
    if (!d->menuPath.isEmpty() && d->menuPath != QLatin1String("/")) {
        d->invokeAction({Private::ActionKind::MenuEntry, menuId, 0, d->menuPath}, window);
    }
}

void StatusNotifierItem::scroll(int delta, const QString& orientation)
{
    if (d->proxy) {
        d->proxy->Scroll(delta, orientation);
    }
}

namespace Detail {

void ItemAccess::bindHost(StatusNotifierItem* item, StatusNotifierHost* host, SniItemHandle handle)
{
    if (!item || !item->d) {
        return;
    }
    item->d->host = host;
    item->d->handle = handle;
    if (host && handle.isValid()) {
        HostAccess::syncItemMetadata(host, handle, item->d->id, item->d->title, item->d->category, item->d->status,
                                     item->d->toolTip.title, item->d->toolTip.body, item->d->menuPath,
                                     item->d->itemIsMenu, item->d->valid, item->d->windowId, /*iconChanged=*/false);
    }
}

void ItemAccess::unbindHost(StatusNotifierItem* item)
{
    if (!item || !item->d) {
        return;
    }
    item->d->gone = true;
    item->d->cancelRead();
    item->d->cancelPendingActivations();
    item->d->host = nullptr;
    item->d->handle = {};
}

} // namespace Detail

} // namespace PhosphorServiceSni
