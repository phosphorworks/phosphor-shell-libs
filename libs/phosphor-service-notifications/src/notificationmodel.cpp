// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNotifications/NotificationModel.h>

#include <QDateTime>
#include <QPointer>

#include <algorithm>

namespace PhosphorServiceNotifications {

NotificationModel::NotificationModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

NotificationModel::~NotificationModel()
{
    if (m_server)
        m_server->detachModel(this);
}

NotificationServer* NotificationModel::server() const
{
    return m_server;
}

void NotificationModel::setServer(NotificationServer* server)
{
    if (m_server == server)
        return;

    const int previousCount = static_cast<int>(m_rows.size());
    QPointer<NotificationServer> nextServer(server);
    // Detach before beginResetModel() so re-entrant mutations on the old server
    // inside modelAboutToBeReset() cannot emit nested row signals during reset.
    if (m_server)
        m_server->detachModel(this);
    beginResetModel();
    m_server = nextServer.data();
    m_store = m_server ? &m_server->store() : nullptr;
    m_rows.clear();
    if (m_server) {
        const auto& ordered = m_store->ordered();
        m_rows.reserve(ordered.size());
        for (const NotificationOrderEntry& entry : ordered)
            m_rows.push_back(entry.handle);
        m_server->attachModel(this);
    }
    endResetModel();
    Q_EMIT serverChanged();
    if (previousCount != static_cast<int>(m_rows.size()))
        Q_EMIT countChanged();
}

int NotificationModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_rows.size());
}

QVariant NotificationModel::data(const QModelIndex& index, int role) const
{
    if (!m_store || !index.isValid() || index.row() < 0 || static_cast<size_t>(index.row()) >= m_rows.size())
        return {};

    const NotificationHandle handle = m_rows[static_cast<size_t>(index.row())];
    const uint32_t dense = m_store->resolveReadableDense(handle);
    if (dense == NotificationHandle::kInvalidIndex)
        return {};

    switch (role) {
    case NotificationRole:
        return QVariant::fromValue<QObject*>(m_server->facadeForHandle(handle));
    case IdRole:
        return m_store->idAtDense(dense);
    case UrgencyRole:
        return static_cast<int>(m_store->urgencyAtDense(dense));
    case HasImageRole:
        return (m_store->flagsAtDense(dense) & FlagHasImage) != 0;
    case ResidentRole:
        return (m_store->flagsAtDense(dense) & FlagResident) != 0;
    case TransientRole:
        return (m_store->flagsAtDense(dense) & FlagTransient) != 0;
    case SuppressSoundRole:
        return (m_store->flagsAtDense(dense) & FlagSuppressSound) != 0;
    case ValueRole:
        return m_store->valueAtDense(dense);
    case ExpireTimeoutRole:
        return m_store->expireTimeoutAtDense(dense);
    case TimestampRole:
        return QDateTime::fromMSecsSinceEpoch(m_store->timestampMsAtDense(dense));
    default:
        break;
    }

    const NotificationCold& c = m_store->coldAtDense(dense);
    switch (role) {
    case AppNameRole:
        return c.appName;
    case AppIconRole:
        return c.appIcon;
    case SummaryRole:
        return c.summary;
    case BodyRole:
        return c.body;
    case ActionsRole:
        return c.actions;
    case CategoryRole:
        return c.category;
    case DesktopEntryRole:
        return c.desktopEntry;
    case ImageRole:
        return c.image;
    default:
        return {};
    }
}

QHash<int, QByteArray> NotificationModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {NotificationRole, "notification"},
        {IdRole, "id"},
        {AppNameRole, "appName"},
        {AppIconRole, "appIcon"},
        {SummaryRole, "summary"},
        {BodyRole, "body"},
        {ActionsRole, "actions"},
        {UrgencyRole, "urgency"},
        {CategoryRole, "category"},
        {DesktopEntryRole, "desktopEntry"},
        {ImageRole, "image"},
        {HasImageRole, "hasImage"},
        {ResidentRole, "resident"},
        {TransientRole, "transient"},
        {SuppressSoundRole, "suppressSound"},
        {ValueRole, "value"},
        {ExpireTimeoutRole, "expireTimeout"},
        {TimestampRole, "timestamp"},
    };
    return kRoles;
}

void NotificationModel::handleInserted(uint32_t id, NotificationHandle handle, uint32_t hintIndex)
{
    if (!m_store || !m_store->isAlive(handle))
        return;

    size_t insertPos = 0;
    const bool hintValid = hintIndex <= m_rows.size() && (hintIndex == 0 || m_store->id(m_rows[hintIndex - 1]) < id)
        && (hintIndex == m_rows.size() || id < m_store->id(m_rows[hintIndex]));

    if (hintValid) {
        insertPos = hintIndex;
    } else {
        if (std::find(m_rows.cbegin(), m_rows.cend(), handle) != m_rows.cend())
            return;
        const auto it = std::lower_bound(m_rows.cbegin(), m_rows.cend(), id,
                                         [this](NotificationHandle existing, uint32_t targetId) {
                                             return m_store->id(existing) < targetId;
                                         });
        insertPos = static_cast<size_t>(it - m_rows.cbegin());
    }

    const int row = static_cast<int>(insertPos);
    beginInsertRows({}, row, row);
    m_rows.insert(m_rows.begin() + row, handle);
    endInsertRows();
    Q_EMIT countChanged();
}

void NotificationModel::handleUpdated(NotificationHandle handle, uint32_t hintIndex)
{
    size_t pos = m_rows.size();
    if (hintIndex < m_rows.size() && m_rows[hintIndex] == handle) {
        pos = hintIndex;
    } else {
        const auto it = std::find(m_rows.cbegin(), m_rows.cend(), handle);
        if (it == m_rows.cend())
            return;
        pos = static_cast<size_t>(it - m_rows.cbegin());
    }

    const QModelIndex idx = index(static_cast<int>(pos));
    Q_EMIT dataChanged(idx, idx);
}

void NotificationModel::handleRemoved(NotificationHandle handle, uint32_t hintIndex)
{
    size_t pos = m_rows.size();
    if (hintIndex < m_rows.size() && m_rows[hintIndex] == handle) {
        pos = hintIndex;
    } else {
        const auto it = std::find(m_rows.cbegin(), m_rows.cend(), handle);
        if (it == m_rows.cend())
            return;
        pos = static_cast<size_t>(it - m_rows.cbegin());
    }

    const int row = static_cast<int>(pos);
    beginRemoveRows({}, row, row);
    m_rows.erase(m_rows.begin() + row);
    endRemoveRows();
    Q_EMIT countChanged();
}

void NotificationModel::handleServerDestroyed()
{
    const int prev = static_cast<int>(m_rows.size());
    beginResetModel();
    m_rows.clear();
    m_server = nullptr;
    m_store = nullptr;
    endResetModel();
    Q_EMIT serverChanged();
    if (prev != 0)
        Q_EMIT countChanged();
}

} // namespace PhosphorServiceNotifications
