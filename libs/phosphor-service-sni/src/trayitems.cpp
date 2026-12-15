// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/TrayItems.h>

#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>

#include <QHash>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>
#include <utility>
#include <vector>

namespace PhosphorServiceSni {

class TrayItems::Private
{
public:
    struct CachedRole
    {
        int role = -1;
        QString name;
    };

    QPointer<QAbstractItemModel> source;
    TrayPolicyTable policy;
    int maximumBarIcons = 2;
    bool attentionPromotion = true;

    // Cached role table from source->roleNames(), refreshed on setSource().
    std::vector<CachedRole> cachedRoles;
    int itemRole = -1;
    int itemIdRole = -1;
    int titleRole = -1;
    int statusRole = -1;
    int dbusServiceRole = -1;
    int dbusPathRole = -1;

    // Parallel to policy entries: tracks each live entry's QObject*.
    std::vector<QObject*> entryObjects;
    bool rowMappingExact = false;

    // Published QML-facing lists + O(1) lookup by instanceKey into `items`.
    QVariantList items;
    QVariantList barItems;
    QVariantList overflowItems;
    QHash<QString, int> publishedInstanceToItemPos;

    QHash<QObject*, QMetaObject::Connection> itemConnections;
    QHash<QObject*, QList<QPersistentModelIndex>> itemIndexes;
    QHash<QPersistentModelIndex, QObject*> destroyedItems;

    void cacheSourceRoles()
    {
        cachedRoles.clear();
        itemRole = -1;
        itemIdRole = -1;
        titleRole = -1;
        statusRole = -1;
        dbusServiceRole = -1;
        dbusPathRole = -1;
        if (!source) {
            return;
        }
        const QHash<int, QByteArray> roles = source->roleNames();
        cachedRoles.reserve(static_cast<std::size_t>(roles.size()));
        for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
            QString name = QString::fromUtf8(it.value());
            if (name == QLatin1String("item")) {
                itemRole = it.key();
            } else if (name == QLatin1String("itemId")) {
                itemIdRole = it.key();
            } else if (name == QLatin1String("title")) {
                titleRole = it.key();
            } else if (name == QLatin1String("status")) {
                statusRole = it.key();
            } else if (name == QLatin1String("dbusService")) {
                dbusServiceRole = it.key();
            } else if (name == QLatin1String("dbusPath")) {
                dbusPathRole = it.key();
            }
            cachedRoles.push_back({it.key(), std::move(name)});
        }
    }

    const QString* cachedRoleName(int role) const noexcept
    {
        for (const CachedRole& r : cachedRoles) {
            if (r.role == role) {
                return &r.name;
            }
        }
        return nullptr;
    }

    void publishFromPolicy(TrayItems* owner)
    {
        std::array<std::byte, 1024> stackBuf;
        std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
        std::pmr::vector<uint32_t> sortedIndices(&arena);
        std::pmr::vector<uint32_t> barIndices(&arena);
        std::pmr::vector<uint32_t> overflowIndices(&arena);

        policy.computeLayout(maximumBarIcons, attentionPromotion, sortedIndices, barIndices, overflowIndices);

        QVariantList nextItems;
        nextItems.reserve(static_cast<qsizetype>(sortedIndices.size()));
        QHash<QString, int> nextInstancePos;
        nextInstancePos.reserve(static_cast<qsizetype>(sortedIndices.size()));
        for (std::size_t pos = 0; pos < sortedIndices.size(); ++pos) {
            const TrayEntryCold& cold = policy.coldAt(sortedIndices[pos]);
            nextItems.append(cold.payload);
            if (!nextInstancePos.contains(cold.instanceKey)) {
                nextInstancePos.insert(cold.instanceKey, static_cast<int>(pos));
            }
        }

        QVariantList nextBar;
        nextBar.reserve(static_cast<qsizetype>(barIndices.size()));
        for (const uint32_t idx : barIndices) {
            nextBar.append(policy.coldAt(idx).payload);
        }

        QVariantList nextOverflow;
        nextOverflow.reserve(static_cast<qsizetype>(overflowIndices.size()));
        for (const uint32_t idx : overflowIndices) {
            nextOverflow.append(policy.coldAt(idx).payload);
        }

        const bool allChanged = (items != nextItems);
        const bool barChanged = (barItems != nextBar);
        const bool overflowChanged = (overflowItems != nextOverflow);

        items = std::move(nextItems);
        barItems = std::move(nextBar);
        overflowItems = std::move(nextOverflow);
        publishedInstanceToItemPos = std::move(nextInstancePos);

        const QPointer<TrayItems> guard(owner);
        if (allChanged) {
            Q_EMIT owner->itemsChanged();
            if (!guard) {
                return;
            }
        }
        if (barChanged) {
            Q_EMIT owner->barItemsChanged();
            if (!guard) {
                return;
            }
        }
        if (overflowChanged) {
            Q_EMIT owner->overflowItemsChanged();
        }
    }

    bool tryIncrementalDataChanged(TrayItems* owner, const QModelIndex& first, const QModelIndex& last,
                                   const QList<int>& roles)
    {
        if (!source || !rowMappingExact || first.parent().isValid() || last.parent().isValid() || !first.isValid()
            || !last.isValid()) {
            return false;
        }
        const int sourceCount = source->rowCount();
        if (sourceCount < 0 || static_cast<std::size_t>(sourceCount) != policy.entryCount()
            || static_cast<std::size_t>(sourceCount) != entryObjects.size()) {
            return false;
        }
        if (first.row() < 0 || last.row() < first.row() || last.row() >= sourceCount) {
            return false;
        }

        const bool rolesSpecified = !roles.isEmpty();
        bool touchesItem = !rolesSpecified;
        bool touchesPrefKey = !rolesSpecified;
        bool touchesInstanceKey = !rolesSpecified;
        bool touchesStatus = !rolesSpecified;
        if (rolesSpecified) {
            for (const int role : roles) {
                if (role == itemRole) {
                    touchesItem = true;
                }
                if (role == itemIdRole || role == titleRole || role == dbusPathRole) {
                    touchesPrefKey = true;
                }
                if (role == dbusServiceRole || role == dbusPathRole) {
                    touchesInstanceKey = true;
                }
                if (role == statusRole) {
                    touchesStatus = true;
                }
            }
        }

        bool anyInstanceChanged = false;
        for (int row = first.row(); row <= last.row(); ++row) {
            const std::size_t idx = static_cast<std::size_t>(row);
            const QModelIndex modelIdx = source->index(row, 0);
            if (touchesItem) {
                auto* object = itemRole < 0 ? nullptr : source->data(modelIdx, itemRole).value<QObject*>();
                if (!object || object != entryObjects[idx]) {
                    return false;
                }
            }

            TrayEntryHot hot = policy.hotAt(idx);
            TrayEntryCold& cold = policy.mutableColdAt(idx);
            if (rolesSpecified) {
                for (const int role : roles) {
                    if (const QString* name = cachedRoleName(role)) {
                        cold.payload.insert(*name, source->data(modelIdx, role));
                    }
                }
            } else {
                for (const CachedRole& r : cachedRoles) {
                    cold.payload.insert(r.name, source->data(modelIdx, r.role));
                }
            }

            if (touchesPrefKey) {
                const QString prefKey =
                    TrayPolicyTable::makePreferenceKey(cold.payload.value(QLatin1String("itemId")).toString(),
                                                       cold.payload.value(QLatin1String("title")).toString(),
                                                       cold.payload.value(QLatin1String("dbusPath")).toString());
                if (cold.preferenceKey != prefKey) {
                    cold.preferenceKey = prefKey;
                    cold.payload.insert(QStringLiteral("preferenceKey"), prefKey);
                    hot.orderRank = policy.rankForPreference(prefKey);
                    hot.visibility = policy.policyForPreference(prefKey);
                    cold.payload.insert(QStringLiteral("visibility"),
                                        TrayPolicyTable::visibilityPolicyLabel(hot.visibility));
                }
            }

            if (touchesInstanceKey) {
                const QString instKey =
                    TrayPolicyTable::makeInstanceKey(cold.payload.value(QLatin1String("dbusService")).toString(),
                                                     cold.payload.value(QLatin1String("dbusPath")).toString());
                if (cold.instanceKey != instKey) {
                    cold.instanceKey = instKey;
                    cold.payload.insert(QStringLiteral("instanceKey"), instKey);
                    anyInstanceChanged = true;
                }
            }

            if (touchesStatus) {
                const bool attn = cold.payload.value(QLatin1String("status")).toInt()
                    == static_cast<int>(StatusNotifierItem::Status::NeedsAttention);
                if (hot.attention != attn) {
                    hot.attention = attn;
                    cold.payload.insert(QStringLiteral("attention"), attn);
                }
            }

            policy.setHotAt(idx, hot);
        }

        if (anyInstanceChanged) {
            policy.rebuildInstanceIndex();
        }

        publishFromPolicy(owner);
        return true;
    }
};

TrayItems::TrayItems(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
}

TrayItems::~TrayItems() = default;

QAbstractItemModel* TrayItems::source() const
{
    return d->source;
}

void TrayItems::setSource(QAbstractItemModel* source)
{
    if (d->source == source) {
        return;
    }
    const QPointer<TrayItems> guard(this);
    if (d->source) {
        disconnect(d->source, nullptr, this, nullptr);
    }
    disconnectItems();
    d->source = source;
    d->cacheSourceRoles();
    if (source) {
        connect(source, &QAbstractItemModel::rowsInserted, this, &TrayItems::rebuild);
        connect(source, &QAbstractItemModel::rowsRemoved, this, &TrayItems::rebuild);
        connect(source, &QAbstractItemModel::rowsMoved, this, &TrayItems::rebuild);
        connect(source, &QAbstractItemModel::modelReset, this, [this] {
            d->destroyedItems.clear();
            d->cacheSourceRoles();
            rebuild();
        });
        connect(source, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex& first, const QModelIndex& last, const QList<int>& roles) {
                    if (roles.isEmpty() || roles.contains(d->itemRole)) {
                        for (auto it = d->destroyedItems.begin(); it != d->destroyedItems.end();) {
                            if (it.key().parent() == first.parent() && it.key().row() >= first.row()
                                && it.key().row() <= last.row()) {
                                it = d->destroyedItems.erase(it);
                            } else {
                                ++it;
                            }
                        }
                    }
                    if (!d->tryIncrementalDataChanged(this, first, last, roles)) {
                        rebuild();
                    }
                });
        connect(source, &QAbstractItemModel::layoutChanged, this, &TrayItems::rebuild);
        connect(source, &QObject::destroyed, this, [this] {
            const QPointer<TrayItems> selfGuard(this);
            d->source = nullptr;
            d->cachedRoles.clear();
            disconnectItems();
            d->policy.clearEntries();
            d->entryObjects.clear();
            d->rowMappingExact = false;
            d->publishFromPolicy(this);
            if (!selfGuard) {
                return;
            }
            Q_EMIT sourceChanged();
        });
    }
    rebuild();
    if (!guard) {
        return;
    }
    Q_EMIT sourceChanged();
}

QStringList TrayItems::order() const
{
    return d->policy.order();
}

void TrayItems::setOrder(const QStringList& order)
{
    if (!d->policy.setOrder(order)) {
        return;
    }
    const QPointer<TrayItems> guard(this);
    d->policy.recomputeRanksAndPolicies();
    d->publishFromPolicy(this);
    if (!guard) {
        return;
    }
    Q_EMIT orderChanged();
}

QVariantMap TrayItems::visibility() const
{
    return d->policy.visibility();
}

void TrayItems::setVisibility(const QVariantMap& visibility)
{
    if (!d->policy.setVisibility(visibility)) {
        return;
    }
    const QPointer<TrayItems> guard(this);
    d->policy.recomputeRanksAndPolicies();
    d->publishFromPolicy(this);
    if (!guard) {
        return;
    }
    Q_EMIT visibilityChanged();
}

int TrayItems::maximumBarIcons() const
{
    return d->maximumBarIcons;
}

void TrayItems::setMaximumBarIcons(int count)
{
    count = std::clamp(count, 0, 4);
    if (d->maximumBarIcons == count) {
        return;
    }
    const QPointer<TrayItems> guard(this);
    d->maximumBarIcons = count;
    d->publishFromPolicy(this);
    if (!guard) {
        return;
    }
    Q_EMIT maximumBarIconsChanged();
}

bool TrayItems::attentionPromotion() const
{
    return d->attentionPromotion;
}

void TrayItems::setAttentionPromotion(bool enabled)
{
    if (d->attentionPromotion == enabled) {
        return;
    }
    const QPointer<TrayItems> guard(this);
    d->attentionPromotion = enabled;
    d->publishFromPolicy(this);
    if (!guard) {
        return;
    }
    Q_EMIT attentionPromotionChanged();
}

QVariantList TrayItems::items() const
{
    return d->items;
}

QVariantList TrayItems::barItems() const
{
    return d->barItems;
}

QVariantList TrayItems::overflowItems() const
{
    return d->overflowItems;
}

QVariantMap TrayItems::itemByInstanceKey(const QString& key) const
{
    const auto it = d->publishedInstanceToItemPos.constFind(key);
    if (it == d->publishedInstanceToItemPos.constEnd()) {
        return {};
    }
    const int pos = it.value();
    if (pos < 0 || pos >= d->items.size()) {
        return {};
    }
    return d->items.at(pos).toMap();
}

void TrayItems::disconnectItems()
{
    for (const auto& connection : std::as_const(d->itemConnections)) {
        disconnect(connection);
    }
    d->itemConnections.clear();
    d->itemIndexes.clear();
    d->destroyedItems.clear();
}

void TrayItems::forgetItem(QObject* item)
{
    d->itemConnections.remove(item);
    for (const auto& index : d->itemIndexes.take(item)) {
        d->destroyedItems.insert(index, item);
    }
    std::array<std::byte, 256> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<uint32_t> toErase(&arena);
    for (std::size_t i = 0; i < d->entryObjects.size(); ++i) {
        if (d->entryObjects[i] == item) {
            toErase.push_back(static_cast<uint32_t>(i));
        }
    }
    if (!toErase.empty()) {
        d->policy.eraseEntries(toErase);
        std::size_t write = 0;
        std::size_t remPos = 0;
        for (std::size_t read = 0; read < d->entryObjects.size(); ++read) {
            if (remPos < toErase.size() && toErase[remPos] == read) {
                ++remPos;
                continue;
            }
            if (write != read) {
                d->entryObjects[write] = d->entryObjects[read];
            }
            ++write;
        }
        d->entryObjects.resize(write);
    }
    d->rowMappingExact = false;
    d->publishFromPolicy(this);
}

void TrayItems::rebuild()
{
    QSet<QObject*> liveObjects;
    QSet<QPersistentModelIndex> sourceIndexes;
    QHash<QObject*, QList<QPersistentModelIndex>> itemIndexes;

    d->policy.clearEntries();
    d->entryObjects.clear();
    bool exact = true;

    if (d->source) {
        if (d->cachedRoles.empty()) {
            d->cacheSourceRoles();
        }
        const int rowCount = d->source->rowCount();
        if (rowCount > 0) {
            d->policy.reserveEntries(static_cast<std::size_t>(rowCount));
            d->entryObjects.reserve(static_cast<std::size_t>(rowCount));
        }
        for (int row = 0; row < rowCount; ++row) {
            const QModelIndex index = d->source->index(row, 0);
            const QPersistentModelIndex persistentIndex(index);
            sourceIndexes.insert(persistentIndex);
            auto* object = d->itemRole < 0 ? nullptr : d->source->data(index, d->itemRole).value<QObject*>();
            if (d->destroyedItems.value(persistentIndex) != object) {
                d->destroyedItems.remove(persistentIndex);
            }
            if (!object || d->destroyedItems.contains(persistentIndex)) {
                exact = false;
                continue;
            }
            QVariantMap payload;
            for (const Private::CachedRole& r : d->cachedRoles) {
                payload.insert(r.name, d->source->data(index, r.role));
            }
            liveObjects.insert(object);
            itemIndexes[object].append(persistentIndex);
            if (!d->itemConnections.contains(object)) {
                QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership);
                d->itemConnections.insert(object, connect(object, &QObject::destroyed, this, [this, object] {
                                              forgetItem(object);
                                          }));
            }

            const QString prefKey = TrayPolicyTable::makePreferenceKey(
                payload.value(QLatin1String("itemId")).toString(), payload.value(QLatin1String("title")).toString(),
                payload.value(QLatin1String("dbusPath")).toString());
            const QString instKey =
                TrayPolicyTable::makeInstanceKey(payload.value(QLatin1String("dbusService")).toString(),
                                                 payload.value(QLatin1String("dbusPath")).toString());
            const TrayVisibilityPolicy visPolicy = d->policy.policyForPreference(prefKey);
            const bool attn = payload.value(QLatin1String("status")).toInt()
                == static_cast<int>(StatusNotifierItem::Status::NeedsAttention);

            payload.insert(QStringLiteral("preferenceKey"), prefKey);
            payload.insert(QStringLiteral("instanceKey"), instKey);
            payload.insert(QStringLiteral("visibility"), TrayPolicyTable::visibilityPolicyLabel(visPolicy));
            payload.insert(QStringLiteral("attention"), attn);

            TrayEntryHot hot;
            hot.orderRank = d->policy.rankForPreference(prefKey);
            hot.sourceOrder = static_cast<uint32_t>(row);
            hot.visibility = visPolicy;
            hot.attention = attn;

            TrayEntryCold cold;
            cold.preferenceKey = prefKey;
            cold.instanceKey = instKey;
            cold.payload = std::move(payload);

            d->policy.appendEntry(hot, std::move(cold));
            d->entryObjects.push_back(object);
        }
    } else {
        exact = false;
    }

    d->rowMappingExact = exact && d->source && (static_cast<int>(d->entryObjects.size()) == d->source->rowCount());

    for (auto it = d->itemConnections.begin(); it != d->itemConnections.end();) {
        if (!liveObjects.contains(it.key())) {
            disconnect(it.value());
            it = d->itemConnections.erase(it);
        } else {
            ++it;
        }
    }
    d->itemIndexes = std::move(itemIndexes);
    for (auto it = d->destroyedItems.begin(); it != d->destroyedItems.end();) {
        if (!it.key().isValid() || !sourceIndexes.contains(it.key())) {
            it = d->destroyedItems.erase(it);
        } else {
            ++it;
        }
    }

    d->publishFromPolicy(this);
}

} // namespace PhosphorServiceSni
