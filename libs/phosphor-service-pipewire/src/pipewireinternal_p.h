// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireStore.h>
#include <PhosphorServicePipeWire/PwNode.h>

#include <QHash>
#include <QList>
#include <QString>

namespace PhosphorServicePipeWire {

namespace Detail {

/// Snapshot of a node being removed so models and signals can read its final state safely.
struct RemovingPwNodeEntry
{
    PwNodeHandle handle;
    PwNodeHot hot;
    PwNodeCold cold;
    PwNode* node = nullptr;
};

/// Internal GUI-thread observer interface for `PwNodeModel` and `PipeWireHost`.
class IPwNodeObserver
{
public:
    virtual ~IPwNodeObserver() = default;
    virtual void onNodeAdded(PwNodeHandle handle, PwNode* node) = 0;
    virtual void onNodeChanged(PwNodeHandle handle, PwNodeChangeMask changes) = 0;
    virtual void onNodeRemoved(const RemovingPwNodeEntry& entry) = 0;
    virtual void onNodesReset() = 0;
    virtual void onDefaultNamesChanged() = 0;
    virtual void onConnectionDestroyed() = 0;
};

/// Internal bridge to `PipeWireConnection::Private`.
struct ConnectionAccess
{
    static void addObserver(PipeWireConnection* connection, IPwNodeObserver* observer);
    static void removeObserver(PipeWireConnection* connection, IPwNodeObserver* observer);
    [[nodiscard]] static PwNode* nodeObject(const PipeWireConnection* connection, PwNodeHandle handle) noexcept;
    [[nodiscard]] static const RemovingPwNodeEntry* removingNode(const PipeWireConnection* connection) noexcept;

    [[nodiscard]] static PwNodeChangeMask applyNodeInfo(PipeWireConnection* connection, PwNodeHandle handle,
                                                        QHash<QString, QString> props);
    [[nodiscard]] static PwNodeChangeMask applyNodeProps(PipeWireConnection* connection, PwNodeHandle handle,
                                                         int channelCount, QList<qreal> volumes, bool muted);
    [[nodiscard]] static PwNodeChangeMask applyNodeRunning(PipeWireConnection* connection, PwNodeHandle handle,
                                                           bool running);
    [[nodiscard]] static PwNodeChangeMask applyNodeTarget(PipeWireConnection* connection, PwNodeHandle handle,
                                                          const QString& target, bool present);
    static void notifyNodeChanged(PipeWireConnection* connection, PwNodeHandle handle, PwNodeChangeMask changes);
};

/// Internal bridge to `PwNode::Private`.
struct NodeAccess
{
    static PwNode* create(PipeWireConnection* connection, PwNodeHandle handle, quint32 id, const QString& mediaClass);
    static void detach(PwNode* node, PwNodeHot hot, PwNodeCold cold);
    [[nodiscard]] static PwNodeHandle handle(const PwNode* node) noexcept;
};

/// The amplitude of the loudest channel, or 0.
[[nodiscard]] qreal loudestChannel(const QList<qreal>& volumes);

/// Shared in-place hot/cold record mutators used by `PipeWireStore` and detached `PwNode` snapshots.
[[nodiscard]] PwNodeChangeMask applyHotColdInfo(PwNodeHot& hotRecord, PwNodeCold& coldRecord,
                                                QHash<QString, QString> props);
[[nodiscard]] PwNodeChangeMask applyHotColdProps(PwNodeHot& hotRecord, PwNodeCold& coldRecord, int channelCount,
                                                 QList<qreal> volumes, bool muted);
[[nodiscard]] PwNodeChangeMask applyHotColdRunning(PwNodeHot& hotRecord, bool running) noexcept;
[[nodiscard]] PwNodeChangeMask applyHotColdTarget(PwNodeHot& hotRecord, PwNodeCold& coldRecord, const QString& target,
                                                  bool present);

} // namespace Detail

} // namespace PhosphorServicePipeWire
