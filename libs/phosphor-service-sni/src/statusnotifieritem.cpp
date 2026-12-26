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

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>
#include <QtEndian>

#include <algorithm>
#include <limits>
#include <optional>

namespace PhosphorServiceSni {

namespace {

constexpr int kPropertyTimeoutMs = 2000;
constexpr qsizetype kMaxPendingActivations = 8;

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
    quint64 menuRefreshGeneration = 0;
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

    [[nodiscard]] qint32 readWindowId() const;
    [[nodiscard]] std::optional<QFuture<QString>> requestActivationToken(QWindow* window);
    void cancelPendingActivations();
    void dispatchAction(const Action& action, const QString& token);
    void invokeAction(const Action& action, QWindow* window);
    void finishActivation(quint64 generation, const Action& action, const QString& token);

    void refreshAll();
    void refreshIcons();
    void refreshToolTip();
    void refreshStatus();
    void refreshTitle();
    void refreshMenu();
};

qint32 StatusNotifierItem::Private::readWindowId() const
{
    if (!proxy) {
        return 0;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("Get"));
    msg << QStringLiteral("org.kde.StatusNotifierItem") << QStringLiteral("WindowId");
    const QDBusReply<QDBusVariant> reply = proxy->connection().call(msg, QDBus::Block, kPropertyTimeoutMs);
    if (!reply.isValid()) {
        return 0;
    }
    return SniItemStore::windowIdFromVariant(reply.value().variant());
}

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

void StatusNotifierItem::Private::refreshAll()
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    bool changedTitle = false;
    bool changedStatus = false;
    bool changedIcon = false;
    bool changedToolTip = false;
    bool changedMenu = false;
    bool changedCategory = false;
    bool changedId = false;
    bool changedWindowId = false;

    const auto newId = proxy->id();
    if (newId != id) {
        id = newId;
        changedId = true;
    }

    const auto newTitle = proxy->title();
    if (newTitle != title) {
        title = newTitle;
        changedTitle = true;
    }

    const auto newCategory = proxy->category();
    if (newCategory != category) {
        category = newCategory;
        changedCategory = true;
    }

    const auto newStatus = SniItemStore::statusFromString(proxy->status());
    if (newStatus != status) {
        status = newStatus;
        changedStatus = true;
    }

    const auto newThemePath = proxy->iconThemePath();
    const auto newIconName = proxy->iconName();
    const auto newOverlayName = proxy->overlayIconName();
    const auto newAttentionName = proxy->attentionIconName();
    const auto newIconPixmap = proxy->iconPixmap();
    const auto newOverlayPixmap = proxy->overlayIconPixmap();
    const auto newAttentionPixmap = proxy->attentionIconPixmap();

    if (newThemePath != iconThemePath || newIconName != iconName || newOverlayName != overlayIconName
        || newAttentionName != attentionIconName) {
        iconThemePath = newThemePath;
        iconName = newIconName;
        overlayIconName = newOverlayName;
        attentionIconName = newAttentionName;
        changedIcon = true;
    }
    if (newIconPixmap != iconPixmap || newOverlayPixmap != overlayIconPixmap
        || newAttentionPixmap != attentionIconPixmap) {
        iconPixmap = newIconPixmap;
        overlayIconPixmap = newOverlayPixmap;
        attentionIconPixmap = newAttentionPixmap;
        changedIcon = true;
    }
    if (changedIcon) {
        invalidateIconCache();
    }

    const auto newTip = proxy->toolTip();
    if (newTip.title != toolTip.title || newTip.body != toolTip.body || newTip.iconName != toolTip.iconName) {
        toolTip = newTip;
        changedToolTip = true;
    }

    const auto newMenu = proxy->menu().path();
    const auto newIsMenu = proxy->itemIsMenu();
    if (newMenu != menuPath || newIsMenu != itemIsMenu) {
        menuPath = newMenu;
        itemIsMenu = newIsMenu;
        changedMenu = true;
    }

    const qint32 newWindowId = readWindowId();
    if (newWindowId != windowId) {
        windowId = newWindowId;
        changedWindowId = true;
    }

    const bool becameValid = !valid;
    if (becameValid) {
        valid = true;
    }

    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemMetadata(host, handle, id, title, category, status, toolTip.title, toolTip.body,
                                             menuPath, itemIsMenu, valid, windowId, changedIcon);
        if (!guard) {
            return;
        }
    }

    if (becameValid) {
        Q_EMIT q->validChanged();
        if (!guard) {
            return;
        }
    }
    if (changedId) {
        Q_EMIT q->idChanged();
        if (!guard) {
            return;
        }
    }
    if (changedTitle) {
        Q_EMIT q->titleChanged();
        if (!guard) {
            return;
        }
    }
    if (changedCategory) {
        Q_EMIT q->categoryChanged();
        if (!guard) {
            return;
        }
    }
    if (changedStatus) {
        Q_EMIT q->statusChanged();
        if (!guard) {
            return;
        }
    }
    if (changedIcon) {
        Q_EMIT q->iconChanged();
        if (!guard) {
            return;
        }
    }
    if (changedToolTip) {
        Q_EMIT q->toolTipChanged();
        if (!guard) {
            return;
        }
    }
    if (changedMenu) {
        Q_EMIT q->menuPathChanged();
        if (!guard) {
            return;
        }
    }
    if (changedWindowId) {
        Q_EMIT q->windowIdChanged();
    }
}

void StatusNotifierItem::Private::refreshIcons()
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    const auto newIconName = proxy->iconName();
    const auto newOverlayIconName = proxy->overlayIconName();
    const auto newAttentionIconName = proxy->attentionIconName();
    const auto newIconThemePath = proxy->iconThemePath();
    const auto newIconPixmap = proxy->iconPixmap();
    const auto newOverlayIconPixmap = proxy->overlayIconPixmap();
    const auto newAttentionIconPixmap = proxy->attentionIconPixmap();
    const bool changed = newIconName != iconName || newOverlayIconName != overlayIconName
        || newAttentionIconName != attentionIconName || newIconThemePath != iconThemePath || newIconPixmap != iconPixmap
        || newOverlayIconPixmap != overlayIconPixmap || newAttentionIconPixmap != attentionIconPixmap;
    if (!changed) {
        return;
    }
    iconName = newIconName;
    overlayIconName = newOverlayIconName;
    attentionIconName = newAttentionIconName;
    iconThemePath = newIconThemePath;
    iconPixmap = newIconPixmap;
    overlayIconPixmap = newOverlayIconPixmap;
    attentionIconPixmap = newAttentionIconPixmap;
    invalidateIconCache();
    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemIcon(host, handle, preferredIconSize);
        if (!guard) {
            return;
        }
    }
    Q_EMIT q->iconChanged();
}

void StatusNotifierItem::Private::refreshToolTip()
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    const auto newTip = proxy->toolTip();
    if (newTip.title == toolTip.title && newTip.body == toolTip.body && newTip.iconName == toolTip.iconName) {
        return;
    }
    toolTip = newTip;
    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemToolTip(host, handle, toolTip.title, toolTip.body);
        if (!guard) {
            return;
        }
    }
    Q_EMIT q->toolTipChanged();
}

void StatusNotifierItem::Private::refreshStatus()
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    const auto newStatus = SniItemStore::statusFromString(proxy->status());
    if (newStatus == status) {
        return;
    }
    status = newStatus;
    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemStatus(host, handle, status);
        if (!guard) {
            return;
        }
    }
    Q_EMIT q->statusChanged();
}

void StatusNotifierItem::Private::refreshTitle()
{
    if (!proxy) {
        return;
    }
    const QPointer<StatusNotifierItem> guard(q);
    const auto newTitle = proxy->title();
    if (newTitle == title) {
        return;
    }
    title = newTitle;
    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemTitle(host, handle, title);
        if (!guard) {
            return;
        }
    }
    Q_EMIT q->titleChanged();
}

void StatusNotifierItem::Private::refreshMenu()
{
    if (!proxy) {
        return;
    }
    struct PendingMenuState
    {
        bool menuDone = false;
        bool isMenuDone = false;
        bool hasMenu = false;
        bool hasIsMenu = false;
        QString nextMenuPath;
        bool nextIsMenu = false;
    };

    const quint64 generation = ++menuRefreshGeneration;
    const QPointer<StatusNotifierItem> guard(q);
    auto state = std::make_shared<PendingMenuState>();

    const auto applyIfComplete = [this, guard, generation, state]() {
        if (!guard || generation != menuRefreshGeneration || !state->menuDone || !state->isMenuDone) {
            return;
        }
        const QString resolvedMenu = state->hasMenu ? state->nextMenuPath : menuPath;
        const bool resolvedIsMenu = state->hasIsMenu ? state->nextIsMenu : itemIsMenu;
        if (resolvedMenu == menuPath && resolvedIsMenu == itemIsMenu) {
            return;
        }
        menuPath = resolvedMenu;
        itemIsMenu = resolvedIsMenu;
        if (host && handle.isValid()) {
            Detail::HostAccess::syncItemMenu(host, handle, menuPath, itemIsMenu);
            if (!guard) {
                return;
            }
        }
        Q_EMIT q->menuPathChanged();
    };

    QDBusMessage menuMsg = QDBusMessage::createMethodCall(
        service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    menuMsg << QStringLiteral("org.kde.StatusNotifierItem") << QStringLiteral("Menu");
    auto* menuWatcher = new QDBusPendingCallWatcher(proxy->connection().asyncCall(menuMsg, kPropertyTimeoutMs), q);
    QObject::connect(menuWatcher, &QDBusPendingCallWatcher::finished, q,
                     [state, applyIfComplete](QDBusPendingCallWatcher* w) {
                         w->deleteLater();
                         state->menuDone = true;
                         const QDBusPendingReply<QDBusVariant> reply(*w);
                         if (reply.isValid()) {
                             const QVariant value = reply.value().variant();
                             if (value.metaType() == QMetaType::fromType<QDBusObjectPath>()) {
                                 state->nextMenuPath = value.value<QDBusObjectPath>().path();
                                 state->hasMenu = true;
                             } else if (value.typeId() == QMetaType::QString) {
                                 state->nextMenuPath = value.toString();
                                 state->hasMenu = true;
                             }
                         }
                         applyIfComplete();
                     });

    QDBusMessage isMenuMsg = QDBusMessage::createMethodCall(
        service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    isMenuMsg << QStringLiteral("org.kde.StatusNotifierItem") << QStringLiteral("ItemIsMenu");
    auto* isMenuWatcher = new QDBusPendingCallWatcher(proxy->connection().asyncCall(isMenuMsg, kPropertyTimeoutMs), q);
    QObject::connect(isMenuWatcher, &QDBusPendingCallWatcher::finished, q,
                     [state, applyIfComplete](QDBusPendingCallWatcher* w) {
                         w->deleteLater();
                         state->isMenuDone = true;
                         const QDBusPendingReply<QDBusVariant> reply(*w);
                         if (reply.isValid()) {
                             const QVariant value = reply.value().variant();
                             if (value.typeId() == QMetaType::Bool) {
                                 state->nextIsMenu = value.toBool();
                                 state->hasIsMenu = true;
                             }
                         }
                         applyIfComplete();
                     });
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
    d->proxy->setTimeout(kPropertyTimeoutMs);

    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewIcon, this, [this] {
        d->refreshIcons();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewAttentionIcon, this, [this] {
        d->refreshIcons();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewOverlayIcon, this, [this] {
        d->refreshIcons();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewToolTip, this, [this] {
        d->refreshToolTip();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewTitle, this, [this] {
        d->refreshTitle();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewStatus, this, [this](const QString&) {
        d->refreshStatus();
    });
    connect(d->proxy.get(), &OrgKdeStatusNotifierItemInterface::NewMenu, this, [this] {
        d->refreshMenu();
    });

    d->refreshAll();
}

StatusNotifierItem::~StatusNotifierItem()
{
    if (d) {
        ++d->menuRefreshGeneration;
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
    ++item->d->menuRefreshGeneration;
    item->d->cancelPendingActivations();
    item->d->host = nullptr;
    item->d->handle = {};
}

} // namespace Detail

} // namespace PhosphorServiceSni
