// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorPopout/PopoutController.h>

#include <PhosphorPopout/IPopoutTransport.h>

#include <QPointer>
#include <QString>
#include <QtGlobal>

#include <array>
#include <cstddef>
#include <memory_resource>

namespace PhosphorPopout {

struct PopoutController::Impl
{
    Impl(PopoutController* owner, IPopoutTransport* t)
        : self(owner)
        , transport(t)
    {
    }

    PopoutController* self;
    IPopoutTransport* transport;
    PopoutArbiter arbiter;

    // Re-entrancy guard. Set while the controller is mid-mutation of its own
    // tables so a misbehaving transport's synchronous dismissed callback
    // cannot corrupt in-flight teardown loops.
    bool inSelfTeardown = false;

    void removeQuiet(const QString& transportHandle)
    {
        const RemoveResult removed = arbiter.removeByTransportHandle(transportHandle);
        if (!removed.removed)
            return;

        QPointer<PopoutController> guard(self);
        // modalActiveChanged fires before popoutClosed to mirror the open()
        // transition order.
        if (removed.modalDeactivated)
            Q_EMIT self->modalActiveChanged();
        if (!guard)
            return;
        Q_EMIT self->popoutClosed(removed.popoutId, removed.transportHandle);
    }

    void removeByHandle(PopoutHandle handle, const QPointer<PopoutController>& guard)
    {
        const RemoveResult removed = arbiter.remove(handle);
        if (!removed.removed)
            return;

        // Drop from arbiter BEFORE telling the transport so any queued
        // dismissed callback for this handle finds no entry and no-ops.
        transport->closeSurface(removed.transportHandle);
        if (!guard)
            return;
        if (removed.modalDeactivated)
            Q_EMIT self->modalActiveChanged();
        if (!guard)
            return;
        Q_EMIT self->popoutClosed(removed.popoutId, removed.transportHandle);
    }

    void removeByTransportHandle(const QString& transportHandle, const QPointer<PopoutController>& guard)
    {
        const PopoutHandle handle = arbiter.findByTransportHandle(transportHandle);
        if (handle.isValid())
            removeByHandle(handle, guard);
    }

    void closeAllCooperatives(const QPointer<PopoutController>& guard)
    {
        alignas(PopoutHandle) std::array<std::byte, 1024> stackBuf;
        std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
        std::pmr::vector<PopoutHandle> victims(&arena);
        arbiter.collectCooperatives(victims);

        for (const PopoutHandle handle : victims) {
            if (!guard)
                return;
            removeByHandle(handle, guard);
        }
    }
};

namespace {

// Save-and-restore RAII guard for Impl::inSelfTeardown that remains safe even
// if a synchronous signal listener destroys PopoutController while active.
class ScopedTeardownGuard
{
public:
    ScopedTeardownGuard(PopoutController* owner, bool& flag)
        : m_owner(owner)
        , m_flag(&flag)
        , m_prev(flag)
    {
        *m_flag = true;
    }
    ~ScopedTeardownGuard()
    {
        if (m_owner)
            *m_flag = m_prev;
    }

    ScopedTeardownGuard(const ScopedTeardownGuard&) = delete;
    ScopedTeardownGuard& operator=(const ScopedTeardownGuard&) = delete;

private:
    QPointer<PopoutController> m_owner;
    bool* m_flag;
    bool m_prev;
};

} // namespace

PopoutController::PopoutController(IPopoutTransport* transport, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Impl>(this, transport))
{
    // qFatal in BOTH debug and release. The constructor's documented
    // precondition is a non-null transport.
    if (transport == nullptr) {
        qFatal("PopoutController: transport must not be null");
    }

    transport->setSurfaceDismissedCallback([this](const QString& handle) {
        if (d->inSelfTeardown)
            return;
        d->removeQuiet(handle);
    });
}

PopoutController::~PopoutController()
{
    // Detach the dismissed callback BEFORE d is destroyed so a longer-lived
    // transport cannot invoke a stale lambda.
    d->transport->setSurfaceDismissedCallback({});
}

QString PopoutController::open(const PopoutRequest& request)
{
    constexpr int kMaxArbitrationPasses = 64;
    QPointer<PopoutController> guard(this);
    bool settled = false;
    for (int pass = 0; pass < kMaxArbitrationPasses; ++pass) {
        const OpenPlan plan = d->arbiter.evaluateOpen(request.popoutId, request.scope, request.exclusive);
        if (plan.decision != OpenDecision::Allow)
            return {};
        if (!plan.sweepAllCooperatives && !plan.scopeVictim.isValid()) {
            settled = true;
            break;
        }

        ScopedTeardownGuard teardown(this, d->inSelfTeardown);
        if (plan.sweepAllCooperatives)
            d->closeAllCooperatives(guard);
        else
            d->removeByHandle(plan.scopeVictim, guard);
        if (!guard)
            return {};
    }
    if (!settled)
        return {};

    const QString handle = d->transport->openSurface(request);
    if (!guard || handle.isEmpty())
        return {};

    const InsertResult inserted = d->arbiter.insert(handle, request.popoutId, request.scope, request.exclusive);
    if (inserted.modalActivated || inserted.modalDeactivated) {
        Q_EMIT modalActiveChanged();
        if (!guard)
            return handle;
    }
    Q_EMIT popoutOpened(request.popoutId, handle);
    return handle;
}

void PopoutController::close(const QString& handle)
{
    if (handle.isEmpty())
        return;
    QPointer<PopoutController> guard(this);
    d->removeByTransportHandle(handle, guard);
}

QString PopoutController::toggle(const PopoutRequest& request)
{
    if (request.popoutId.isEmpty())
        return open(request);
    const QString existing = d->arbiter.transportHandleForId(request.popoutId);
    if (!existing.isEmpty()) {
        close(existing);
        return {};
    }
    return open(request);
}

bool PopoutController::isOpen(const QString& popoutId) const
{
    return d->arbiter.isOpen(popoutId);
}

void PopoutController::closeAll()
{
    QPointer<PopoutController> guard(this);
    ScopedTeardownGuard teardown(this, d->inSelfTeardown);

    alignas(PopoutHandle) std::array<std::byte, 1024> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<PopoutHandle> victims(&arena);
    d->arbiter.collectAll(victims);

    for (const PopoutHandle handle : victims) {
        if (!guard)
            return;
        d->removeByHandle(handle, guard);
    }
}

QString PopoutController::handleFor(const QString& popoutId) const
{
    return d->arbiter.transportHandleForId(popoutId);
}

bool PopoutController::isModalActive() const
{
    return d->arbiter.isModalActive();
}

const PopoutArbiter& PopoutController::arbiter() const noexcept
{
    return d->arbiter;
}

} // namespace PhosphorPopout
