// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PipeWireHost.h>

#include "pipewireinternal_p.h"

#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PipeWireStore.h>

#include <QPointer>

namespace PhosphorServicePipeWire {

class PipeWireHost::Private final : public Detail::IPwNodeObserver
{
public:
    explicit Private(PipeWireHost* owner)
        : q(owner)
    {
    }

    ~Private() override = default;

    PipeWireHost* q = nullptr;
    std::unique_ptr<PipeWireConnection> connection;
    QPointer<PwNode> defaultSink;
    QPointer<PwNode> defaultSource;

    void onNodeAdded(PwNodeHandle handle, PwNode* node) override
    {
        Q_UNUSED(node);
        const PwNodeHot* hot = connection ? connection->store().hot(handle) : nullptr;
        if (hot && isDefaultableEndpointClass(hot->mediaClass)) {
            q->resolveDefaults();
        }
    }

    void onNodeChanged(PwNodeHandle handle, PwNodeChangeMask changes) override
    {
        if ((changes & PwNodeChangeDefaultKey) == 0) {
            return;
        }
        const PwNodeHot* hot = connection ? connection->store().hot(handle) : nullptr;
        if (hot && isDefaultableEndpointClass(hot->mediaClass)) {
            q->resolveDefaults();
        }
    }

    void onNodeRemoved(const Detail::RemovingPwNodeEntry& entry) override
    {
        if (isDefaultableEndpointClass(entry.hot.mediaClass)) {
            q->resolveDefaults();
        }
    }

    void onNodesReset() override
    {
        q->resolveDefaults();
    }

    void onDefaultNamesChanged() override
    {
        q->resolveDefaults();
    }

    void onConnectionDestroyed() override
    {
    }
};

PipeWireHost::PipeWireHost(QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(this))
{
    d->connection = std::make_unique<PipeWireConnection>(nullptr);
    Detail::ConnectionAccess::addObserver(d->connection.get(), d.get());

    QObject::connect(d->connection.get(), &PipeWireConnection::connectedChanged, this, &PipeWireHost::connectedChanged);
    QObject::connect(d->connection.get(), &PipeWireConnection::daemonAvailableChanged, this,
                     &PipeWireHost::daemonAvailableChanged);
    QObject::connect(d->connection.get(), &PipeWireConnection::defaultSinkNameChanged, this,
                     &PipeWireHost::defaultSinkNameChanged);
    QObject::connect(d->connection.get(), &PipeWireConnection::defaultSourceNameChanged, this,
                     &PipeWireHost::defaultSourceNameChanged);
    QObject::connect(d->connection.get(), &PipeWireConnection::error, this, &PipeWireHost::error);
    QObject::connect(d->connection.get(), &PipeWireConnection::nodeAdded, this, &PipeWireHost::nodeAdded);
    QObject::connect(d->connection.get(), &PipeWireConnection::nodeRemoved, this, &PipeWireHost::nodeRemoved);
    d->connection->connectToDaemon();
}

PipeWireHost::~PipeWireHost()
{
    Detail::ConnectionAccess::removeObserver(d->connection.get(), d.get());
    d->connection->disconnect(this);
}

PipeWireConnection* PipeWireHost::connection() const
{
    return d->connection.get();
}

const PipeWireStore& PipeWireHost::store() const
{
    return d->connection->store();
}

bool PipeWireHost::isConnected() const
{
    return d->connection->isConnected();
}

bool PipeWireHost::isDaemonAvailable() const
{
    return d->connection->isDaemonAvailable();
}

QString PipeWireHost::defaultSinkName() const
{
    return d->connection->defaultSinkName();
}

QString PipeWireHost::defaultSourceName() const
{
    return d->connection->defaultSourceName();
}

PwNode* PipeWireHost::defaultSink() const
{
    return d->defaultSink.data();
}

PwNode* PipeWireHost::defaultSource() const
{
    return d->defaultSource.data();
}

void PipeWireHost::resolveDefaults()
{
    QPointer<PipeWireHost> selfGuard(this);
    PwNode* const sink =
        Detail::ConnectionAccess::nodeObject(d->connection.get(), d->connection->store().resolveDefaultSink());
    if (d->defaultSink.data() != sink) {
        d->defaultSink = sink;
        Q_EMIT defaultSinkChanged();
        if (!selfGuard) {
            return;
        }
    }

    PwNode* const source =
        Detail::ConnectionAccess::nodeObject(d->connection.get(), d->connection->store().resolveDefaultSource());
    if (d->defaultSource.data() != source) {
        d->defaultSource = source;
        Q_EMIT defaultSourceChanged();
    }
}

void PipeWireHost::reconnect()
{
    d->connection->disconnectFromDaemon();
    d->connection->connectToDaemon();
}

void PipeWireHost::connectToDaemon()
{
    d->connection->connectToDaemon();
}

void PipeWireHost::disconnectFromDaemon()
{
    d->connection->disconnectFromDaemon();
}

} // namespace PhosphorServicePipeWire
