// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PwNode.h>

#include "pipewireinternal_p.h"

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireStore.h>

#include <QPointer>

#include <cmath>
#include <optional>
#include <utility>

namespace PhosphorServicePipeWire {

class PwNode::Private
{
public:
    struct DetachedSnapshot
    {
        PwNodeHot hot;
        PwNodeCold cold;
    };

    QPointer<PipeWireConnection> connection;
    PwNodeHandle handle;
    quint32 id = 0;
    QString mediaClass;
    std::optional<DetachedSnapshot> detached;

    [[nodiscard]] const PwNodeHot* liveHot() const noexcept
    {
        if (detached.has_value()) {
            return &detached->hot;
        }
        return connection ? connection->store().hot(handle) : nullptr;
    }

    [[nodiscard]] const PwNodeCold* liveCold() const noexcept
    {
        if (detached.has_value()) {
            return &detached->cold;
        }
        return connection ? connection->store().cold(handle) : nullptr;
    }

    void ensureDetached()
    {
        if (detached.has_value()) {
            return;
        }
        DetachedSnapshot snap{};
        snap.hot.pwId = id;
        snap.hot.mediaClass = mediaClassFromString(mediaClass);
        snap.hot.flags = PwNodeFlagCanMove;
        snap.cold.mediaClassString = mediaClass;
        detached = std::move(snap);
    }
};

PwNode::PwNode(quint32 id, QString mediaClass, PipeWireConnection* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    Q_ASSERT(parent);
    d->connection = parent;
    d->id = id;
    d->mediaClass = std::move(mediaClass);
}

PwNode::~PwNode() = default;

namespace Detail {

PwNode* NodeAccess::create(PipeWireConnection* connection, PwNodeHandle handle, quint32 id, const QString& mediaClass)
{
    auto* node = new PwNode(id, mediaClass, connection);
    node->d->handle = handle;
    return node;
}

void NodeAccess::detach(PwNode* node, PwNodeHot hot, PwNodeCold cold)
{
    if (!node) {
        return;
    }
    node->d->handle = {};
    node->d->detached = PwNode::Private::DetachedSnapshot{hot, std::move(cold)};
}

PwNodeHandle NodeAccess::handle(const PwNode* node) noexcept
{
    return node ? node->d->handle : PwNodeHandle{};
}

} // namespace Detail

PipeWireConnection* PwNode::connection() const
{
    return qobject_cast<PipeWireConnection*>(parent());
}

quint32 PwNode::id() const
{
    return d->id;
}

QString PwNode::name() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->name : QString();
}

QString PwNode::nick() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->nick : QString();
}

QString PwNode::description() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->description : QString();
}

bool PwNode::running() const
{
    const PwNodeHot* hot = d->liveHot();
    return hot ? hot->running() : false;
}

QString PwNode::mediaName() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->mediaName : QString();
}

void PwNode::applyRunning(bool running)
{
    if (d->connection && d->handle.isValid() && !d->detached.has_value()) {
        const PwNodeChangeMask changes = Detail::ConnectionAccess::applyNodeRunning(d->connection, d->handle, running);
        if (changes == PwNodeChangeNone) {
            return;
        }
        QPointer<PwNode> selfGuard(this);
        Detail::ConnectionAccess::notifyNodeChanged(d->connection, d->handle, changes);
        if (selfGuard) {
            Q_EMIT infoChanged();
        }
        return;
    }
    d->ensureDetached();
    if (Detail::applyHotColdRunning(d->detached->hot, running) != PwNodeChangeNone) {
        Q_EMIT infoChanged();
    }
}

QString PwNode::applicationName() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->applicationName : QString();
}

QString PwNode::iconName() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->iconName : QString();
}

QString PwNode::serial() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->serial : QString();
}

QString PwNode::targetName() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->effectiveTarget : QString();
}

bool PwNode::canMove() const
{
    const PwNodeHot* hot = d->liveHot();
    return hot ? hot->canMove() : true;
}

void PwNode::applyTarget(const QString& target, bool present)
{
    if (d->connection && d->handle.isValid() && !d->detached.has_value()) {
        const PwNodeChangeMask changes =
            Detail::ConnectionAccess::applyNodeTarget(d->connection, d->handle, target, present);
        if (changes == PwNodeChangeNone) {
            return;
        }
        QPointer<PwNode> selfGuard(this);
        Detail::ConnectionAccess::notifyNodeChanged(d->connection, d->handle, changes);
        if (selfGuard) {
            Q_EMIT infoChanged();
        }
        return;
    }
    d->ensureDetached();
    if (Detail::applyHotColdTarget(d->detached->hot, d->detached->cold, target, present) != PwNodeChangeNone) {
        Q_EMIT infoChanged();
    }
}

QString PwNode::mediaClass() const
{
    return d->mediaClass;
}

quint32 PwNode::channelCount() const
{
    const PwNodeHot* hot = d->liveHot();
    return hot ? hot->channelCount : 0u;
}

QList<qreal> PwNode::volumes() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->volumes : QList<qreal>{};
}

qreal PwNode::volumeLevel() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? std::cbrt(Detail::loudestChannel(cold->volumes)) : 0.0;
}

bool PwNode::muted() const
{
    const PwNodeHot* hot = d->liveHot();
    return hot ? hot->muted() : false;
}

QHash<QString, QString> PwNode::properties() const
{
    const PwNodeCold* cold = d->liveCold();
    return cold ? cold->properties : QHash<QString, QString>{};
}

void PwNode::applyInfo(QHash<QString, QString> props)
{
    if (d->connection && d->handle.isValid() && !d->detached.has_value()) {
        const PwNodeChangeMask changes =
            Detail::ConnectionAccess::applyNodeInfo(d->connection, d->handle, std::move(props));
        if (changes == PwNodeChangeNone) {
            return;
        }
        QPointer<PwNode> selfGuard(this);
        Detail::ConnectionAccess::notifyNodeChanged(d->connection, d->handle, changes);
        if (selfGuard) {
            Q_EMIT infoChanged();
        }
        return;
    }
    d->ensureDetached();
    if (Detail::applyHotColdInfo(d->detached->hot, d->detached->cold, std::move(props)) != PwNodeChangeNone) {
        Q_EMIT infoChanged();
    }
}

void PwNode::setVolume(qreal value)
{
    auto* conn = connection();
    if (!conn) {
        return;
    }
    const quint32 count = channelCount() > 0 ? channelCount() : 1u;
    QList<qreal> values;
    values.reserve(static_cast<qsizetype>(count));
    for (quint32 i = 0; i < count; ++i) {
        values.append(value);
    }
    conn->writeVolumes(d->id, values);
}

void PwNode::setVolumeLevel(qreal level)
{
    const qreal bounded = std::isfinite(level) && level > 0.0 ? level : 0.0;
    const qreal amplitude = bounded * bounded * bounded;
    const PwNodeCold* cold = d->liveCold();
    const QList<qreal> balance = cold ? cold->balance : QList<qreal>();
    const qreal loudest = Detail::loudestChannel(balance);
    if (loudest <= 0.0 || balance.size() != static_cast<qsizetype>(channelCount())) {
        setVolume(amplitude);
        return;
    }
    QList<qreal> values;
    values.reserve(balance.size());
    for (const qreal channel : balance) {
        values.append(std::isfinite(channel) && channel > 0.0 ? channel / loudest * amplitude : 0.0);
    }
    setVolumes(values);
}

void PwNode::setVolumes(const QList<qreal>& values)
{
    auto* conn = connection();
    if (!conn) {
        return;
    }
    conn->writeVolumes(d->id, values);
}

void PwNode::setMuted(bool muted)
{
    auto* conn = connection();
    if (!conn) {
        return;
    }
    conn->writeMuted(d->id, muted);
}

void PwNode::applyProps(int channelCount, QList<qreal> volumes, bool muted)
{
    if (d->connection && d->handle.isValid() && !d->detached.has_value()) {
        const PwNodeChangeMask changes =
            Detail::ConnectionAccess::applyNodeProps(d->connection, d->handle, channelCount, std::move(volumes), muted);
        if (changes == PwNodeChangeNone) {
            return;
        }
        QPointer<PwNode> selfGuard(this);
        Detail::ConnectionAccess::notifyNodeChanged(d->connection, d->handle, changes);
        if (selfGuard) {
            Q_EMIT propsChanged();
        }
        return;
    }
    d->ensureDetached();
    if (Detail::applyHotColdProps(d->detached->hot, d->detached->cold, channelCount, std::move(volumes), muted)
        != PwNodeChangeNone) {
        Q_EMIT propsChanged();
    }
}

} // namespace PhosphorServicePipeWire
