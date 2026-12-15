// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "pipewireconnection_p.h"

#include <PhosphorServicePipeWire/PwNode.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

#include <spa/param/audio/raw.h>
#include <spa/param/props.h>
#include <spa/pod/iter.h>
#include <spa/pod/parser.h>

#include <algorithm>
#include <cstring>
#include <memory_resource>
#include <mutex>

Q_LOGGING_CATEGORY(lcPipeWire, "phosphor.service.pipewire.connection")

// ── Cross-thread invariants ────────────────────────────────────────────────
//
// Every loop-thread callback that bounces state back to the GUI thread
// does so via QMetaObject::invokeMethod(d->q, [d, ...], QueuedConnection).
// The captured `d` (or `this` from a Private member) must outlive the
// queued lambda. The PipeWireConnection destructor guarantees that by:
//
//   1. Posting pw_main_loop_quit and waiting up to 5s for the loop
//      thread to exit. That gives the worker time to run its final
//      doDisconnect, which itself queues one last GUI lambda.
//   2. Calling QCoreApplication::sendPostedEvents(this, 0) to drain
//      every queued lambda already in the GUI event queue while
//      Private is still alive.
//   3. Calling QCoreApplication::removePostedEvents(this) to discard
//      anything still pending after the drain.
//
// So `d` is live for the duration of every lambda that ever gets a
// chance to run. The lambda-site comments below previously repeated
// this invariant at every callback; they now reference this block.

// Subclassing note: the destructor's drain runs AFTER the subclass
// destructors have replaced the vtable with the base PipeWireConnection
// one. A subclass that connects its OWN slots to nodeAdded /
// nodeRemoved / error and relies on subclass-side state in those slots
// will not see the final drain — by that point the subclass is gone.
// Observers should be external QObjects connected with
// Qt::QueuedConnection, not subclass methods. See LoopThread::run and
// the doDisconnect path it triggers.

namespace PhosphorServicePipeWire {

namespace detail {

namespace {
std::once_flag g_pwInitOnce;
} // namespace

void ensurePipeWireInit()
{
    std::call_once(g_pwInitOnce, [] {
        pw_init(nullptr, nullptr);
        // PwNode* needs to be registered with Qt's metatype system so
        // QSignalSpy and queued connections can carry it. The
        // registration is idempotent but takes a global mutex; pin it
        // to one-time-init alongside pw_init. Let Qt derive the name
        // from the type so an eventual rebrand of the namespace does
        // not require touching this string.
        qRegisterMetaType<PwNode*>();
    });
}

QHash<QString, QString> propsFromDict(const struct spa_dict* dict)
{
    QHash<QString, QString> out;
    if (!dict)
        return out;
    const struct spa_dict_item* item = nullptr;
    spa_dict_for_each(item, dict)
    {
        if (!item || !item->key)
            continue;
        // Duplicate keys in a spa_dict are legal; QHash::insert keeps
        // the last value seen, which matches PipeWire's own
        // last-property-wins reading of a dict. A null value maps to an
        // empty string so a present-but-valueless key is distinguishable
        // from an absent one only by membership, not by value.
        out.insert(QString::fromUtf8(item->key), item->value ? QString::fromUtf8(item->value) : QString());
    }
    return out;
}

} // namespace detail

// LoopThread::run lives in pipewireconnection_lifecycle.cpp alongside
// the rest of the connect/disconnect state machine it drives. See the
// file-top doc block in pipewireconnection_lifecycle.cpp for the full
// inventory of definitions extracted into that TU.

const pw_core_events PipeWireConnection::Private::kCoreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .info = &PipeWireConnection::Private::onCoreInfo,
    .done = &PipeWireConnection::Private::onCoreDone,
    .ping = nullptr,
    .error = &PipeWireConnection::Private::onCoreError,
    .remove_id = nullptr,
    .bound_id = nullptr,
    .add_mem = nullptr,
    .remove_mem = nullptr,
    .bound_props = nullptr,
};

// kRegistryEvents lives in pipewireconnection_registry.cpp alongside the
// onRegistry* handlers it points at.

const pw_node_events PipeWireConnection::Private::kNodeEvents = {
    .version = PW_VERSION_NODE_EVENTS,
    .info = &PipeWireConnection::Private::onNodeInfo,
    .param = &PipeWireConnection::Private::onNodeParam,
};

const pw_metadata_events PipeWireConnection::Private::kDefaultMetadataEvents = {
    .version = PW_VERSION_METADATA_EVENTS,
    .property = &PipeWireConnection::Private::onDefaultMetadataProperty,
};

void PipeWireConnection::Private::onCoreInfo(void* data, const struct pw_core_info* info)
{
    auto* d = static_cast<Private*>(data);
    qCDebug(lcPipeWire) << "pw_core info: name" << (info && info->name ? info->name : "(null)") << "version"
                        << (info ? info->version : "(null)");
    // Daemon answered; flip daemonAvailable BEFORE the done event so a
    // fast-failing test can distinguish "no daemon" from "daemon
    // present, handshake mid-flight". Pre-flip the atomic synchronously
    // on the loop thread (loop-thread truth) so isDaemonAvailable()
    // reports the correct value the moment the next caller looks; the
    // queued GUI lambda then only does the shadow-dedup + NOTIFY emit,
    // never touching the atomic. Lifetime: see top-of-file
    // "Cross-thread invariants" block.
    d->daemonAvailable.store(true, std::memory_order_release);
    QMetaObject::invokeMethod(
        d->q,
        [d]() {
            d->setDaemonAvailable(true);
        },
        Qt::QueuedConnection);
}

void PipeWireConnection::Private::onCoreDone(void* data, uint32_t id, int seq)
{
    auto* d = static_cast<Private*>(data);
    // Reject the sentinel explicitly: when no sync is in flight,
    // pendingSyncSeq holds kNoPendingSync. PipeWire never emits a
    // negative seq, so this check is belt-and-braces — the equality
    // test already fails for any real seq because kNoPendingSync is
    // out of band — but stating it up front documents the invariant.
    if (id != PW_ID_CORE || d->pendingSyncSeq == kNoPendingSync || seq != d->pendingSyncSeq)
        return;
    qCDebug(lcPipeWire) << "pw_core done seq" << seq << "handshake complete";
    // Sync request satisfied. Clear the sentinel so a stray daemon-side
    // done event with the same seq cannot re-trigger this branch (e.g.
    // after a reconnect that re-uses seq=0 from a fresh pw_core_sync).
    d->pendingSyncSeq = kNoPendingSync;
    // Symmetric with onCoreError: synchronously flip `connected` on the
    // loop thread BEFORE queueing the GUI-side setConnected lambda.
    // doConnect's wedge-recovery check (`if (core && !connected.load())
    // doDisconnect()`) runs on the loop thread; without this store, a
    // re-issued connectToDaemon() landing between the queue-and-drain
    // window would see connected == false and tear down a freshly-
    // completed handshake. setConnected does a shadow-compare early
    // return (the GUI-thread `lastEmittedConnected` shadow, NOT the
    // atomic) so the queued mutation emits connectedChanged exactly
    // once even if a later loop-thread path pre-flips the atomic
    // before the GUI drains. Lifetime: see top-of-file "Cross-thread
    // invariants" block.
    d->connected.store(true, std::memory_order_release);
    QMetaObject::invokeMethod(
        d->q,
        [d]() {
            d->setConnected(true);
        },
        Qt::QueuedConnection);
}

void PipeWireConnection::Private::onCoreError(void* data, uint32_t id, int seq, int res, const char* message)
{
    Q_UNUSED(id);
    Q_UNUSED(seq);
    auto* d = static_cast<Private*>(data);
    const QString msg = QStringLiteral("PipeWire core error %1: %2")
                            .arg(res)
                            .arg(message ? QString::fromUtf8(message) : QStringLiteral("(no message)"));
    qCWarning(lcPipeWire) << msg;
    // See the Cross-thread invariants block at the top of this file;
    // same L1/L2 pattern as setConnected / setDaemonAvailable applies
    // to both atomics flipped below. We deliberately do NOT tear
    // core/context/registry down from this callback: the next
    // caller-initiated connectToDaemon() observes the wedged state
    // (connected == false && core != nullptr && wedged == true) and
    // runs doDisconnect first, so recovery is automatic and the
    // teardown stays on the loop thread without us having to post
    // another pw_loop_invoke.
    d->connected.store(false, std::memory_order_release);
    d->daemonAvailable.store(false, std::memory_order_release);
    // Clear pendingSyncSeq so a stale `done` event echoing the original
    // syncRc can't pass onCoreDone's sentinel check and re-flip
    // `connected` back to true. PipeWire's daemon-teardown sequence can
    // emit error + done back-to-back, and the done arrives on this same
    // loop thread, so writing the sentinel here (loop-thread truth) is
    // race-free with the equality check in onCoreDone. Also flag the
    // wedged state so doConnect's recovery teardown can distinguish
    // "core listener died with an error" from "mid-handshake, sync
    // not yet acked".
    d->pendingSyncSeq = kNoPendingSync;
    d->wedged = true;
    QMetaObject::invokeMethod(
        d->q,
        [d, msg]() {
            QPointer<PipeWireConnection> selfGuard(d->q);
            d->setConnected(false);
            if (!selfGuard) {
                return;
            }
            d->setDaemonAvailable(false);
            if (selfGuard) {
                Q_EMIT d->q->error(msg);
            }
        },
        Qt::QueuedConnection);
}

// onRegistryGlobal / bindDefaultMetadata / bindAudioNode /
// onRegistryGlobalRemove live in pipewireconnection_registry.cpp.

int PipeWireConnection::Private::onDefaultMetadataProperty(void* data, uint32_t subject, const char* key,
                                                           const char* type, const char* value)
{
    Q_UNUSED(type);
    auto* d = static_cast<Private*>(data);
    if (subject != PW_ID_CORE) {
        if (key && qstrcmp(key, "target.object") != 0)
            return 0;
        constexpr size_t limit = 4096;
        if (value && qstrnlen(value, limit) >= limit)
            return 0;
        const QString target = value ? QString::fromUtf8(value) : QString{};
        const bool present = key && value;
        QMetaObject::invokeMethod(
            d->q,
            [d, subject, target, present] {
                QPointer<PipeWireConnection> selfGuard(d->q);
                PwNodeHandle handle{};
                const PwNodeChangeMask changes = d->store.setPendingOrLiveTarget(subject, target, present, &handle);
                if (changes != PwNodeChangeNone && handle.isValid()) {
                    d->notifyNodeChanged(handle, changes);
                    if (!selfGuard) {
                        return;
                    }
                    if (PwNode* node = d->nodeObject(handle)) {
                        Q_EMIT node->infoChanged();
                    }
                }
            },
            Qt::QueuedConnection);
        return 0;
    }
    if (!key)
        return 0;
    const bool isSink = std::strcmp(key, "default.audio.sink") == 0;
    const bool isSource = !isSink && std::strcmp(key, "default.audio.source") == 0;
    if (!isSink && !isSource)
        return 0;
    QString nodeName;
    if (value) {
        constexpr qsizetype kMaxMetadataPayload = 64 * 1024;
        const qsizetype len = qstrnlen(value, kMaxMetadataPayload);
        if (len >= kMaxMetadataPayload) {
            qCWarning(lcPipeWire) << "default-metadata value exceeds" << kMaxMetadataPayload << "bytes (measured len"
                                  << len << "); rejecting key" << QString::fromUtf8(key);
            return 0;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(value, len));
        if (!doc.isObject()) {
            qCWarning(lcPipeWire) << "default-metadata value is not a JSON object for key" << QString::fromUtf8(key)
                                  << "; preserving cached value";
            return 0;
        }
        const QJsonValue nameVal = doc.object().value(QStringLiteral("name"));
        if (!nameVal.isString()) {
            qCWarning(lcPipeWire) << "default-metadata value missing string 'name' field for key"
                                  << QString::fromUtf8(key) << "; preserving cached value";
            return 0;
        }
        nodeName = nameVal.toString();
    }
    QMetaObject::invokeMethod(
        d->q,
        [d, isSink, nodeName]() {
            if (isSink)
                d->setDefaultSinkName(nodeName);
            else
                d->setDefaultSourceName(nodeName);
        },
        Qt::QueuedConnection);
    return 0;
}

void PipeWireConnection::Private::onNodeInfo(void* data, const struct pw_node_info* info)
{
    if (!info)
        return;
    auto* entry = static_cast<LoopNode*>(data);
    if (!entry || !entry->owner)
        return;
    auto* d = entry->owner;
    const quint32 id = entry->id;
    const bool running = info->state == PW_NODE_STATE_RUNNING;
    const bool hasProps = (info->change_mask & PW_NODE_CHANGE_MASK_PROPS) && info->props;
    const bool hasState = info->change_mask & PW_NODE_CHANGE_MASK_STATE;
    if (!hasProps && !hasState)
        return;
    QHash<QString, QString> props = hasProps ? detail::propsFromDict(info->props) : QHash<QString, QString>{};
    QMetaObject::invokeMethod(
        d->q,
        [d, id, props = std::move(props), hasProps, hasState, running]() mutable {
            QPointer<PipeWireConnection> selfGuard(d->q);
            if (hasProps)
                d->guiNodeInfo(id, std::move(props));
            if (hasState && selfGuard) {
                const PwNodeHandle handle = d->store.findByPwId(id);
                if (handle.isValid()) {
                    if (PwNode* node = d->nodeObject(handle)) {
                        node->applyRunning(running);
                    }
                }
            }
        },
        Qt::QueuedConnection);
}

void PipeWireConnection::Private::onNodeParam(void* data, int seq, uint32_t paramId, uint32_t index, uint32_t next,
                                              const struct spa_pod* param)
{
    Q_UNUSED(seq);
    Q_UNUSED(index);
    Q_UNUSED(next);
    if (!param || paramId != SPA_PARAM_Props)
        return;
    auto* entry = static_cast<LoopNode*>(data);
    if (!entry || !entry->owner)
        return;
    auto* d = entry->owner;
    const quint32 nodeId = entry->id;

    ParamUpdate update{};
    struct spa_pod_prop* prop = nullptr;
    SPA_POD_OBJECT_FOREACH(reinterpret_cast<const struct spa_pod_object*>(param), prop)
    {
        if (prop->key == SPA_PROP_channelVolumes) {
            float values[SPA_AUDIO_MAX_CHANNELS] = {};
            const uint32_t n = spa_pod_copy_array(&prop->value, SPA_TYPE_Float, values, SPA_AUDIO_MAX_CHANNELS);
            if (n > 0) {
                update.channelCount = static_cast<int>(n);
                update.overflowVolumes.clear();
                if (update.channelCount <= ParamUpdate::kInlineCap) {
                    for (uint32_t i = 0; i < n; ++i) {
                        update.inlineVolumes[i] = static_cast<qreal>(values[i]);
                    }
                } else {
                    update.overflowVolumes.reserve(update.channelCount);
                    for (uint32_t i = 0; i < n; ++i) {
                        update.overflowVolumes.append(static_cast<qreal>(values[i]));
                    }
                }
                update.haveVolumes = true;
            }
        } else if (prop->key == SPA_PROP_mute) {
            bool m = false;
            if (spa_pod_get_bool(&prop->value, &m) == 0) {
                update.muted = m;
                update.haveMute = true;
            }
        }
    }

    if (!update.haveVolumes && !update.haveMute) {
        return;
    }

    QMetaObject::invokeMethod(
        d->q,
        [d, nodeId, update = std::move(update)]() mutable {
            const PwNodeHandle handle = d->store.findByPwId(nodeId);
            if (!handle.isValid())
                return;
            const PwNodeHot* hot = d->store.hot(handle);
            const PwNodeCold* cold = d->store.cold(handle);
            if (!hot || !cold)
                return;

            const bool finalMuted = update.haveMute ? update.muted : hot->muted();
            bool volumesChanged = false;
            if (update.haveVolumes) {
                if (static_cast<int>(cold->volumes.size()) != update.channelCount) {
                    volumesChanged = true;
                } else if (update.channelCount <= ParamUpdate::kInlineCap) {
                    for (int i = 0; i < update.channelCount; ++i) {
                        if (cold->volumes.at(i) != update.inlineVolumes[static_cast<std::size_t>(i)]) {
                            volumesChanged = true;
                            break;
                        }
                    }
                } else {
                    volumesChanged = (cold->volumes != update.overflowVolumes);
                }
            }
            const int finalCount = update.haveVolumes ? update.channelCount : static_cast<int>(hot->channelCount);
            if (!volumesChanged && finalMuted == hot->muted() && static_cast<quint32>(finalCount) == hot->channelCount)
                return;

            QList<qreal> finalVolumes;
            if (!update.haveVolumes) {
                finalVolumes = cold->volumes;
            } else if (update.channelCount <= ParamUpdate::kInlineCap) {
                finalVolumes.reserve(update.channelCount);
                for (int i = 0; i < update.channelCount; ++i) {
                    finalVolumes.append(update.inlineVolumes[static_cast<std::size_t>(i)]);
                }
            } else {
                finalVolumes = std::move(update.overflowVolumes);
            }
            if (PwNode* node = d->nodeObject(handle)) {
                node->applyProps(finalCount, std::move(finalVolumes), finalMuted);
            }
        },
        Qt::QueuedConnection);
}

// doConnect, doDisconnect, dispatchConnect, dispatchDisconnect live in
// pipewireconnection_lifecycle.cpp.

void PipeWireConnection::Private::setConnected(bool value)
{
    // GUI-side observability only. The atomic is loop-thread truth and
    // is written synchronously by the loop-thread callers (onCoreDone,
    // onCoreError, doConnect failure paths, doDisconnect); this setter
    // must NOT touch it.
    //
    // Why: a stale L1=setConnected(true) draining AFTER an Error
    // pre-flipped the atomic to false would re-write the atomic to true
    // and wedge doConnect's recovery check (`if (core &&
    // !connected.load()) doDisconnect()`) into reading true and
    // skipping the teardown — a permanent wedge until the next manual
    // disconnect. Keeping the atomic out of this setter makes that
    // race structurally impossible: late drains only emit NOTIFY,
    // never mutate cross-thread state.
    //
    // Dedup uses the GUI-thread `lastEmittedConnected` shadow so each
    // observable transition emits connectedChanged exactly once, even
    // when L1/L2 lambdas straddle a pre-flipped atomic.
    if (lastEmittedConnected == value)
        return;
    lastEmittedConnected = value;
    Q_EMIT q->connectedChanged();
}

void PipeWireConnection::Private::setDaemonAvailable(bool value)
{
    // Same atomic-vs-emit split as setConnected: the atomic is owned
    // by loop-thread paths (onCoreInfo pre-flips to true; doDisconnect
    // and doConnect failure paths pre-flip to false). This setter
    // only does GUI-side shadow-dedup and emits the NOTIFY signal.
    if (lastEmittedDaemonAvailable == value)
        return;
    lastEmittedDaemonAvailable = value;
    Q_EMIT q->daemonAvailableChanged();
}

void PipeWireConnection::Private::setNodeObject(PwNodeHandle handle, PwNode* node)
{
    if (!handle.isValid()) {
        return;
    }
    if (handle.index >= nodeObjects.size()) {
        nodeObjects.resize(static_cast<std::size_t>(handle.index) + 1);
    }
    nodeObjects[handle.index] = NodeObjectSlot{handle.generation, node};
}

void PipeWireConnection::Private::clearNodeObject(PwNodeHandle handle)
{
    if (!handle.isValid() || handle.index >= nodeObjects.size()) {
        return;
    }
    NodeObjectSlot& slot = nodeObjects[handle.index];
    if (slot.generation == handle.generation) {
        slot.generation = 0;
        slot.node = nullptr;
    }
}

PwNode* PipeWireConnection::Private::nodeObject(PwNodeHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= nodeObjects.size()) {
        return nullptr;
    }
    const NodeObjectSlot& slot = nodeObjects[handle.index];
    return slot.generation == handle.generation ? slot.node : nullptr;
}

void PipeWireConnection::Private::notifyNodeAdded(PwNodeHandle handle, PwNode* node)
{
    if (observers.empty()) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    QPointer<PipeWireConnection> selfGuard(q);
    for (Detail::IPwNodeObserver* observer : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
            observer->onNodeAdded(handle, node);
        }
    }
}

void PipeWireConnection::Private::notifyNodeChanged(PwNodeHandle handle, PwNodeChangeMask changes)
{
    if (observers.empty() || changes == PwNodeChangeNone) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    QPointer<PipeWireConnection> selfGuard(q);
    for (Detail::IPwNodeObserver* observer : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
            observer->onNodeChanged(handle, changes);
        }
    }
}

void PipeWireConnection::Private::notifyNodeRemoved(const Detail::RemovingPwNodeEntry& entry)
{
    if (observers.empty()) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    QPointer<PipeWireConnection> selfGuard(q);
    for (Detail::IPwNodeObserver* observer : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
            observer->onNodeRemoved(entry);
        }
    }
}

void PipeWireConnection::Private::notifyNodesReset()
{
    if (observers.empty()) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    QPointer<PipeWireConnection> selfGuard(q);
    for (Detail::IPwNodeObserver* observer : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
            observer->onNodesReset();
        }
    }
}

void PipeWireConnection::Private::notifyDefaultNamesChanged()
{
    if (observers.empty()) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    QPointer<PipeWireConnection> selfGuard(q);
    for (Detail::IPwNodeObserver* observer : snapshot) {
        if (!selfGuard) {
            return;
        }
        if (std::find(observers.begin(), observers.end(), observer) != observers.end()) {
            observer->onDefaultNamesChanged();
        }
    }
}

void PipeWireConnection::Private::notifyConnectionDestroyed()
{
    if (observers.empty()) {
        return;
    }
    std::array<std::byte, 512> stackBuf;
    std::pmr::monotonic_buffer_resource pool(stackBuf.data(), stackBuf.size());
    std::pmr::vector<Detail::IPwNodeObserver*> snapshot(&pool);
    snapshot.assign(observers.begin(), observers.end());
    for (Detail::IPwNodeObserver* observer : snapshot) {
        const auto it = std::find(observers.begin(), observers.end(), observer);
        if (it == observers.end()) {
            continue;
        }
        observers.erase(it);
        observer->onConnectionDestroyed();
    }
    observers.clear();
}

void PipeWireConnection::Private::setDefaultSinkName(QString name)
{
    if (!store.setDefaultSinkName(std::move(name)))
        return;
    QPointer<PipeWireConnection> selfGuard(q);
    notifyDefaultNamesChanged();
    if (selfGuard) {
        Q_EMIT q->defaultSinkNameChanged();
    }
}

void PipeWireConnection::Private::setDefaultSourceName(QString name)
{
    if (!store.setDefaultSourceName(std::move(name)))
        return;
    QPointer<PipeWireConnection> selfGuard(q);
    notifyDefaultNamesChanged();
    if (selfGuard) {
        Q_EMIT q->defaultSourceNameChanged();
    }
}

void PipeWireConnection::Private::resetGuiSnapshot()
{
    QPointer<PipeWireConnection> selfGuard(q);
    setDefaultSinkName(QString());
    if (!selfGuard) {
        return;
    }
    setDefaultSourceName(QString());
    if (!selfGuard) {
        return;
    }
    setDaemonAvailable(false);
    if (!selfGuard) {
        return;
    }
    setConnected(false);
}

void PipeWireConnection::Private::guiNodeAdded(quint32 id, QString mediaClass, QHash<QString, QString> props)
{
    const PwNodeHandle handle = store.addNode(id, mediaClass);
    if (!handle.isValid())
        return;
    PwNode* node = Detail::NodeAccess::create(q, handle, id, mediaClass);
    setNodeObject(handle, node);
    QPointer<PipeWireConnection> selfGuard(q);
    QPointer<PwNode> nodeGuard(node);
    notifyNodeAdded(handle, node);
    if (!selfGuard || !nodeGuard || !store.contains(handle)) {
        return;
    }
    Q_EMIT q->nodeAdded(node);
    if (!selfGuard || !nodeGuard || !store.contains(handle)) {
        return;
    }
    node->applyInfo(std::move(props));
    if (!selfGuard || !nodeGuard || !store.contains(handle)) {
        return;
    }
    QString pendingTarget;
    if (store.takePendingTarget(id, pendingTarget)) {
        node->applyTarget(pendingTarget, true);
    }
}

void PipeWireConnection::Private::guiNodeInfo(quint32 id, QHash<QString, QString> props)
{
    const PwNodeHandle handle = store.findByPwId(id);
    if (!handle.isValid())
        return;
    if (PwNode* node = nodeObject(handle)) {
        node->applyInfo(std::move(props));
    }
}

void PipeWireConnection::Private::guiNodeRemoved(quint32 id)
{
    const PwNodeHandle handle = store.findByPwId(id);
    if (!handle.isValid()) {
        QString unused;
        (void)store.takePendingTarget(id, unused);
        return;
    }
    const PwNodeHot* hotPtr = store.hot(handle);
    const PwNodeCold* coldPtr = store.cold(handle);
    PwNode* node = nodeObject(handle);
    Detail::RemovingPwNodeEntry entry{};
    entry.handle = handle;
    if (hotPtr) {
        entry.hot = *hotPtr;
    }
    if (coldPtr) {
        entry.cold = *coldPtr;
    }
    entry.node = node;

    clearNodeObject(handle);
    store.removeNode(handle);
    if (node) {
        Detail::NodeAccess::detach(node, entry.hot, entry.cold);
    }

    QPointer<PipeWireConnection> selfGuard(q);
    QPointer<PwNode> nodeGuard(node);
    const Detail::RemovingPwNodeEntry* prevRemoving = removingNode;
    removingNode = &entry;
    notifyNodeRemoved(entry);
    if (selfGuard) {
        removingNode = prevRemoving;
        if (nodeGuard) {
            Q_EMIT q->nodeRemoved(node);
        }
    }
    if (nodeGuard) {
        nodeGuard->deleteLater();
    }
}

void PipeWireConnection::Private::guiNodesReset()
{
    if (store.isEmpty()) {
        store.clearNodes();
        return;
    }
    const auto handles = store.denseHandles();
    const auto hots = store.denseHot();
    const auto colds = store.denseCold();
    std::vector<QPointer<PwNode>> detachedNodes;
    detachedNodes.reserve(handles.size());
    for (std::size_t i = 0; i < handles.size(); ++i) {
        PwNode* node = nodeObject(handles[i]);
        clearNodeObject(handles[i]);
        if (node) {
            Detail::NodeAccess::detach(node, hots[i], colds[i]);
            detachedNodes.emplace_back(node);
        }
    }
    store.clearNodes();

    QPointer<PipeWireConnection> selfGuard(q);
    notifyNodesReset();
    for (const QPointer<PwNode>& nodeGuard : detachedNodes) {
        if (selfGuard && nodeGuard) {
            Q_EMIT q->nodeRemoved(nodeGuard.data());
        }
        if (nodeGuard) {
            nodeGuard->deleteLater();
        }
    }
}

namespace Detail {

void ConnectionAccess::addObserver(PipeWireConnection* connection, IPwNodeObserver* observer)
{
    if (!connection || !observer) {
        return;
    }
    auto& list = connection->d->observers;
    if (std::find(list.begin(), list.end(), observer) == list.end()) {
        list.push_back(observer);
    }
}

void ConnectionAccess::removeObserver(PipeWireConnection* connection, IPwNodeObserver* observer)
{
    if (!connection || !observer) {
        return;
    }
    auto& list = connection->d->observers;
    list.erase(std::remove(list.begin(), list.end(), observer), list.end());
}

PwNode* ConnectionAccess::nodeObject(const PipeWireConnection* connection, PwNodeHandle handle) noexcept
{
    return connection ? connection->d->nodeObject(handle) : nullptr;
}

const RemovingPwNodeEntry* ConnectionAccess::removingNode(const PipeWireConnection* connection) noexcept
{
    return connection ? connection->d->removingNode : nullptr;
}

PwNodeChangeMask ConnectionAccess::applyNodeInfo(PipeWireConnection* connection, PwNodeHandle handle,
                                                 QHash<QString, QString> props)
{
    if (!connection) {
        return PwNodeChangeNone;
    }
    return connection->d->store.updateInfo(handle, std::move(props));
}

PwNodeChangeMask ConnectionAccess::applyNodeProps(PipeWireConnection* connection, PwNodeHandle handle, int channelCount,
                                                  QList<qreal> volumes, bool muted)
{
    if (!connection) {
        return PwNodeChangeNone;
    }
    return connection->d->store.updateProps(handle, channelCount, std::move(volumes), muted);
}

PwNodeChangeMask ConnectionAccess::applyNodeRunning(PipeWireConnection* connection, PwNodeHandle handle, bool running)
{
    if (!connection) {
        return PwNodeChangeNone;
    }
    return connection->d->store.updateRunning(handle, running);
}

PwNodeChangeMask ConnectionAccess::applyNodeTarget(PipeWireConnection* connection, PwNodeHandle handle,
                                                   const QString& target, bool present)
{
    if (!connection) {
        return PwNodeChangeNone;
    }
    return connection->d->store.updateTarget(handle, target, present);
}

void ConnectionAccess::notifyNodeChanged(PipeWireConnection* connection, PwNodeHandle handle, PwNodeChangeMask changes)
{
    if (connection && changes != PwNodeChangeNone) {
        connection->d->notifyNodeChanged(handle, changes);
    }
}

} // namespace Detail

// The PipeWireConnection ctor/dtor live in
// pipewireconnection_lifecycle.cpp.

bool PipeWireConnection::isConnected() const
{
    // memory_order_acquire pairs with the release-stores on the loop
    // thread (onCoreInfo, onCoreDone, onCoreError, doConnect failure
    // paths, doDisconnect). The default seq_cst would also be
    // correct, but using acquire matches the rest of the loop-thread
    // synchronization pattern (see the `loop` atomic) and stays
    // consistent at compile-time review time.
    return d->connected.load(std::memory_order_acquire);
}

bool PipeWireConnection::isDaemonAvailable() const
{
    // Acquire for the same reason as isConnected — pair with the
    // release-stores on the loop thread.
    return d->daemonAvailable.load(std::memory_order_acquire);
}

QList<PwNode*> PipeWireConnection::nodes() const
{
    const auto handles = d->store.denseHandles();
    QList<PwNode*> result;
    result.reserve(static_cast<qsizetype>(handles.size()));
    for (const PwNodeHandle handle : handles) {
        if (PwNode* node = d->nodeObject(handle)) {
            result.append(node);
        }
    }
    return result;
}

const PipeWireStore& PipeWireConnection::store() const
{
    return d->store;
}

QString PipeWireConnection::defaultSinkName() const
{
    return d->store.defaultSinkName();
}

QString PipeWireConnection::defaultSourceName() const
{
    return d->store.defaultSourceName();
}

// connectToDaemon / disconnectFromDaemon live in
// pipewireconnection_lifecycle.cpp.

} // namespace PhosphorServicePipeWire
