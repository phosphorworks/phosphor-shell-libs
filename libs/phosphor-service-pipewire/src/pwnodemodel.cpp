// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PwNodeModel.h>

#include "pipewireinternal_p.h"

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireStore.h>
#include <PhosphorServicePipeWire/PwNode.h>

#include <QPointer>

#include <algorithm>
#include <array>
#include <memory_resource>
#include <vector>

namespace PhosphorServicePipeWire {

class PwNodeModel::Private final : public Detail::IPwNodeObserver
{
public:
    struct PendingChange
    {
        PwNodeHandle handle;
        PwNodeChangeMask mask = PwNodeChangeNone;
    };

    explicit Private(PwNodeModel* qq)
        : q(qq)
    {
    }

    ~Private() override
    {
        if (connection) {
            Detail::ConnectionAccess::removeObserver(connection.data(), this);
        }
    }

    PwNodeModel* q = nullptr;
    QPointer<PipeWireConnection> connection;
    QPointer<PipeWireConnection> handlesConnection;
    QStringList mediaClasses;
    PwMediaClassMask filterMask = kMediaClassNone;
    std::vector<QString> customClasses;

    std::vector<PwNodeHandle> handles;
    std::vector<int> slotToRow;

    QPointer<PwNode> publishedFirstNode;
    bool hasPublishedFirstNode = false;
    QPointer<PipeWireConnection> publishedConnection;
    bool hasPublishedConnection = false;
    QStringList publishedMediaClasses;

    bool inTransaction = false;
    bool hasPendingConnection = false;
    QPointer<PipeWireConnection> pendingConnection;
    bool pendingConnectionDestroyed = false;
    bool hasPendingMediaClasses = false;
    QStringList pendingMediaClasses;
    bool needsResync = false;
    uint64_t handlesEpoch = 0;
    std::vector<PendingChange> pendingChanges;

    void compileFilter()
    {
        filterMask = kMediaClassNone;
        customClasses.clear();
        for (const QString& cls : std::as_const(mediaClasses)) {
            const PwMediaClass tagged = mediaClassFromString(cls);
            if (tagged != PwMediaClass::Unknown) {
                filterMask |= mediaClassBit(tagged);
            } else if (std::find(customClasses.begin(), customClasses.end(), cls) == customClasses.end()) {
                customClasses.push_back(cls);
            }
        }
    }

    [[nodiscard]] bool matchesNode(const PwNodeHot& hot, const PwNodeCold& cold) const noexcept
    {
        if (hot.mediaClass != PwMediaClass::Unknown) {
            return (mediaClassBit(hot.mediaClass) & filterMask) != 0;
        }
        return !customClasses.empty()
            && std::find(customClasses.begin(), customClasses.end(), cold.mediaClassString) != customClasses.end();
    }

    [[nodiscard]] int rowForHandle(PwNodeHandle handle) const noexcept
    {
        if (!handle.isValid() || handle.index >= slotToRow.size()) {
            return -1;
        }
        const int row = slotToRow[handle.index];
        if (row < 0 || static_cast<std::size_t>(row) >= handles.size()) {
            return -1;
        }
        return handles[static_cast<std::size_t>(row)] == handle ? row : -1;
    }

    void setRowForHandle(PwNodeHandle handle, int row)
    {
        if (handle.index >= slotToRow.size()) {
            slotToRow.resize(static_cast<std::size_t>(handle.index) + 1, -1);
        }
        slotToRow[handle.index] = row;
    }

    void clearHandlesAndIndex()
    {
        for (const PwNodeHandle handle : handles) {
            if (handle.index < slotToRow.size()) {
                slotToRow[handle.index] = -1;
            }
        }
        handles.clear();
        handlesConnection = nullptr;
        pendingChanges.clear();
        ++handlesEpoch;
    }

    [[nodiscard]] PwNode* resolveNode(PwNodeHandle handle) const noexcept
    {
        PipeWireConnection* const source = handlesConnection.data();
        if (!source) {
            return nullptr;
        }
        if (PwNode* live = Detail::ConnectionAccess::nodeObject(source, handle)) {
            return live;
        }
        const Detail::RemovingPwNodeEntry* removing = Detail::ConnectionAccess::removingNode(source);
        if (removing && removing->handle == handle) {
            return removing->node;
        }
        return nullptr;
    }

    [[nodiscard]] bool resolveState(PwNodeHandle handle, const PwNodeHot*& outHot,
                                    const PwNodeCold*& outCold) const noexcept
    {
        PipeWireConnection* const source = handlesConnection.data();
        if (!source) {
            return false;
        }
        const PipeWireStore& store = source->store();
        outHot = store.hot(handle);
        outCold = store.cold(handle);
        if (outHot && outCold) {
            return true;
        }
        const Detail::RemovingPwNodeEntry* removing = Detail::ConnectionAccess::removingNode(source);
        if (removing && removing->handle == handle) {
            outHot = &removing->hot;
            outCold = &removing->cold;
            return true;
        }
        return false;
    }

    void refreshFirstNode()
    {
        PwNode* const current = handles.empty() ? nullptr : resolveNode(handles.front());
        const bool hasCurrent = current != nullptr;
        if (current == publishedFirstNode.data() && hasCurrent == hasPublishedFirstNode) {
            return;
        }
        publishedFirstNode = current;
        hasPublishedFirstNode = hasCurrent;
        Q_EMIT q->firstNodeChanged();
    }

    void emitConnectionChangedIfNeeded()
    {
        PipeWireConnection* const current = connection.data();
        const bool hasCurrent = current != nullptr;
        if (current == publishedConnection.data() && hasCurrent == hasPublishedConnection) {
            return;
        }
        publishedConnection = current;
        hasPublishedConnection = hasCurrent;
        Q_EMIT q->connectionChanged();
    }

    void emitMediaClassesChangedIfNeeded()
    {
        if (publishedMediaClasses == mediaClasses) {
            return;
        }
        publishedMediaClasses = mediaClasses;
        Q_EMIT q->mediaClassesChanged();
    }

    void queuePendingChange(PwNodeHandle handle, PwNodeChangeMask mask)
    {
        for (PendingChange& item : pendingChanges) {
            if (item.handle == handle) {
                item.mask |= mask;
                return;
            }
        }
        pendingChanges.push_back(PendingChange{handle, mask});
    }

    void drainPending()
    {
        QPointer<PwNodeModel> selfGuard(q);
        while (selfGuard && !inTransaction
               && (pendingConnectionDestroyed || hasPendingConnection || hasPendingMediaClasses || needsResync
                   || !pendingChanges.empty())) {
            if (pendingConnectionDestroyed) {
                pendingConnectionDestroyed = false;
                needsResync = false;
                const bool hadRows = !handles.empty();
                connection = nullptr;
                if (hadRows) {
                    inTransaction = true;
                    q->beginResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    clearHandlesAndIndex();
                    q->endResetModel();
                    if (!selfGuard) {
                        return;
                    }
                    inTransaction = false;
                    Q_EMIT q->countChanged();
                    if (!selfGuard) {
                        return;
                    }
                    refreshFirstNode();
                    if (!selfGuard) {
                        return;
                    }
                } else {
                    pendingChanges.clear();
                }
                emitConnectionChangedIfNeeded();
                continue;
            }
            if (hasPendingConnection) {
                hasPendingConnection = false;
                PipeWireConnection* target = pendingConnection.data();
                pendingConnection = nullptr;
                q->setConnection(target);
                continue;
            }
            if (hasPendingMediaClasses) {
                hasPendingMediaClasses = false;
                QStringList classes = std::move(pendingMediaClasses);
                pendingMediaClasses.clear();
                q->setMediaClasses(classes);
                continue;
            }
            if (needsResync) {
                rebuildFromConnection();
                continue;
            }
            if (!pendingChanges.empty()) {
                const uint64_t batchEpoch = handlesEpoch;
                PipeWireConnection* const batchConnection = handlesConnection.data();
                std::vector<PendingChange> batch;
                batch.swap(pendingChanges);
                for (const PendingChange& item : batch) {
                    if (!selfGuard || inTransaction || pendingConnectionDestroyed || hasPendingConnection
                        || hasPendingMediaClasses || needsResync || handlesEpoch != batchEpoch
                        || handlesConnection.data() != batchConnection) {
                        break;
                    }
                    onNodeChanged(item.handle, item.mask);
                }
            }
        }
    }

    void rebuildFromConnection()
    {
        QPointer<PwNodeModel> selfGuard(q);
        const int oldCount = static_cast<int>(handles.size());

        if (!handles.empty()) {
            inTransaction = true;
            q->beginRemoveRows(QModelIndex(), 0, static_cast<int>(handles.size()) - 1);
            if (!selfGuard) {
                return;
            }
            clearHandlesAndIndex();
            q->endRemoveRows();
            if (!selfGuard) {
                return;
            }
            inTransaction = false;
            if (hasPendingConnection || pendingConnectionDestroyed || hasPendingMediaClasses || needsResync) {
                if (static_cast<int>(handles.size()) != oldCount) {
                    Q_EMIT q->countChanged();
                    if (!selfGuard) {
                        return;
                    }
                }
                refreshFirstNode();
                if (!selfGuard) {
                    return;
                }
                drainPending();
                return;
            }
        }

        needsResync = false;
        pendingChanges.clear();
        if (connection) {
            std::array<std::byte, 512> stackBuf;
            std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
            std::pmr::vector<PwNodeHandle> matching(&pool);
            connection->store().queryByMediaClasses(filterMask, customClasses, matching);

            if (!matching.empty()) {
                inTransaction = true;
                q->beginInsertRows(QModelIndex(), 0, static_cast<int>(matching.size()) - 1);
                if (!selfGuard) {
                    return;
                }
                handles.assign(matching.begin(), matching.end());
                handlesConnection = connection;
                for (int i = 0; i < static_cast<int>(handles.size()); ++i) {
                    setRowForHandle(handles[static_cast<std::size_t>(i)], i);
                }
                q->endInsertRows();
                if (!selfGuard) {
                    return;
                }
                inTransaction = false;
            }
        }

        if (static_cast<int>(handles.size()) != oldCount) {
            Q_EMIT q->countChanged();
            if (!selfGuard) {
                return;
            }
        }
        refreshFirstNode();
        if (!selfGuard) {
            return;
        }
        drainPending();
    }

    void onNodeAdded(PwNodeHandle handle, PwNode* node) override
    {
        Q_UNUSED(node);
        if (!connection) {
            return;
        }
        if (inTransaction) {
            needsResync = true;
            return;
        }
        const PipeWireStore& store = connection->store();
        const PwNodeHot* hot = store.hot(handle);
        const PwNodeCold* cold = store.cold(handle);
        if (!hot || !cold || !matchesNode(*hot, *cold)) {
            return;
        }
        if (rowForHandle(handle) >= 0) {
            return;
        }
        QPointer<PwNodeModel> selfGuard(q);
        const int row = static_cast<int>(handles.size());
        inTransaction = true;
        q->beginInsertRows(QModelIndex(), row, row);
        if (!selfGuard) {
            return;
        }
        handles.push_back(handle);
        handlesConnection = connection;
        setRowForHandle(handle, row);
        q->endInsertRows();
        if (!selfGuard) {
            return;
        }
        inTransaction = false;
        Q_EMIT q->countChanged();
        if (!selfGuard) {
            return;
        }
        refreshFirstNode();
        if (!selfGuard) {
            return;
        }
        drainPending();
    }

    void onNodeChanged(PwNodeHandle handle, PwNodeChangeMask changes) override
    {
        const PwNodeChangeMask modelMask =
            static_cast<PwNodeChangeMask>(changes & (PwNodeChangeDisplay | PwNodeChangeProps));
        if (modelMask == PwNodeChangeNone) {
            return;
        }
        if (inTransaction) {
            queuePendingChange(handle, modelMask);
            return;
        }
        const int row = rowForHandle(handle);
        if (row < 0) {
            return;
        }
        const bool displayMoved = (modelMask & PwNodeChangeDisplay) != 0;
        const bool propsMoved = (modelMask & PwNodeChangeProps) != 0;
        const QModelIndex idx = q->index(row, 0);
        if (displayMoved && propsMoved) {
            static const QList<int> kBothRoles = {
                Qt::DisplayRole, NameRole, NickRole, DescriptionRole, ChannelCountRole, VolumesRole, MutedRole,
            };
            Q_EMIT q->dataChanged(idx, idx, kBothRoles);
        } else if (displayMoved) {
            static const QList<int> kInfoRoles = {Qt::DisplayRole, NameRole, NickRole, DescriptionRole};
            Q_EMIT q->dataChanged(idx, idx, kInfoRoles);
        } else {
            static const QList<int> kPropsRoles = {ChannelCountRole, VolumesRole, MutedRole};
            Q_EMIT q->dataChanged(idx, idx, kPropsRoles);
        }
    }

    void onNodeRemoved(const Detail::RemovingPwNodeEntry& entry) override
    {
        if (inTransaction) {
            needsResync = true;
            return;
        }
        const int row = rowForHandle(entry.handle);
        if (row < 0) {
            return;
        }
        QPointer<PwNodeModel> selfGuard(q);
        inTransaction = true;
        q->beginRemoveRows(QModelIndex(), row, row);
        if (!selfGuard) {
            return;
        }
        if (entry.handle.index < slotToRow.size()) {
            slotToRow[entry.handle.index] = -1;
        }
        handles.erase(handles.begin() + row);
        for (int i = row; i < static_cast<int>(handles.size()); ++i) {
            setRowForHandle(handles[static_cast<std::size_t>(i)], i);
        }
        if (handles.empty()) {
            handlesConnection = nullptr;
        }
        q->endRemoveRows();
        if (!selfGuard) {
            return;
        }
        inTransaction = false;
        Q_EMIT q->countChanged();
        if (!selfGuard) {
            return;
        }
        refreshFirstNode();
        if (!selfGuard) {
            return;
        }
        drainPending();
    }

    void onNodesReset() override
    {
        if (inTransaction) {
            needsResync = true;
            return;
        }
        if (handles.empty()) {
            pendingChanges.clear();
            return;
        }
        QPointer<PwNodeModel> selfGuard(q);
        inTransaction = true;
        q->beginResetModel();
        if (!selfGuard) {
            return;
        }
        clearHandlesAndIndex();
        q->endResetModel();
        if (!selfGuard) {
            return;
        }
        inTransaction = false;
        Q_EMIT q->countChanged();
        if (!selfGuard) {
            return;
        }
        refreshFirstNode();
        if (!selfGuard) {
            return;
        }
        drainPending();
    }

    void onDefaultNamesChanged() override
    {
    }

    void onConnectionDestroyed() override
    {
        if (inTransaction) {
            pendingConnectionDestroyed = true;
            return;
        }
        QPointer<PwNodeModel> selfGuard(q);
        const bool hadRows = !handles.empty();
        connection = nullptr;
        if (hadRows) {
            inTransaction = true;
            q->beginResetModel();
            if (!selfGuard) {
                return;
            }
            clearHandlesAndIndex();
            q->endResetModel();
            if (!selfGuard) {
                return;
            }
            inTransaction = false;
            Q_EMIT q->countChanged();
            if (!selfGuard) {
                return;
            }
            refreshFirstNode();
            if (!selfGuard) {
                return;
            }
        } else {
            pendingChanges.clear();
        }
        emitConnectionChangedIfNeeded();
        if (selfGuard) {
            drainPending();
        }
    }
};

PwNodeModel::PwNodeModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>(this))
{
}

PwNodeModel::~PwNodeModel() = default;

PipeWireConnection* PwNodeModel::connection() const
{
    return d->connection.data();
}

void PwNodeModel::setConnection(PipeWireConnection* connection)
{
    if (d->inTransaction) {
        d->hasPendingConnection = true;
        d->pendingConnection = connection;
        return;
    }
    if (d->connection.data() == connection) {
        return;
    }
    if (d->connection) {
        Detail::ConnectionAccess::removeObserver(d->connection.data(), d.get());
    }
    d->connection = connection;
    if (d->connection) {
        Detail::ConnectionAccess::addObserver(d->connection.data(), d.get());
    }
    QPointer<PwNodeModel> selfGuard(this);
    d->rebuildFromConnection();
    if (selfGuard) {
        d->emitConnectionChangedIfNeeded();
    }
}

QStringList PwNodeModel::mediaClasses() const
{
    return d->mediaClasses;
}

void PwNodeModel::setMediaClasses(const QStringList& classes)
{
    if (d->inTransaction) {
        d->hasPendingMediaClasses = true;
        d->pendingMediaClasses = classes;
        return;
    }
    if (d->mediaClasses == classes) {
        return;
    }
    d->mediaClasses = classes;
    d->compileFilter();
    QPointer<PwNodeModel> selfGuard(this);
    if (d->connection) {
        d->rebuildFromConnection();
    }
    if (selfGuard) {
        d->emitMediaClassesChangedIfNeeded();
    }
}

int PwNodeModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(d->handles.size());
}

PwNode* PwNodeModel::firstNode() const
{
    return d->handles.empty() ? nullptr : d->resolveNode(d->handles.front());
}

PwNode* PwNodeModel::nodeAt(int row) const
{
    if (row < 0 || static_cast<std::size_t>(row) >= d->handles.size()) {
        return nullptr;
    }
    return d->resolveNode(d->handles[static_cast<std::size_t>(row)]);
}

QVariant PwNodeModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.column() != 0 || index.row() < 0
        || static_cast<std::size_t>(index.row()) >= d->handles.size()) {
        return {};
    }
    const PwNodeHandle handle = d->handles[static_cast<std::size_t>(index.row())];
    if (role == NodeRole) {
        PwNode* node = d->resolveNode(handle);
        return node ? QVariant::fromValue(node) : QVariant{};
    }
    const PwNodeHot* hot = nullptr;
    const PwNodeCold* cold = nullptr;
    if (!d->resolveState(handle, hot, cold)) {
        return {};
    }
    switch (role) {
    case IdRole:
        return static_cast<quint32>(hot->pwId);
    case NameRole:
        return cold->name;
    case NickRole:
        return cold->nick;
    case DescriptionRole:
        return cold->description;
    case MediaClassRole:
        return cold->mediaClassString;
    case ChannelCountRole:
        return static_cast<quint32>(hot->channelCount);
    case VolumesRole:
        return QVariant::fromValue(cold->volumes);
    case MutedRole:
        return hot->muted();
    case Qt::DisplayRole:
        return cold->displayName;
    default:
        return {};
    }
}

QHash<int, QByteArray> PwNodeModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {NodeRole, QByteArrayLiteral("node")},
        {IdRole, QByteArrayLiteral("id")},
        {NameRole, QByteArrayLiteral("name")},
        {NickRole, QByteArrayLiteral("nick")},
        {DescriptionRole, QByteArrayLiteral("description")},
        {MediaClassRole, QByteArrayLiteral("mediaClass")},
        {ChannelCountRole, QByteArrayLiteral("channelCount")},
        {VolumesRole, QByteArrayLiteral("volumes")},
        {MutedRole, QByteArrayLiteral("muted")},
        {Qt::DisplayRole, QByteArrayLiteral("display")},
    };
    return kRoles;
}

PwSinkModel::PwSinkModel(QObject* parent)
    : PwNodeModel(parent)
{
    d->mediaClasses = {QStringLiteral("Audio/Sink")};
    d->publishedMediaClasses = d->mediaClasses;
    d->compileFilter();
}

PwSourceModel::PwSourceModel(QObject* parent)
    : PwNodeModel(parent)
{
    d->mediaClasses = {QStringLiteral("Audio/Source")};
    d->publishedMediaClasses = d->mediaClasses;
    d->compileFilter();
}

PwStreamModel::PwStreamModel(QObject* parent)
    : PwNodeModel(parent)
{
    d->mediaClasses = {QStringLiteral("Stream/Output/Audio"), QStringLiteral("Stream/Input/Audio")};
    d->publishedMediaClasses = d->mediaClasses;
    d->compileFilter();
}

} // namespace PhosphorServicePipeWire
