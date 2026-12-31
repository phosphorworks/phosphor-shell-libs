// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceSni/DBusMenuModel.h>
#include <PhosphorServiceSni/SniStore.h>

#include "dbusmenu_interface.h"
#include "dbusmenuhelpers.h"
#include "dbustypes.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QImage>
#include <QLoggingCategory>
#include <QPointer>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <vector>

Q_LOGGING_CATEGORY(lcSniMenu, "phosphor.service.sni.menu")

namespace PhosphorServiceSni {

namespace {

QList<int> rolesFromChangeMask(DBusMenuRowChangeMask mask)
{
    QList<int> roles;
    if (mask.has(DBusMenuRowChangeMask::Type)) {
        roles.append(DBusMenuModel::TypeRole);
    }
    if (mask.has(DBusMenuRowChangeMask::Label)) {
        roles.append(DBusMenuModel::LabelRole);
    }
    if (mask.has(DBusMenuRowChangeMask::Enabled)) {
        roles.append(DBusMenuModel::EnabledRole);
    }
    if (mask.has(DBusMenuRowChangeMask::Visible)) {
        roles.append(DBusMenuModel::VisibleRole);
    }
    if (mask.has(DBusMenuRowChangeMask::Icon)) {
        roles.append(DBusMenuModel::IconUrlRole);
        roles.append(DBusMenuModel::IconImageRole);
        roles.append(DBusMenuModel::IconIsMaskRole);
    }
    if (mask.has(DBusMenuRowChangeMask::ToggleType)) {
        roles.append(DBusMenuModel::ToggleTypeRole);
    }
    if (mask.has(DBusMenuRowChangeMask::ToggleState)) {
        roles.append(DBusMenuModel::ToggleStateRole);
    }
    if (mask.has(DBusMenuRowChangeMask::ChildrenDisplay)) {
        roles.append(DBusMenuModel::ChildrenDisplayRole);
    }
    if (mask.has(DBusMenuRowChangeMask::Shortcut)) {
        roles.append(DBusMenuModel::ShortcutRole);
    }
    return roles;
}

} // namespace

class DBusMenuModel::Private
{
public:
    explicit Private(DBusMenuModel* q)
        : q(q)
    {
    }
    DBusMenuModel* q;

    QString service;
    QString path;
    int rootId = 0;
    bool valid = false;

    std::unique_ptr<ComCanonicalDbusmenuInterface> proxy;
    QStringList themePaths;
    uint revision = 0;
    quint64 proxyGeneration = 0;
    QPointer<QDBusPendingCallWatcher> pendingLayoutWatcher;
    QPointer<QDBusPendingCallWatcher> pendingThemePaths;
    bool rebuildScheduled = false;
    bool inReset = false;
    bool deferredRebuild = false;
    bool deferredRefresh = false;
    std::vector<int> openedIds;
    DBusMenuStore store;

    void buildProxy();
    void readThemePaths();
    void refresh();
    void scheduleProxyRebuild();
    void runScheduledRebuild();
    void drainDeferredAfterReset();
    [[nodiscard]] bool flushPendingRebuild();
    void onLayoutUpdated(uint rev, int parent);
    void onPropertiesUpdated(const DBusMenuItemPropertiesList& updated, const DBusMenuItemKeysList& removed);

    void ensureRowIconCached(std::size_t rowIdx) const
    {
        const DBusMenuRowCold* cold = store.coldAt(rowIdx);
        if (!cold || cold->iconCacheValid) {
            return;
        }
        const QImage img = resolveMenuIcon(cold->iconName, cold->iconData, 16, themePaths);
        const QString url = iconToDataUrl(img);
        const bool isMask = cold->iconName.endsWith(QLatin1String("-symbolic"))
            || PhosphorServiceIconTheme::IconThemeResolver::isMask(img);
        store.setIconCacheAt(rowIdx, img, url, isMask);
    }
};

void DBusMenuModel::Private::scheduleProxyRebuild()
{
    if (rebuildScheduled) {
        return;
    }
    rebuildScheduled = true;
    QMetaObject::invokeMethod(
        q,
        [this]() {
            if (rebuildScheduled) {
                runScheduledRebuild();
            }
        },
        Qt::QueuedConnection);
}

void DBusMenuModel::Private::runScheduledRebuild()
{
    if (inReset) {
        deferredRebuild = true;
        return;
    }
    rebuildScheduled = false;
    const QPointer<DBusMenuModel> guard(q);
    const quint64 genBefore = proxyGeneration;
    buildProxy();
    if (!guard) {
        return;
    }
    // Only refresh when buildProxy() installed this call's proxy and no newer
    // deferred rebuild already superseded it.
    if (proxyGeneration == genBefore + 1) {
        refresh();
    }
}

void DBusMenuModel::Private::drainDeferredAfterReset()
{
    const QPointer<DBusMenuModel> guard(q);
    if (deferredRebuild) {
        deferredRebuild = false;
        deferredRefresh = false;
        runScheduledRebuild();
        return;
    }
    if (deferredRefresh && guard) {
        deferredRefresh = false;
        refresh();
    }
}

bool DBusMenuModel::Private::flushPendingRebuild()
{
    if (rebuildScheduled) {
        runScheduledRebuild();
        return true;
    }
    return false;
}

void DBusMenuModel::Private::buildProxy()
{
    if (inReset) {
        deferredRebuild = true;
        return;
    }
    const QPointer<DBusMenuModel> guard(q);
    ++proxyGeneration;
    proxy.reset();
    revision = 0;
    openedIds.clear();
    if (store.rowCount() > 0) {
        inReset = true;
        q->beginResetModel();
        if (!guard) {
            return;
        }
        store.clear();
        q->endResetModel();
        if (!guard) {
            return;
        }
        inReset = false;
        Q_EMIT q->countChanged();
        if (!guard) {
            return;
        }
        if (deferredRebuild) {
            drainDeferredAfterReset();
            return;
        }
    }
    if (valid) {
        valid = false;
        Q_EMIT q->validChanged();
        if (!guard) {
            return;
        }
    }
    if (pendingLayoutWatcher) {
        pendingLayoutWatcher->disconnect();
        pendingLayoutWatcher->deleteLater();
        pendingLayoutWatcher.clear();
    }
    if (pendingThemePaths) {
        pendingThemePaths->disconnect(q);
        pendingThemePaths->deleteLater();
        pendingThemePaths.clear();
    }
    themePaths.clear();
    if (service.isEmpty() || path.isEmpty()) {
        return;
    }
    proxy = std::make_unique<ComCanonicalDbusmenuInterface>(service, path, QDBusConnection::sessionBus(), q);
    QObject::connect(proxy.get(), &ComCanonicalDbusmenuInterface::LayoutUpdated, q, [this](uint r, int p) {
        onLayoutUpdated(r, p);
    });
    QObject::connect(proxy.get(), &ComCanonicalDbusmenuInterface::ItemsPropertiesUpdated, q,
                     [this](const DBusMenuItemPropertiesList& u, const DBusMenuItemKeysList& r) {
                         onPropertiesUpdated(u, r);
                     });
    readThemePaths();
}

void DBusMenuModel::Private::readThemePaths()
{
    // The app can be slow or silent, so the thread does not wait for it. The bus ends the read when the app goes away.
    static constexpr int kNoTimeout = std::numeric_limits<int>::max();
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                       QStringLiteral("Get"));
    call << QStringLiteral("com.canonical.dbusmenu") << QStringLiteral("IconThemePath");
    auto* const read = new QDBusPendingCallWatcher(proxy->connection().asyncCall(call, kNoTimeout), q);
    pendingThemePaths = read;
    QObject::connect(read, &QDBusPendingCallWatcher::finished, q, [this, read] {
        read->deleteLater();
        pendingThemePaths.clear();
        const QDBusPendingReply<QDBusVariant> reply(*read);
        if (reply.isError()) {
            return;
        }
        const QVariant value = reply.value().variant();
        const QStringList paths = value.typeId() == QMetaType::QStringList ? value.toStringList() : QStringList();
        if (paths == themePaths) {
            return;
        }
        themePaths = paths;
        // Entries that came first can have icons in these folders.
        store.invalidateIconCaches();
        if (!inReset && store.rowCount() > 0) {
            Q_EMIT q->dataChanged(
                q->index(0), q->index(static_cast<int>(store.rowCount()) - 1),
                {DBusMenuModel::IconUrlRole, DBusMenuModel::IconImageRole, DBusMenuModel::IconIsMaskRole});
        }
    });
}

void DBusMenuModel::Private::refresh()
{
    if (inReset) {
        deferredRefresh = true;
        return;
    }
    deferredRefresh = false;
    if (!proxy) {
        if (valid) {
            valid = false;
            Q_EMIT q->validChanged();
        }
        return;
    }

    if (pendingLayoutWatcher) {
        pendingLayoutWatcher->disconnect();
        pendingLayoutWatcher->deleteLater();
        pendingLayoutWatcher.clear();
    }

    auto pending = proxy->GetLayout(rootId, 1, QStringList());
    auto* watcher = new QDBusPendingCallWatcher(pending, q);
    pendingLayoutWatcher = watcher;
    const quint64 replyGen = proxyGeneration;
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, q, [this, watcher, replyGen] {
        watcher->deleteLater();
        const QPointer<DBusMenuModel> guard(q);
        if (replyGen != proxyGeneration) {
            return;
        }
        QDBusPendingReply<uint, DBusMenuLayoutItem> reply = *watcher;
        if (reply.isError()) {
            qCInfo(lcSniMenu) << "GetLayout failed for" << service << path << ":" << reply.error().message();
            if (valid) {
                valid = false;
                Q_EMIT q->validChanged();
                if (!guard) {
                    return;
                }
            }
            Q_EMIT q->loadFailed(reply.error().message());
            return;
        }
        revision = reply.argumentAt<0>();
        const DBusMenuLayoutItem root = reply.argumentAt<1>();

        std::vector<DBusMenuRawRow> incoming;
        incoming.reserve(static_cast<std::size_t>(root.children.size()));
        for (const auto& childVariant : root.children) {
            DBusMenuLayoutItem child = unpackLayoutVariant(childVariant);
            DBusMenuRawRow raw;
            raw.menuId = child.id;
            raw.properties = std::move(child.properties);
            incoming.push_back(std::move(raw));
        }

        if (store.matchesShape(incoming)) {
            store.replaceLevel(incoming);
            if (store.rowCount() > 0) {
                Q_EMIT q->dataChanged(q->index(0), q->index(static_cast<int>(store.rowCount()) - 1));
                if (!guard) {
                    return;
                }
            }
        } else {
            const std::size_t prevCount = store.rowCount();
            inReset = true;
            q->beginResetModel();
            if (!guard) {
                return;
            }
            store.replaceLevel(incoming);
            q->endResetModel();
            if (!guard) {
                return;
            }
            inReset = false;
            if (prevCount != store.rowCount()) {
                Q_EMIT q->countChanged();
                if (!guard) {
                    return;
                }
            }
            if (deferredRebuild || deferredRefresh) {
                drainDeferredAfterReset();
                return;
            }
        }

        if (!valid) {
            valid = true;
            Q_EMIT q->validChanged();
            if (!guard) {
                return;
            }
        }
        qCDebug(lcSniMenu) << "loaded" << service << path << "rows=" << store.rowCount();
        Q_EMIT q->loaded();
    });
}

void DBusMenuModel::Private::onLayoutUpdated(uint rev, int parent)
{
    if (parent != rootId && parent != 0) {
        return;
    }
    if (rev != 0 && rev <= revision) {
        return;
    }
    refresh();
}

void DBusMenuModel::Private::onPropertiesUpdated(const DBusMenuItemPropertiesList& updated,
                                                 const DBusMenuItemKeysList& removed)
{
    const QPointer<DBusMenuModel> guard(q);
    for (const auto& upd : updated) {
        const DBusMenuRowPatchResult res = store.applyPropertyUpdate(upd.id, upd.properties);
        if (res.rowIndex >= 0 && res.mask.any()) {
            const QModelIndex idx = q->index(res.rowIndex);
            Q_EMIT q->dataChanged(idx, idx, rolesFromChangeMask(res.mask));
            if (!guard) {
                return;
            }
        }
    }
    for (const auto& rem : removed) {
        const DBusMenuRowPatchResult res = store.applyPropertyRemovals(rem.id, rem.keys);
        if (res.rowIndex >= 0 && res.mask.any()) {
            const QModelIndex idx = q->index(res.rowIndex);
            Q_EMIT q->dataChanged(idx, idx, rolesFromChangeMask(res.mask));
            if (!guard) {
                return;
            }
        }
    }
}

DBusMenuModel::DBusMenuModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>(this))
{
    registerDBusTypes();
}

DBusMenuModel::~DBusMenuModel() = default;

QString DBusMenuModel::service() const
{
    return d->service;
}
QString DBusMenuModel::path() const
{
    return d->path;
}
int DBusMenuModel::rootId() const
{
    return d->rootId;
}
bool DBusMenuModel::valid() const
{
    return d->valid;
}

void DBusMenuModel::setService(const QString& service)
{
    if (d->service == service) {
        return;
    }
    d->service = service;
    d->scheduleProxyRebuild();
    Q_EMIT sourceChanged();
}

void DBusMenuModel::setPath(const QString& path)
{
    if (d->path == path) {
        return;
    }
    d->path = path;
    d->scheduleProxyRebuild();
    Q_EMIT sourceChanged();
}

void DBusMenuModel::setRootId(int id)
{
    if (d->rootId == id) {
        return;
    }
    const QPointer<DBusMenuModel> guard(this);
    d->rootId = id;
    if (!d->flushPendingRebuild()) {
        d->refresh();
    }
    if (!guard) {
        return;
    }
    Q_EMIT rootIdChanged();
}

int DBusMenuModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->store.rowCount());
}

QVariant DBusMenuModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0) {
        return {};
    }
    const std::size_t rowIdx = static_cast<std::size_t>(index.row());
    const DBusMenuRowHot* hot = d->store.hotAt(rowIdx);
    const DBusMenuRowCold* cold = d->store.coldAt(rowIdx);
    if (!hot || !cold) {
        return {};
    }

    switch (role) {
    case IdRole:
        return hot->menuId;
    case TypeRole:
        return DBusMenuStore::rowTypeLabel(hot->type);
    case LabelRole:
        return cold->label;
    case EnabledRole:
        return hot->enabled;
    case VisibleRole:
        return hot->visible;
    case IconUrlRole:
        d->ensureRowIconCached(rowIdx);
        return cold->cachedIconUrl;
    case IconImageRole:
        d->ensureRowIconCached(rowIdx);
        return cold->cachedIconImage;
    case ToggleTypeRole:
        return DBusMenuStore::toggleTypeLabel(hot->toggleType);
    case ToggleStateRole:
        return static_cast<int>(hot->toggleState);
    case ChildrenDisplayRole:
        return hot->hasChildren ? DBusMenuStore::submenuLabel() : QString();
    case ShortcutRole:
        return cold->shortcut;
    case IconIsMaskRole:
        d->ensureRowIconCached(rowIdx);
        return cold->cachedIconIsMask;
    default:
        return {};
    }
}

QHash<int, QByteArray> DBusMenuModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {IdRole, QByteArrayLiteral("menuId")},
        {TypeRole, QByteArrayLiteral("itemType")},
        {LabelRole, QByteArrayLiteral("label")},
        {EnabledRole, QByteArrayLiteral("itemEnabled")},
        {VisibleRole, QByteArrayLiteral("itemVisible")},
        {IconUrlRole, QByteArrayLiteral("iconUrl")},
        {IconImageRole, QByteArrayLiteral("iconImage")},
        {ToggleTypeRole, QByteArrayLiteral("toggleType")},
        {ToggleStateRole, QByteArrayLiteral("toggleState")},
        {ChildrenDisplayRole, QByteArrayLiteral("childrenDisplay")},
        {ShortcutRole, QByteArrayLiteral("shortcut")},
        {IconIsMaskRole, QByteArrayLiteral("iconIsMask")},
    };
    return kRoles;
}

void DBusMenuModel::triggerItem(int row)
{
    const QPointer<DBusMenuModel> guard(this);
    (void)d->flushPendingRebuild();
    if (!guard || !d->proxy || row < 0) {
        return;
    }
    const DBusMenuRowHot* hot = d->store.hotAt(static_cast<std::size_t>(row));
    if (!hot || !hot->enabled) {
        return;
    }
    d->proxy->Event(hot->menuId, QStringLiteral("clicked"), QDBusVariant(0), dbusmenuTimestamp());
}

int DBusMenuModel::aboutToShowSubmenu(int row)
{
    const QPointer<DBusMenuModel> guard(this);
    (void)d->flushPendingRebuild();
    if (!guard || !d->proxy || row < 0) {
        return -1;
    }
    const DBusMenuRowHot* hot = d->store.hotAt(static_cast<std::size_t>(row));
    if (!hot || !hot->hasChildren) {
        return -1;
    }
    const int menuId = hot->menuId;
    auto* watcher = new QDBusPendingCallWatcher(d->proxy->AboutToShow(menuId), this);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher]() {
        watcher->deleteLater();
    });
    if (std::find(d->openedIds.cbegin(), d->openedIds.cend(), menuId) == d->openedIds.cend()) {
        d->proxy->Event(menuId, QStringLiteral("opened"), QDBusVariant(0), dbusmenuTimestamp());
        d->openedIds.push_back(menuId);
    }
    return menuId;
}

void DBusMenuModel::aboutToShow()
{
    const QPointer<DBusMenuModel> guard(this);
    (void)d->flushPendingRebuild();
    if (!guard || !d->proxy) {
        return;
    }
    auto* watcher = new QDBusPendingCallWatcher(d->proxy->AboutToShow(d->rootId), this);
    const int rootIdSnapshot = d->rootId;
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, rootIdSnapshot]() {
        watcher->deleteLater();
        const QDBusPendingReply<bool> reply = *watcher;
        if (reply.isError()) {
            return;
        }
        if (reply.value() && rootIdSnapshot == d->rootId) {
            d->refresh();
        }
    });
    if (std::find(d->openedIds.cbegin(), d->openedIds.cend(), d->rootId) == d->openedIds.cend()) {
        d->proxy->Event(d->rootId, QStringLiteral("opened"), QDBusVariant(0), dbusmenuTimestamp());
        d->openedIds.push_back(d->rootId);
    }
}

void DBusMenuModel::refresh()
{
    const QPointer<DBusMenuModel> guard(this);
    const bool flushed = d->flushPendingRebuild();
    if (!guard) {
        return;
    }
    qCDebug(lcSniMenu) << "refresh() invoked for" << d->service << d->path << "proxy=" << (d->proxy ? "live" : "null");
    if (!flushed) {
        d->refresh();
    }
}

void DBusMenuModel::aboutToHide()
{
    const QPointer<DBusMenuModel> guard(this);
    (void)d->flushPendingRebuild();
    if (!guard) {
        return;
    }
    if (!d->proxy) {
        d->openedIds.clear();
        return;
    }
    if (d->openedIds.empty()) {
        return;
    }
    std::array<std::byte, 256> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<int> toClose(&arena);
    toClose.reserve(d->openedIds.size() + 1);
    toClose.insert(toClose.end(), d->openedIds.begin(), d->openedIds.end());
    if (std::find(toClose.cbegin(), toClose.cend(), d->rootId) == toClose.cend()) {
        toClose.push_back(d->rootId);
    }
    const uint ts = dbusmenuTimestamp();
    for (auto it = toClose.crbegin(); it != toClose.crend(); ++it) {
        d->proxy->Event(*it, QStringLiteral("closed"), QDBusVariant(0), ts);
    }
    d->openedIds.clear();
}

} // namespace PhosphorServiceSni
