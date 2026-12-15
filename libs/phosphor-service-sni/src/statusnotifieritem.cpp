// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierItem.h>

#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceSni/SniStore.h>

#include "dbustypes.h"
#include "sniinternal_p.h"
#include "statusnotifieritem_interface.h"

#include <QDBusConnection>
#include <QImage>
#include <QPointer>
#include <QtEndian>

namespace PhosphorServiceSni {

namespace {

constexpr int kPropertyTimeoutMs = 2000;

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
    int preferredIconSize = 22;
    bool valid = false;

    mutable QImage iconCache;
    mutable QImage overlayIconCache;
    mutable QImage attentionIconCache;

    void invalidateIconCache()
    {
        iconCache = {};
        overlayIconCache = {};
        attentionIconCache = {};
    }

    QImage renderIcon(const QString& themedName, const DBusImageList& pixmaps, QImage& cache) const
    {
        if (!cache.isNull()) {
            return cache;
        }
        if (!themedName.isEmpty()) {
            cache = PhosphorServiceIconTheme::IconThemeResolver::instance()->iconForName(themedName, preferredIconSize,
                                                                                         1, iconThemePath);
        }
        if (cache.isNull() && !pixmaps.isEmpty()) {
            cache = pixmapListToImage(pixmaps, preferredIconSize);
        }
        return cache;
    }

    void refreshAll();
    void refreshIcons();
    void refreshToolTip();
    void refreshStatus();
    void refreshTitle();
};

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

    const bool becameValid = !valid;
    if (becameValid) {
        valid = true;
    }

    if (host && handle.isValid()) {
        Detail::HostAccess::syncItemMetadata(host, handle, id, title, category, status, toolTip.title, toolTip.body,
                                             menuPath, itemIsMenu, valid, changedIcon);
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

    d->refreshAll();
}

StatusNotifierItem::~StatusNotifierItem() = default;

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
    return d->renderIcon(d->iconName, d->iconPixmap, d->iconCache);
}

QImage StatusNotifierItem::overlayIconImage() const
{
    return d->renderIcon(d->overlayIconName, d->overlayIconPixmap, d->overlayIconCache);
}

QImage StatusNotifierItem::attentionIconImage() const
{
    return d->renderIcon(d->attentionIconName, d->attentionIconPixmap, d->attentionIconCache);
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

void StatusNotifierItem::activate(int x, int y)
{
    if (d->proxy) {
        d->proxy->Activate(x, y);
    }
}

void StatusNotifierItem::secondaryActivate(int x, int y)
{
    if (d->proxy) {
        d->proxy->SecondaryActivate(x, y);
    }
}

void StatusNotifierItem::contextMenu(int x, int y)
{
    if (d->proxy) {
        d->proxy->ContextMenu(x, y);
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
                                     item->d->itemIsMenu, item->d->valid, /*iconChanged=*/false);
    }
}

void ItemAccess::unbindHost(StatusNotifierItem* item)
{
    if (!item || !item->d) {
        return;
    }
    item->d->host = nullptr;
    item->d->handle = {};
}

} // namespace Detail

} // namespace PhosphorServiceSni
