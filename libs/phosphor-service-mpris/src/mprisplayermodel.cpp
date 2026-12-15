// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mprishost_p.h"

#include <QPointer>

#include <algorithm>

namespace PhosphorServiceMpris {

MprisPlayerModel::MprisPlayerModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

MprisPlayerModel::~MprisPlayerModel()
{
    if (m_host)
        m_host->d->removeModel(this);
}

MprisHost* MprisPlayerModel::host() const
{
    return m_host;
}

void MprisPlayerModel::setHost(MprisHost* host)
{
    if (m_host == host)
        return;

    const QPointer<MprisPlayerModel> selfGuard(this);
    const int previousCount = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    if (m_host)
        m_host->d->removeModel(this);
    m_host = host;
    m_handles.clear();
    if (m_host) {
        const auto& ordered = m_host->store().ordered();
        m_handles.assign(ordered.begin(), ordered.end());
        m_host->d->addModel(this);
    }
    endResetModel();
    if (!selfGuard)
        return;

    const int newCount = static_cast<int>(m_handles.size());
    Q_EMIT hostChanged();
    if (!selfGuard)
        return;
    if (previousCount != newCount)
        Q_EMIT countChanged();
}

int MprisPlayerModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_handles.size());
}

QVariant MprisPlayerModel::data(const QModelIndex& index, int role) const
{
    if (!m_host || !index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= m_handles.size())
        return {};

    const MprisPlayerHandle handle = m_handles[static_cast<std::size_t>(index.row())];
    const MprisStore& store = m_host->store();
    const uint32_t dense = store.resolveAliveDense(handle);
    if (dense != MprisPlayerHandle::kInvalidIndex) {
        switch (role) {
        case PlayerRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureFacade(handle));
        case IdentityRole:
            return store.coldAtDense(dense).identity;
        case PlaybackStateRole:
            return static_cast<int>(store.playbackStateAtDense(dense));
        case TrackTitleRole:
            return store.coldAtDense(dense).trackTitle;
        case TrackArtistRole:
            return store.coldAtDense(dense).trackArtist;
        case ArtUrlRole:
            return store.coldAtDense(dense).trackArtUrl;
        default:
            return {};
        }
    }

    // Serve the transient snapshot while rowsAboutToBeRemoved is active.
    if (auto* removing = m_host->d->findRemoving(handle)) {
        switch (role) {
        case PlayerRole:
            return QVariant::fromValue<QObject*>(m_host->d->ensureRemovingFacade(removing));
        case IdentityRole:
            return removing->cold.identity;
        case PlaybackStateRole:
            return static_cast<int>(removing->playbackState);
        case TrackTitleRole:
            return removing->cold.trackTitle;
        case TrackArtistRole:
            return removing->cold.trackArtist;
        case ArtUrlRole:
            return removing->cold.trackArtUrl;
        default:
            return {};
        }
    }

    return {};
}

QHash<int, QByteArray> MprisPlayerModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {PlayerRole, QByteArrayLiteral("player")},
        {IdentityRole, QByteArrayLiteral("identity")},
        {PlaybackStateRole, QByteArrayLiteral("playbackState")},
        {TrackTitleRole, QByteArrayLiteral("trackTitle")},
        {TrackArtistRole, QByteArrayLiteral("trackArtist")},
        {ArtUrlRole, QByteArrayLiteral("artUrl")},
    };
    return kRoles;
}

void MprisPlayerModel::onHandleAdded(MprisPlayerHandle handle)
{
    if (!handle.isValid())
        return;
    if (std::find(m_handles.cbegin(), m_handles.cend(), handle) != m_handles.cend())
        return;

    const QPointer<MprisPlayerModel> selfGuard(this);
    const int row = static_cast<int>(m_handles.size());
    beginInsertRows({}, row, row);
    if (!selfGuard)
        return;
    m_handles.push_back(handle);
    endInsertRows();
    if (!selfGuard)
        return;
    Q_EMIT countChanged();
}

void MprisPlayerModel::onHandleRemoved(MprisPlayerHandle handle, uint32_t rowHint)
{
    std::size_t row = m_handles.size();
    if (rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QPointer<MprisPlayerModel> selfGuard(this);
    const MprisHost* expectedHost = m_host;
    const int rowInt = static_cast<int>(row);
    beginRemoveRows({}, rowInt, rowInt);
    if (!selfGuard)
        return;
    // Re-check bounds and ownership in case a rowsAboutToBeRemoved slot mutated this model.
    if (m_host == expectedHost && row < m_handles.size() && m_handles[row] == handle) {
        m_handles.erase(m_handles.begin() + static_cast<std::ptrdiff_t>(row));
    } else if (m_host == expectedHost) {
        const auto it = std::find(m_handles.begin(), m_handles.end(), handle);
        if (it != m_handles.end())
            m_handles.erase(it);
    }
    endRemoveRows();
    if (!selfGuard)
        return;
    Q_EMIT countChanged();
}

void MprisPlayerModel::onHandleChanged(MprisPlayerHandle handle, uint32_t rowHint, MprisChangeFlags changes)
{
    const MprisChangeFlags modelChanges =
        changes & (MprisChangeIdentity | MprisChangePlaybackState | MprisChangeMetadata);
    if (modelChanges == MprisChangeNone)
        return;

    std::size_t row = m_handles.size();
    if (rowHint < m_handles.size() && m_handles[rowHint] == handle) {
        row = rowHint;
    } else {
        const auto it = std::find(m_handles.cbegin(), m_handles.cend(), handle);
        if (it == m_handles.cend())
            return;
        row = static_cast<std::size_t>(it - m_handles.cbegin());
    }

    const QModelIndex idx = index(static_cast<int>(row));
    if (modelChanges == MprisChangeIdentity) {
        static const QList<int> kIdentityRoles = {IdentityRole};
        Q_EMIT dataChanged(idx, idx, kIdentityRoles);
        return;
    }
    if (modelChanges == MprisChangePlaybackState) {
        static const QList<int> kPlaybackRoles = {PlaybackStateRole};
        Q_EMIT dataChanged(idx, idx, kPlaybackRoles);
        return;
    }
    if (modelChanges == MprisChangeMetadata) {
        static const QList<int> kMetadataRoles = {TrackTitleRole, TrackArtistRole, ArtUrlRole};
        Q_EMIT dataChanged(idx, idx, kMetadataRoles);
        return;
    }
    if (modelChanges == (MprisChangePlaybackState | MprisChangeMetadata)) {
        static const QList<int> kPlaybackAndMetadataRoles = {PlaybackStateRole, TrackTitleRole, TrackArtistRole,
                                                             ArtUrlRole};
        Q_EMIT dataChanged(idx, idx, kPlaybackAndMetadataRoles);
        return;
    }

    QList<int> roles;
    roles.reserve(5);
    if ((modelChanges & MprisChangeIdentity) != 0)
        roles.append(IdentityRole);
    if ((modelChanges & MprisChangePlaybackState) != 0)
        roles.append(PlaybackStateRole);
    if ((modelChanges & MprisChangeMetadata) != 0) {
        roles.append(TrackTitleRole);
        roles.append(TrackArtistRole);
        roles.append(ArtUrlRole);
    }
    Q_EMIT dataChanged(idx, idx, roles);
}

void MprisPlayerModel::onHostDestroyed()
{
    const QPointer<MprisPlayerModel> selfGuard(this);
    const int prev = static_cast<int>(m_handles.size());
    beginResetModel();
    if (!selfGuard)
        return;
    m_handles.clear();
    m_host = nullptr;
    endResetModel();
    if (!selfGuard)
        return;
    Q_EMIT hostChanged();
    if (!selfGuard)
        return;
    if (prev != 0)
        Q_EMIT countChanged();
}

} // namespace PhosphorServiceMpris
