// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierItemModel.h>

#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>

#include <PhosphorServiceIconTheme/IconImageProvider.h>
#include <PhosphorServiceIconTheme/QmlRegistration.h>

#include "sniinternal_p.h"

#include <QImage>
#include <QLoggingCategory>
#include <QPointer>
#include <QUrl>
#include <QVariant>

#include <algorithm>
#include <array>
#include <iterator>
#include <vector>

Q_LOGGING_CATEGORY(lcSniModel, "phosphor.service.sni.model")

namespace PhosphorServiceSni {

namespace {

constexpr int kVariantNone = 0;
constexpr int kVariantOverlay = 1;
constexpr int kVariantAttention = 2;

QString iconKeyBase(const QString& dbusService, const QString& dbusPath, int variant)
{
    QString k = dbusService + QLatin1Char('|') + dbusPath;
    switch (variant) {
    case kVariantOverlay:
        k += QStringLiteral("#overlay");
        break;
    case kVariantAttention:
        k += QStringLiteral("#attention");
        break;
    default:
        break;
    }
    return k;
}

QImage variantImage(const StatusNotifierItem* item, int variant)
{
    if (!item) {
        return {};
    }
    switch (variant) {
    case kVariantOverlay:
        return item->overlayIconImage();
    case kVariantAttention:
        return item->attentionIconImage();
    default:
        return item->iconImage();
    }
}

bool variantIsMask(const StatusNotifierItem* item, int variant)
{
    switch (variant) {
    case kVariantOverlay:
        return item->overlayIconIsMask();
    case kVariantAttention:
        return item->attentionIconIsMask();
    default:
        return item->iconIsMask();
    }
}

QString providerUrl(const QString& key, qint64 cacheKey)
{
    return QStringLiteral("image://") + QString::fromLatin1(PhosphorServiceIconTheme::imageProviderUrlHost())
        + QLatin1Char('/') + key + QStringLiteral("?v=") + QString::number(cacheKey);
}

struct IconUrlCache
{
    std::array<QString, 3> url{};
    std::array<QString, 3> publishedKey{};
    std::array<bool, 3> isMask{};
};

} // namespace

class StatusNotifierItemModel::Private
{
public:
    QPointer<StatusNotifierHost> host;
    bool inTransaction = false;
    bool hasPendingHost = false;
    bool pendingHostDestroyed = false;
    bool needsResync = false;
    QPointer<StatusNotifierHost> pendingHost;
    // Dense row-ordered handle table and parallel icon URL cache.
    std::vector<SniItemHandle> handles;
    std::vector<IconUrlCache> iconUrls;

    void drainPending(StatusNotifierItemModel* model)
    {
        const QPointer<StatusNotifierItemModel> selfGuard(model);
        while (selfGuard && !inTransaction && (hasPendingHost || pendingHostDestroyed || needsResync)) {
            if (hasPendingHost) {
                hasPendingHost = false;
                needsResync = false;
                StatusNotifierHost* target = pendingHost.data();
                pendingHost = nullptr;
                if (target != host.data()) {
                    pendingHostDestroyed = false;
                    model->setHost(target);
                    continue;
                }
                // `target == host` can happen when `host` is destroyed and
                // auto-nulled while `inTransaction` is true. Let the
                // `pendingHostDestroyed` and `needsResync` paths below clean up.
            }
            if (pendingHostDestroyed) {
                pendingHostDestroyed = false;
                needsResync = false;
                const int previousCount = static_cast<int>(handles.size());
                if (previousCount > 0) {
                    inTransaction = true;
                    model->beginResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    clearAllPublished();
                    handles.clear();
                    host = nullptr;
                    model->endResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    inTransaction = false;
                } else {
                    clearAllPublished();
                    handles.clear();
                    host = nullptr;
                }
                Q_EMIT model->hostChanged();
                if (!selfGuard) {
                    return;
                }
                if (previousCount != 0) {
                    Q_EMIT model->countChanged();
                }
                continue;
            }
            if (needsResync) {
                needsResync = false;
                const int previousCount = static_cast<int>(handles.size());
                const std::size_t nextCount = host ? Detail::HostAccess::store(host).count() : 0;
                if (previousCount > 0 || nextCount > 0) {
                    inTransaction = true;
                    model->beginResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    clearAllPublished();
                    handles.clear();
                    if (host) {
                        const auto hostHandles = Detail::HostAccess::store(host).handles();
                        handles.assign(hostHandles.begin(), hostHandles.end());
                        iconUrls.resize(handles.size());
                        for (std::size_t i = 0; i < handles.size(); ++i) {
                            publishRow(i);
                        }
                    }
                    model->endResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    inTransaction = false;
                    if (previousCount != static_cast<int>(handles.size())) {
                        Q_EMIT model->countChanged();
                    }
                }
            }
        }
    }

    [[nodiscard]] int indexOfHandle(SniItemHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < handles.size(); ++i) {
            if (handles[i] == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    bool republishVariant(const StatusNotifierItem* item, const QString& dbusService, const QString& dbusPath,
                          int variant, IconUrlCache& slot)
    {
        const QImage img = variantImage(item, variant);
        const QString key = iconKeyBase(dbusService, dbusPath, variant);

        if (img.isNull()) {
            if (!slot.publishedKey[variant].isEmpty()) {
                PhosphorServiceIconTheme::IconImageProvider::clearImage(slot.publishedKey[variant]);
                slot.publishedKey[variant].clear();
            }
            if (slot.url[variant].isEmpty()) {
                return false;
            }
            slot.url[variant].clear();
            slot.isMask[variant] = false;
            qCDebug(lcSniModel) << "no icon image for" << key << "; clearing URL";
            return true;
        }

        const QString newUrl = providerUrl(key, img.cacheKey());
        if (newUrl == slot.url[variant]) {
            return false;
        }

        PhosphorServiceIconTheme::IconImageProvider::setImage(key, img);
        slot.publishedKey[variant] = key;
        slot.url[variant] = newUrl;
        slot.isMask[variant] = variantIsMask(item, variant);
        qCDebug(lcSniModel) << "publishing icon for" << key << "size" << img.size() << "cacheKey" << img.cacheKey();
        return true;
    }

    void publishRow(std::size_t row)
    {
        if (!host || row >= handles.size() || row >= iconUrls.size()) {
            return;
        }
        const SniItemHandle handle = handles[row];
        const SniItemCold* cold = Detail::HostAccess::store(host).cold(handle);
        const StatusNotifierItem* item = Detail::HostAccess::itemObject(host, handle);
        if (!cold) {
            return;
        }
        for (int v = 0; v < 3; ++v) {
            republishVariant(item, cold->dbusService, cold->dbusPath, v, iconUrls[row]);
        }
    }

    void clearPublishedAt(std::size_t row)
    {
        if (row >= iconUrls.size()) {
            return;
        }
        for (int v = 0; v < 3; ++v) {
            if (!iconUrls[row].publishedKey[v].isEmpty()) {
                PhosphorServiceIconTheme::IconImageProvider::clearImage(iconUrls[row].publishedKey[v]);
                iconUrls[row].publishedKey[v].clear();
            }
        }
    }

    void clearAllPublished()
    {
        for (std::size_t row = 0; row < iconUrls.size(); ++row) {
            clearPublishedAt(row);
        }
        iconUrls.clear();
    }
};

StatusNotifierItemModel::StatusNotifierItemModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>())
{
}

StatusNotifierItemModel::~StatusNotifierItemModel()
{
    if (d) {
        if (d->host) {
            Detail::HostAccess::unregisterItemModel(d->host, this);
        }
        d->clearAllPublished();
    }
}

StatusNotifierHost* StatusNotifierItemModel::host() const
{
    return d->host;
}

void StatusNotifierItemModel::setHost(StatusNotifierHost* host)
{
    if (d->inTransaction) {
        d->hasPendingHost = true;
        d->pendingHost = host;
        return;
    }
    if (d->host == host) {
        return;
    }

    const QPointer<StatusNotifierItemModel> selfGuard(this);
    const QPointer<StatusNotifierHost> nextHost(host);
    const int previousCount = static_cast<int>(d->handles.size());

    if (d->host) {
        Detail::HostAccess::unregisterItemModel(d->host, this);
    }

    const std::size_t nextCount = nextHost ? Detail::HostAccess::store(nextHost).count() : 0;
    const bool needsReset = (previousCount > 0 || nextCount > 0);
    if (needsReset) {
        d->inTransaction = true;
        beginResetModel();
        if (!selfGuard) {
            return;
        }
        d->clearAllPublished();
        d->handles.clear();
        d->host = nextHost;
        if (d->host) {
            const auto hostHandles = Detail::HostAccess::store(d->host).handles();
            d->handles.assign(hostHandles.begin(), hostHandles.end());
            d->iconUrls.resize(d->handles.size());
            for (std::size_t i = 0; i < d->handles.size(); ++i) {
                d->publishRow(i);
            }
            Detail::HostAccess::registerItemModel(d->host, this);
        }
        endResetModel();
        if (!selfGuard) {
            return;
        }
        d->inTransaction = false;
    } else {
        d->clearAllPublished();
        d->handles.clear();
        d->host = nextHost;
        if (d->host) {
            Detail::HostAccess::registerItemModel(d->host, this);
        }
    }

    Q_EMIT hostChanged();
    if (!selfGuard) {
        return;
    }
    if (previousCount != static_cast<int>(d->handles.size())) {
        Q_EMIT countChanged();
        if (!selfGuard) {
            return;
        }
    }
    d->drainPending(this);
}

int StatusNotifierItemModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->handles.size());
}

QVariant StatusNotifierItemModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= d->handles.size() || !d->host) {
        return {};
    }
    const std::size_t row = static_cast<std::size_t>(index.row());
    const SniItemHandle handle = d->handles[row];
    const SniItemStore& store = Detail::HostAccess::store(d->host);

    const SniItemHot* hot = store.hot(handle);
    const SniItemCold* cold = store.cold(handle);
    const RemovingSniItemEntry* removing = nullptr;
    if (!hot || !cold) {
        removing = Detail::HostAccess::findRemovingItem(d->host, handle);
        if (!removing) {
            return {};
        }
        hot = &removing->hot;
        cold = &removing->cold;
    }

    const auto resolveItem = [&]() -> StatusNotifierItem* {
        return removing ? removing->object.data() : Detail::HostAccess::itemObject(d->host, handle);
    };

    switch (role) {
    case IdRole:
        return cold->id;
    case TitleRole:
        return cold->title;
    case CategoryRole:
        return cold->category;
    case StatusRole:
        return QVariant::fromValue(hot->status);
    case IconUrlRole:
        return d->iconUrls[row].url[kVariantNone];
    case OverlayIconUrlRole:
        return d->iconUrls[row].url[kVariantOverlay];
    case AttentionIconUrlRole:
        return d->iconUrls[row].url[kVariantAttention];
    case IconImageRole: {
        StatusNotifierItem* item = resolveItem();
        return item ? item->iconImage() : QImage{};
    }
    case OverlayIconImageRole: {
        StatusNotifierItem* item = resolveItem();
        return item ? item->overlayIconImage() : QImage{};
    }
    case AttentionIconImageRole: {
        StatusNotifierItem* item = resolveItem();
        return item ? item->attentionIconImage() : QImage{};
    }
    case ToolTipTitleRole:
        return cold->toolTipTitle;
    case ToolTipBodyRole:
        return cold->toolTipBody;
    case MenuPathRole:
        return cold->menuPath;
    case ItemIsMenuRole:
        return hot->itemIsMenu;
    case DBusServiceRole:
        return cold->dbusService;
    case DBusPathRole:
        return cold->dbusPath;
    case ItemObjectRole:
        return QVariant::fromValue<QObject*>(resolveItem());
    case WindowIdRole:
        return hot->windowId;
    case IconIsMaskRole:
        return d->iconUrls[row].isMask[kVariantNone];
    case OverlayIconIsMaskRole:
        return d->iconUrls[row].isMask[kVariantOverlay];
    case AttentionIconIsMaskRole:
        return d->iconUrls[row].isMask[kVariantAttention];
    default:
        return {};
    }
}

QHash<int, QByteArray> StatusNotifierItemModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {IdRole, QByteArrayLiteral("itemId")},
        {TitleRole, QByteArrayLiteral("title")},
        {CategoryRole, QByteArrayLiteral("category")},
        {StatusRole, QByteArrayLiteral("status")},
        {IconUrlRole, QByteArrayLiteral("iconUrl")},
        {OverlayIconUrlRole, QByteArrayLiteral("overlayIconUrl")},
        {AttentionIconUrlRole, QByteArrayLiteral("attentionIconUrl")},
        {IconImageRole, QByteArrayLiteral("iconImage")},
        {OverlayIconImageRole, QByteArrayLiteral("overlayIconImage")},
        {AttentionIconImageRole, QByteArrayLiteral("attentionIconImage")},
        {ToolTipTitleRole, QByteArrayLiteral("toolTipTitle")},
        {ToolTipBodyRole, QByteArrayLiteral("toolTipBody")},
        {MenuPathRole, QByteArrayLiteral("menuPath")},
        {ItemIsMenuRole, QByteArrayLiteral("itemIsMenu")},
        {DBusServiceRole, QByteArrayLiteral("dbusService")},
        {DBusPathRole, QByteArrayLiteral("dbusPath")},
        {ItemObjectRole, QByteArrayLiteral("item")},
        {WindowIdRole, QByteArrayLiteral("windowId")},
        {IconIsMaskRole, QByteArrayLiteral("iconIsMask")},
        {OverlayIconIsMaskRole, QByteArrayLiteral("overlayIconIsMask")},
        {AttentionIconIsMaskRole, QByteArrayLiteral("attentionIconIsMask")},
    };
    return kRoles;
}

void StatusNotifierItemModel::activate(int row, int x, int y, QWindow* window)
{
    if (auto* item = itemAt(row)) {
        item->activate(x, y, window);
    }
}

void StatusNotifierItemModel::secondaryActivate(int row, int x, int y, QWindow* window)
{
    if (auto* item = itemAt(row)) {
        item->secondaryActivate(x, y, window);
    }
}

void StatusNotifierItemModel::contextMenu(int row, int x, int y, QWindow* window)
{
    if (auto* item = itemAt(row)) {
        item->contextMenu(x, y, window);
    }
}

void StatusNotifierItemModel::scroll(int row, int delta, const QString& orientation)
{
    if (auto* item = itemAt(row)) {
        item->scroll(delta, orientation);
    }
}

StatusNotifierItem* StatusNotifierItemModel::itemAt(int row) const
{
    if (row < 0 || static_cast<std::size_t>(row) >= d->handles.size() || !d->host) {
        return nullptr;
    }
    const SniItemHandle handle = d->handles[static_cast<std::size_t>(row)];
    if (StatusNotifierItem* live = Detail::HostAccess::itemObject(d->host, handle)) {
        return live;
    }
    if (const RemovingSniItemEntry* removing = Detail::HostAccess::findRemovingItem(d->host, handle)) {
        return removing->object;
    }
    return nullptr;
}

namespace Detail {

void ItemModelObserverAccess::onItemAdded(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost,
                                          SniItemHandle handle)
{
    if (!model || model->d->host != expectedHost || !handle.isValid()) {
        return;
    }
    if (model->d->inTransaction) {
        model->d->needsResync = true;
        return;
    }
    if (model->d->indexOfHandle(handle) >= 0) {
        return;
    }
    const QPointer<StatusNotifierItemModel> selfGuard(model);
    // The rows have the order of the registrations, also when an app answers late.
    const SniItemStore& store = HostAccess::store(expectedHost);
    const SniItemHot* const added = store.hot(handle);
    if (!added) {
        return;
    }
    const auto next = std::ranges::find_if(model->d->handles, [&store, added](SniItemHandle other) {
        const SniItemHot* const hot = store.hot(other);
        return hot && hot->registrationSeq > added->registrationSeq;
    });
    const auto row = std::distance(model->d->handles.begin(), next);
    model->d->inTransaction = true;
    model->beginInsertRows({}, static_cast<int>(row), static_cast<int>(row));
    if (!selfGuard) {
        return;
    }
    model->d->handles.insert(model->d->handles.begin() + row, handle);
    model->d->iconUrls.emplace(model->d->iconUrls.begin() + row);
    model->d->publishRow(static_cast<std::size_t>(row));
    model->endInsertRows();
    if (!selfGuard) {
        return;
    }
    model->d->inTransaction = false;
    Q_EMIT model->countChanged();
    if (!selfGuard) {
        return;
    }
    model->d->drainPending(model);
}

void ItemModelObserverAccess::onItemRemoved(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost,
                                            SniItemHandle handle)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    if (model->d->inTransaction) {
        model->d->needsResync = true;
        return;
    }
    const int row = model->d->indexOfHandle(handle);
    if (row < 0) {
        return;
    }
    const QPointer<StatusNotifierItemModel> selfGuard(model);
    model->d->inTransaction = true;
    model->beginRemoveRows({}, row, row);
    if (!selfGuard) {
        return;
    }
    const std::size_t idx = static_cast<std::size_t>(row);
    model->d->clearPublishedAt(idx);
    model->d->iconUrls.erase(model->d->iconUrls.begin() + row);
    model->d->handles.erase(model->d->handles.begin() + row);
    model->endRemoveRows();
    if (!selfGuard) {
        return;
    }
    model->d->inTransaction = false;
    Q_EMIT model->countChanged();
    if (!selfGuard) {
        return;
    }
    model->d->drainPending(model);
}

void ItemModelObserverAccess::onItemChanged(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost,
                                            SniItemHandle handle, SniItemChangeMask mask)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    const int row = model->d->indexOfHandle(handle);
    if (row < 0) {
        return;
    }

    QList<int> roles;
    if (mask.has(SniItemChangeMask::Id)) {
        roles.append(StatusNotifierItemModel::IdRole);
    }
    if (mask.has(SniItemChangeMask::Title)) {
        roles.append(StatusNotifierItemModel::TitleRole);
    }
    if (mask.has(SniItemChangeMask::Category)) {
        roles.append(StatusNotifierItemModel::CategoryRole);
    }
    if (mask.has(SniItemChangeMask::Status)) {
        roles.append(StatusNotifierItemModel::StatusRole);
    }
    if (mask.has(SniItemChangeMask::ToolTip)) {
        roles.append(StatusNotifierItemModel::ToolTipTitleRole);
        roles.append(StatusNotifierItemModel::ToolTipBodyRole);
    }
    if (mask.has(SniItemChangeMask::MenuPath)) {
        roles.append(StatusNotifierItemModel::MenuPathRole);
        roles.append(StatusNotifierItemModel::ItemIsMenuRole);
    }
    if (mask.has(SniItemChangeMask::WindowId)) {
        roles.append(StatusNotifierItemModel::WindowIdRole);
    }
    if (mask.has(SniItemChangeMask::Icon)) {
        const std::size_t idx = static_cast<std::size_t>(row);
        const SniItemCold* cold = HostAccess::store(expectedHost).cold(handle);
        const StatusNotifierItem* item = HostAccess::itemObject(expectedHost, handle);
        bool anyIconChanged = false;
        if (cold && idx < model->d->iconUrls.size()) {
            for (int v = 0; v < 3; ++v) {
                anyIconChanged =
                    model->d->republishVariant(item, cold->dbusService, cold->dbusPath, v, model->d->iconUrls[idx])
                    || anyIconChanged;
            }
        }
        if (anyIconChanged) {
            roles.append(StatusNotifierItemModel::IconUrlRole);
            roles.append(StatusNotifierItemModel::OverlayIconUrlRole);
            roles.append(StatusNotifierItemModel::AttentionIconUrlRole);
            roles.append(StatusNotifierItemModel::IconImageRole);
            roles.append(StatusNotifierItemModel::OverlayIconImageRole);
            roles.append(StatusNotifierItemModel::AttentionIconImageRole);
            roles.append(StatusNotifierItemModel::IconIsMaskRole);
            roles.append(StatusNotifierItemModel::OverlayIconIsMaskRole);
            roles.append(StatusNotifierItemModel::AttentionIconIsMaskRole);
        }
    }
    if (roles.isEmpty()) {
        return;
    }
    const QModelIndex idx = model->index(row);
    Q_EMIT model->dataChanged(idx, idx, roles);
}

void ItemModelObserverAccess::onHostDestroyed(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost)
{
    if (!model || model->d->host != expectedHost) {
        return;
    }
    if (model->d->inTransaction) {
        model->d->pendingHostDestroyed = true;
        model->d->needsResync = true;
        return;
    }
    const QPointer<StatusNotifierItemModel> selfGuard(model);
    const int prev = static_cast<int>(model->d->handles.size());
    if (prev != 0) {
        model->d->inTransaction = true;
        model->beginResetModel();
        if (!selfGuard) {
            return;
        }
        model->d->handles.clear();
        model->d->clearAllPublished();
        model->d->host = nullptr;
        model->endResetModel();
        if (!selfGuard) {
            return;
        }
        model->d->inTransaction = false;
    } else {
        model->d->host = nullptr;
    }
    Q_EMIT model->hostChanged();
    if (!selfGuard) {
        return;
    }
    if (prev != 0) {
        Q_EMIT model->countChanged();
        if (!selfGuard) {
            return;
        }
    }
    model->d->drainPending(model);
}

} // namespace Detail

} // namespace PhosphorServiceSni
