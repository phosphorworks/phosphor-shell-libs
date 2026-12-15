// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNetwork/AccessPoint.h>

#include "networkinternal_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QPointer>

Q_LOGGING_CATEGORY(lcAccessPoint, "phosphor.service.network.accesspoint")

namespace {
constexpr auto kService = "org.freedesktop.NetworkManager";
constexpr auto kApIface = "org.freedesktop.NetworkManager.AccessPoint";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
} // namespace

namespace PhosphorServiceNetwork {

class AccessPoint::Private
{
public:
    AccessPoint* owner = nullptr;
    QDBusConnection bus = QDBusConnection::systemBus();

    // Model-backed mode: reads live state from model's NetworkStore.
    const NetworkStore* store = nullptr;
    QPointer<AccessPointModel> model;
    AccessPointHandle handle;

    // Standalone mode: owns a single-entry NetworkStore and D-Bus subscription.
    std::unique_ptr<NetworkStore> standaloneStore;

    // Detached snapshot fallback.
    AccessPointHot snapshotHot;
    AccessPointCold snapshotCold;

    [[nodiscard]] const AccessPointHot& currentHot() const noexcept
    {
        if (store && handle.isValid()) {
            if (const AccessPointHot* h = store->accessPointHot(handle)) {
                return *h;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const AccessPointHot* h = standaloneStore->accessPointHot(handle)) {
                return *h;
            }
        }
        return snapshotHot;
    }

    [[nodiscard]] const AccessPointCold& currentCold() const noexcept
    {
        if (store && handle.isValid()) {
            if (const AccessPointCold* c = store->accessPointCold(handle)) {
                return *c;
            }
        }
        if (standaloneStore && handle.isValid()) {
            if (const AccessPointCold* c = standaloneStore->accessPointCold(handle)) {
                return *c;
            }
        }
        return snapshotCold;
    }

    void emitChanges(AccessPointChangeMask mask)
    {
        if (!owner || !mask.any()) {
            return;
        }
        const QPointer<AccessPoint> guard(owner);
        if (mask.has(AccessPointChangeMask::Ssid)) {
            Q_EMIT owner->ssidChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(AccessPointChangeMask::Strength)) {
            Q_EMIT owner->strengthChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(AccessPointChangeMask::Frequency)) {
            Q_EMIT owner->frequencyChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(AccessPointChangeMask::Bssid)) {
            Q_EMIT owner->bssidChanged();
            if (!guard) {
                return;
            }
        }
        if (mask.has(AccessPointChangeMask::Security)) {
            Q_EMIT owner->securityChanged();
        }
    }

    void requestAllStandalone()
    {
        if (!standaloneStore || !bus.isConnected()) {
            return;
        }
        const QString path = currentCold().dbusPath;
        PhosphorDBus::Client client(bus, QLatin1String(kService), path, &lcAccessPoint());
        auto* watcher = new QDBusPendingCallWatcher(
            client.asyncCall(QLatin1String(kPropsIface), QStringLiteral("GetAll"), {QLatin1String(kApIface)}), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcAccessPoint) << "GetAll failed for" << currentCold().dbusPath << ":"
                                       << reply.error().message();
                return;
            }
            const AccessPointChangeMask mask = standaloneStore->applyAccessPointProperties(handle, reply.value());
            emitChanges(mask);
        });
    }
};

AccessPoint::AccessPoint(const QString& dbusPath, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->standaloneStore = std::make_unique<NetworkStore>();
    d->handle = d->standaloneStore->ensureAccessPoint(dbusPath);
    d->snapshotCold.dbusPath = dbusPath;

    if (!d->bus.isConnected()) {
        qCWarning(lcAccessPoint) << "system bus unavailable; access point inert:" << dbusPath;
        return;
    }
    const bool ok = d->bus.connect(QLatin1String(kService), dbusPath, QLatin1String(kPropsIface),
                                   QStringLiteral("PropertiesChanged"), this,
                                   SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (!ok) {
        qCWarning(lcAccessPoint) << "PropertiesChanged subscription failed for" << dbusPath;
    }
    d->requestAllStandalone();
}

AccessPoint::AccessPoint(std::unique_ptr<Private> priv, QObject* parent)
    : QObject(parent)
    , d(std::move(priv))
{
    d->owner = this;
}

AccessPoint::~AccessPoint()
{
    if (d && d->model && d->handle.isValid()) {
        Detail::AccessPointModelAccess::onFacadeDestroyed(d->model, d->handle, this);
    }
}

QString AccessPoint::dbusPath() const
{
    return d->currentCold().dbusPath;
}
QString AccessPoint::ssid() const
{
    return d->currentCold().ssid;
}
int AccessPoint::strength() const
{
    return d->currentHot().strength;
}
int AccessPoint::frequency() const
{
    return d->currentHot().frequency;
}
QString AccessPoint::bssid() const
{
    return d->currentCold().bssid;
}
QString AccessPoint::security() const
{
    return NetworkStore::securityLabel(d->currentHot().securityKind);
}
bool AccessPoint::secured() const
{
    return d->currentHot().securityKind != SecurityKind::Open;
}

void AccessPoint::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                         const QStringList& invalidated)
{
    if (!d->standaloneStore || iface != QLatin1String(kApIface)) {
        return;
    }
    const QPointer<AccessPoint> guard(this);
    const AccessPointChangeMask mask = d->standaloneStore->applyAccessPointProperties(d->handle, changed);
    d->emitChanges(mask);
    if (!guard) {
        return;
    }
    if (!invalidated.isEmpty()) {
        d->requestAllStandalone();
    }
}

namespace Detail {

AccessPoint* AccessPointFacadeAccess::createStoreBacked(const NetworkStore* store, AccessPointHandle handle,
                                                        AccessPointModel* model, QObject* parent)
{
    auto priv = std::make_unique<AccessPoint::Private>();
    priv->store = store;
    priv->model = model;
    priv->handle = handle;
    if (store) {
        if (const AccessPointHot* hot = store->accessPointHot(handle)) {
            priv->snapshotHot = *hot;
        }
        if (const AccessPointCold* cold = store->accessPointCold(handle)) {
            priv->snapshotCold = *cold;
        }
    }
    return new AccessPoint(std::move(priv), parent);
}

AccessPoint* AccessPointFacadeAccess::createDetached(const AccessPointHot& hot, const AccessPointCold& cold,
                                                     QObject* parent)
{
    auto priv = std::make_unique<AccessPoint::Private>();
    priv->snapshotHot = hot;
    priv->snapshotCold = cold;
    return new AccessPoint(std::move(priv), parent);
}

void AccessPointFacadeAccess::notifyChanges(AccessPoint* ap, AccessPointChangeMask mask)
{
    if (ap && ap->d) {
        ap->d->emitChanges(mask);
    }
}

void AccessPointFacadeAccess::detachWithSnapshot(AccessPoint* ap, const AccessPointHot& hot,
                                                 const AccessPointCold& cold)
{
    if (!ap || !ap->d) {
        return;
    }
    ap->d->snapshotHot = hot;
    ap->d->snapshotCold = cold;
    ap->d->store = nullptr;
    ap->d->model = nullptr;
    ap->d->handle = {};
}

} // namespace Detail

} // namespace PhosphorServiceNetwork
