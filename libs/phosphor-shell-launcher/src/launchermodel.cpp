// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/LauncherModel.h>

#include <QLoggingCategory>
#include <QPointer>
#include <QScopeGuard>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>

namespace {
// Every provider logs its own activation refusals. Without this category,
// model-level refusals would leave no trace when activation does nothing.
Q_LOGGING_CATEGORY(lcLauncherModel, "phosphor.launcher.model")

// The "actions" filter shows results that do something. A clip of the
// clipboard is not one, and its history would come before the actions.
bool isActionExcludedId(const QString& id)
{
    return id == QLatin1String("apps") || id == QLatin1String("windows") || id == QLatin1String("emoji")
        || id == QLatin1String("clipboard");
}
} // namespace

namespace PhosphorShellLauncher {

using PhosphorRegistry::ILauncherProvider;
using PhosphorRegistry::LauncherResult;

LauncherModel::LauncherModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

LauncherModel::~LauncherModel() = default;

void LauncherModel::addProvider(ILauncherProvider* provider)
{
    if (!provider) {
        return;
    }
    const bool exists = std::any_of(m_providers.cbegin(), m_providers.cend(), [provider](const ProviderEntry& entry) {
        return entry.provider == provider;
    });
    if (exists) {
        return;
    }

    QString id = provider->id();
    const bool excluded = isActionExcludedId(id);
    m_providers.push_back(
        ProviderEntry{provider, std::move(id), provider->displayName(), provider->iconName(), 0, excluded, false});
    connect(provider, &ILauncherProvider::resultsChanged, this, [this] {
        rebuild();
    });
    // Not owned, so a provider destroyed under this model must drop out rather
    // than dangle. Mark it dead first and compact m_providers inside
    // beginResetModel()/endResetModel() so observers still read valid cached
    // metadata during modelAboutToBeReset.
    connect(provider, &QObject::destroyed, this, [this, provider] {
        bool found = false;
        for (ProviderEntry& entry : m_providers) {
            if (entry.provider == provider) {
                entry.provider = nullptr;
                found = true;
                break;
            }
        }
        if (!found) {
            return;
        }
        m_hasDeadProviders = true;
        if (m_batchingQueryDepth == 0) {
            rebuild(/*force=*/true, /*forceProvidersChanged=*/true);
        }
    });
    const QPointer<LauncherModel> selfGuard(this);
    provider->setQuery(m_query);
    if (!selfGuard) {
        return;
    }
    if (m_inReset) {
        m_pendingRebuild = true;
        m_pendingProvidersChanged = true;
        return;
    }
    Q_EMIT providersChanged();
}

QList<ILauncherProvider*> LauncherModel::providerObjects() const
{
    QList<ILauncherProvider*> out;
    out.reserve(static_cast<qsizetype>(m_providers.size()));
    for (const ProviderEntry& entry : m_providers) {
        if (entry.provider) {
            out.append(entry.provider);
        }
    }
    return out;
}

QString LauncherModel::query() const
{
    return m_query;
}

void LauncherModel::setQuery(const QString& query)
{
    if (m_query == query) {
        return;
    }
    const QPointer<LauncherModel> selfGuard(this);
    m_query = query;
    Q_EMIT queryChanged();
    if (!selfGuard) {
        return;
    }
    // Coalesce synchronous provider updates into one rebuild across the outer
    // setQuery call.
    ++m_batchingQueryDepth;
    auto depthGuard = qScopeGuard([this, selfGuard] {
        if (selfGuard) {
            --m_batchingQueryDepth;
        }
    });

    std::array<std::byte, 512> snapshotBuf;
    std::pmr::monotonic_buffer_resource arena(snapshotBuf.data(), snapshotBuf.size());
    std::pmr::vector<QPointer<ILauncherProvider>> snapshot(&arena);
    snapshot.reserve(m_providers.size());
    for (const ProviderEntry& entry : m_providers) {
        if (entry.provider) {
            snapshot.emplace_back(entry.provider);
        }
    }
    for (const QPointer<ILauncherProvider>& provider : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (provider) {
            provider->setQuery(m_query);
        }
    }
    if (!selfGuard) {
        return;
    }
    if (m_batchingQueryDepth == 1) {
        const bool forceDead = m_hasDeadProviders;
        // Decrement before rebuild() so rebuild() sees depth 0.
        --m_batchingQueryDepth;
        depthGuard.dismiss();
        rebuild(/*force=*/forceDead, /*forceProvidersChanged=*/forceDead);
    }
}

bool LauncherModel::active() const
{
    return m_active;
}

void LauncherModel::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    const QPointer<LauncherModel> selfGuard(this);
    m_active = active;
    Q_EMIT activeChanged();
    if (!selfGuard) {
        return;
    }
    if (m_active && m_rebuildDeferred) {
        rebuild();
    }
}

QString LauncherModel::providerFilter() const
{
    return m_providerFilter;
}

void LauncherModel::setProviderFilter(const QString& providerId)
{
    if (m_providerFilter == providerId) {
        return;
    }
    const QPointer<LauncherModel> selfGuard(this);
    m_providerFilter = providerId;
    Q_EMIT providerFilterChanged();
    if (!selfGuard) {
        return;
    }
    rebuild();
}

void LauncherModel::setPinnedApps(const QStringList& ids)
{
    if (m_pinnedApps == ids) {
        return;
    }
    m_pinnedApps = ids;
    rebuild();
}

void LauncherModel::cycleProviderFilter(int direction)
{
    // The cycle is "all", then each live provider that currently has rows or is
    // "emoji" (whose browse grid is available on an empty query), in
    // registration order.
    QStringList ring{QString()};
    ring.reserve(static_cast<qsizetype>(m_providers.size()) + 1);
    for (const ProviderEntry& entry : m_providers) {
        if (entry.provider && (entry.count > 0 || entry.id == QLatin1String("emoji"))) {
            ring.append(entry.id);
        }
    }
    if (ring.size() <= 1) {
        setProviderFilter(QString());
        return;
    }
    const int at = ring.indexOf(m_providerFilter);
    if (at < 0) {
        setProviderFilter(QString());
        return;
    }
    const int step = direction < 0 ? -1 : 1;
    const int n = static_cast<int>(ring.size());
    setProviderFilter(ring.at(((at + step) % n + n) % n));
}

QVariantList LauncherModel::providers() const
{
    QVariantList out;
    out.reserve(static_cast<qsizetype>(m_providers.size()));
    for (const ProviderEntry& entry : m_providers) {
        if (!entry.provider) {
            continue;
        }
        QVariantMap map;
        map.insert(QStringLiteral("id"), entry.id);
        map.insert(QStringLiteral("name"), entry.displayName);
        map.insert(QStringLiteral("iconName"), entry.iconName);
        map.insert(QStringLiteral("count"), entry.count);
        out.append(std::move(map));
    }
    return out;
}

QObject* LauncherModel::emojiProvider() const
{
    for (const ProviderEntry& entry : m_providers) {
        if (entry.provider && entry.id == QLatin1String("emoji")) {
            return entry.provider;
        }
    }
    return nullptr;
}

void LauncherModel::rebuild(bool force, bool forceProvidersChanged)
{
    if (m_inReset) {
        m_pendingRebuild = true;
        m_pendingForce = m_pendingForce || force;
        m_pendingProvidersChanged = m_pendingProvidersChanged || forceProvidersChanged;
        return;
    }

    const QPointer<LauncherModel> selfGuard(this);
    for (;;) {
        if (m_batchingQueryDepth > 0 && !force) {
            return;
        }
        if (!m_active && !force) {
            m_rebuildDeferred = true;
            return;
        }
        m_rebuildDeferred = false;

        const std::size_t rawProviderCount = m_providers.size();
        struct StagedProvider
        {
            QString id;
            QString displayName;
            QString iconName;
            int count = 0;
            bool isActionExcluded = false;
        };
        struct Group
        {
            uint32_t newProviderIndex = 0;
            QList<LauncherResult> results;
            int best = 0;
        };

        std::array<std::byte, 4096> scratchBuf;
        std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
        std::pmr::vector<StagedProvider> staged(&arena);
        std::pmr::vector<Group> groups(&arena);
        staged.reserve(rawProviderCount);
        groups.reserve(rawProviderCount);

        const auto byScoreDesc = [](const LauncherResult& a, const LauncherResult& b) {
            return a.score > b.score;
        };

        const bool emptyQuery = m_query.isEmpty();
        // The "actions" filter shows the actions before the user types. The
        // unfiltered list shows only the providers that list on an empty query.
        const bool filterIsActions = (m_providerFilter == QLatin1String("actions"));
        bool hasPendingRemovals = false;
        bool providersDidChange = forceProvidersChanged;
        for (std::size_t i = 0; i < rawProviderCount; ++i) {
            ProviderEntry& entry = m_providers[i];
            if (!entry.provider) {
                entry.pendingRemoval = true;
                hasPendingRemovals = true;
                providersDidChange = true;
                continue;
            }
            entry.pendingRemoval = false;

            const uint32_t newIdx = static_cast<uint32_t>(staged.size());
            QString id = entry.provider->id();
            QString displayName = entry.provider->displayName();
            QString iconName = entry.provider->iconName();
            const bool excluded = isActionExcludedId(id);
            if (id != entry.id || displayName != entry.displayName || iconName != entry.iconName) {
                providersDidChange = true;
            }

            int resultCount = 0;
            if (!emptyQuery || (filterIsActions && !excluded) || entry.provider->listsOnEmptyQuery()) {
                QList<LauncherResult> results = entry.provider->results();
                resultCount = static_cast<int>(results.size());
                if (!results.isEmpty()) {
                    if (!std::is_sorted(results.cbegin(), results.cend(), byScoreDesc)) {
                        std::stable_sort(results.begin(), results.end(), byScoreDesc);
                    }
                    const int bestScore = results.first().score;
                    groups.push_back(Group{newIdx, std::move(results), bestScore});
                }
            }
            if (entry.count != resultCount) {
                providersDidChange = true;
            }
            staged.push_back(
                StagedProvider{std::move(id), std::move(displayName), std::move(iconName), resultCount, excluded});
        }

        std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
            if (a.best != b.best) {
                return a.best > b.best;
            }
            return a.newProviderIndex < b.newProviderIndex;
        });

        // Keep the filter of a live provider that has no rows: the caller or
        // the user asked for it, and the list is empty. Drop the filter only
        // when its provider is gone, so the surface falls back to "all". Apply the clear inside beginResetModel so
        // modelAboutToBeReset observers still see pre-reset state.
        bool filterCleared = false;
        if (!m_providerFilter.isEmpty() && !filterIsActions) {
            filterCleared = std::none_of(staged.cbegin(), staged.cend(), [this](const StagedProvider& p) {
                return p.id == m_providerFilter;
            });
        }

        const bool effectiveFilterEmpty = filterCleared || m_providerFilter.isEmpty();
        // The start page has the pinned apps and then the windows. The provider
        // gives every app to the apps filter.
        if (emptyQuery && effectiveFilterEmpty && m_pinnedApps) {
            std::erase_if(groups, [&staged](const Group& group) {
                const QString& id = staged[group.newProviderIndex].id;
                return id != QLatin1String("apps") && id != QLatin1String("windows");
            });
            const auto apps = std::find_if(groups.begin(), groups.end(), [&staged](const Group& group) {
                return staged[group.newProviderIndex].id == QLatin1String("apps");
            });
            if (apps != groups.end()) {
                QList<LauncherResult> pinned;
                for (const QString& id : *m_pinnedApps) {
                    const auto it =
                        std::find_if(apps->results.begin(), apps->results.end(), [&id](const LauncherResult& r) {
                            return r.id.compare(id, Qt::CaseInsensitive) == 0;
                        });
                    if (it != apps->results.end()) {
                        pinned.append(*it);
                    }
                }
                apps->results = std::move(pinned);
                std::rotate(groups.begin(), apps, std::next(apps));
            }
        }
        qsizetype totalRows = 0;
        for (const Group& group : groups) {
            const StagedProvider& p = staged[group.newProviderIndex];
            if (filterIsActions ? p.isActionExcluded : (!effectiveFilterEmpty && p.id != m_providerFilter)) {
                continue;
            }
            totalRows += group.results.size();
        }

        QList<Row> rows;
        rows.reserve(totalRows);
        for (Group& group : groups) {
            const StagedProvider& p = staged[group.newProviderIndex];
            if (filterIsActions ? p.isActionExcluded : (!effectiveFilterEmpty && p.id != m_providerFilter)) {
                continue;
            }
            for (LauncherResult& result : group.results) {
                rows.append(Row{group.newProviderIndex, std::move(result)});
            }
        }

        const int oldCount = static_cast<int>(m_rows.size());
        m_inReset = true;
        beginResetModel();
        if (!selfGuard) {
            return;
        }
        // Remove only entries marked before beginResetModel() so indices
        // [0..staged.size()-1] stay aligned with rows and staged even if a
        // modelAboutToBeReset slot destroys or adds a provider.
        if (hasPendingRemovals) {
            std::erase_if(m_providers, [](const ProviderEntry& entry) {
                return entry.pendingRemoval;
            });
        }
        const std::size_t commitCount = std::min(m_providers.size(), staged.size());
        for (std::size_t i = 0; i < commitCount; ++i) {
            m_providers[i].id = std::move(staged[i].id);
            m_providers[i].displayName = std::move(staged[i].displayName);
            m_providers[i].iconName = std::move(staged[i].iconName);
            m_providers[i].count = staged[i].count;
            m_providers[i].isActionExcluded = staged[i].isActionExcluded;
        }
        m_hasDeadProviders = std::any_of(m_providers.cbegin(), m_providers.cend(), [](const ProviderEntry& entry) {
            return entry.provider == nullptr;
        });
        if (filterCleared) {
            m_providerFilter.clear();
        }
        m_rows = std::move(rows);
        const bool countDidChange = (oldCount != static_cast<int>(m_rows.size()));
        endResetModel();
        if (!selfGuard) {
            return;
        }
        m_inReset = false;

        if (countDidChange) {
            Q_EMIT countChanged();
        }
        if (!selfGuard) {
            return;
        }
        if (providersDidChange) {
            Q_EMIT providersChanged();
        }
        if (!selfGuard) {
            return;
        }
        if (filterCleared) {
            Q_EMIT providerFilterChanged();
        }
        if (!selfGuard) {
            return;
        }

        if (!m_pendingRebuild) {
            break;
        }
        force = m_pendingForce;
        forceProvidersChanged = m_pendingProvidersChanged;
        m_pendingRebuild = false;
        m_pendingForce = false;
        m_pendingProvidersChanged = false;
    }
}

int LauncherModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant LauncherModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return {};
    }
    const Row& row = m_rows.at(index.row());
    if (row.providerIndex >= m_providers.size()) {
        return {};
    }
    const ProviderEntry& provider = m_providers[row.providerIndex];
    switch (role) {
    case TitleRole:
        return row.result.title;
    case SubtitleRole:
        return row.result.subtitle;
    case IconNameRole:
        return row.result.iconName.isEmpty() ? provider.iconName : row.result.iconName;
    case ProviderIdRole:
        return provider.id;
    case ProviderNameRole:
        return provider.displayName;
    case ProviderIconRole:
        return provider.iconName;
    case ResultIdRole:
        return row.result.id;
    case PrimaryActionLabelRole:
        return row.result.primaryActionLabel;
    case AlternateActionLabelRole:
        return row.result.alternateActionLabel;
    case HasAlternateActionRole:
        return row.result.hasAlternateAction();
    case ScoreRole:
        return row.result.score;
    default:
        return {};
    }
}

QHash<int, QByteArray> LauncherModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles{
        {TitleRole, QByteArrayLiteral("title")},
        {SubtitleRole, QByteArrayLiteral("subtitle")},
        {IconNameRole, QByteArrayLiteral("iconName")},
        {ProviderIdRole, QByteArrayLiteral("providerId")},
        {ProviderNameRole, QByteArrayLiteral("providerName")},
        {ProviderIconRole, QByteArrayLiteral("providerIcon")},
        {ResultIdRole, QByteArrayLiteral("resultId")},
        {PrimaryActionLabelRole, QByteArrayLiteral("primaryActionLabel")},
        {AlternateActionLabelRole, QByteArrayLiteral("alternateActionLabel")},
        {HasAlternateActionRole, QByteArrayLiteral("hasAlternateAction")},
        {ScoreRole, QByteArrayLiteral("score")},
    };
    return kRoles;
}

bool LauncherModel::activate(int row, bool alternate)
{
    // Copy out before calling. A provider's activate can drive its source
    // model synchronously, which re-enters rebuild() and replaces m_rows while
    // this call is still on the stack.
    if (row < 0 || row >= m_rows.size()) {
        qCDebug(lcLauncherModel) << "activate: row" << row << "out of range (" << m_rows.size() << "rows )";
        return false;
    }
    const Row& entry = m_rows.at(row);
    if (entry.providerIndex >= m_providers.size()) {
        return false;
    }
    const QPointer<ILauncherProvider> provider(m_providers[entry.providerIndex].provider);
    const QString resultId = entry.result.id;
    const bool hasAlternate = entry.result.hasAlternateAction();
    if (!provider) {
        return false;
    }
    if (alternate && !hasAlternate) {
        qCDebug(lcLauncherModel) << "activate: row" << row << "offers no alternate action";
        return false;
    }
    return provider->activate(
        resultId, alternate ? ILauncherProvider::Activation::Alternate : ILauncherProvider::Activation::Primary);
}

bool LauncherModel::alternateIsRepeatable(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return false;
    }
    return m_rows.at(row).result.alternateIsRepeatable;
}

} // namespace PhosphorShellLauncher
