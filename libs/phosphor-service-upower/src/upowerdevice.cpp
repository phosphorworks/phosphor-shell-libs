// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerDevice.h>

#include "upowerhost_p.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QPointer>

#include <utility>

Q_LOGGING_CATEGORY(lcUPowerDevice, "phosphor.service.upower.device")

namespace {
constexpr auto kService = "org.freedesktop.UPower";
constexpr auto kDeviceIface = "org.freedesktop.UPower.Device";
constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
} // namespace

namespace PhosphorServiceUPower {

static_assert(static_cast<int>(UPowerDeviceState::Unknown) == static_cast<int>(UPowerDevice::UnknownState));
static_assert(static_cast<int>(UPowerDeviceState::Charging) == static_cast<int>(UPowerDevice::Charging));
static_assert(static_cast<int>(UPowerDeviceState::Discharging) == static_cast<int>(UPowerDevice::Discharging));
static_assert(static_cast<int>(UPowerDeviceState::Empty) == static_cast<int>(UPowerDevice::Empty));
static_assert(static_cast<int>(UPowerDeviceState::FullyCharged) == static_cast<int>(UPowerDevice::FullyCharged));
static_assert(static_cast<int>(UPowerDeviceState::PendingCharge) == static_cast<int>(UPowerDevice::PendingCharge));
static_assert(static_cast<int>(UPowerDeviceState::PendingDischarge)
              == static_cast<int>(UPowerDevice::PendingDischarge));

static_assert(static_cast<int>(UPowerDeviceType::Unknown) == static_cast<int>(UPowerDevice::UnknownType));
static_assert(static_cast<int>(UPowerDeviceType::LinePower) == static_cast<int>(UPowerDevice::LinePower));
static_assert(static_cast<int>(UPowerDeviceType::Battery) == static_cast<int>(UPowerDevice::Battery));
static_assert(static_cast<int>(UPowerDeviceType::BluetoothGeneric) == static_cast<int>(UPowerDevice::BluetoothGeneric));

class UPowerDevice::Private
{
public:
    UPowerDevice* owner = nullptr;

    // Host-backed facade state (null/invalid for standalone instances).
    QPointer<UPowerHost> host;
    UPowerDeviceHandle handle;

    // Standalone state (also holds last snapshot if detached from host).
    QDBusConnection bus = QDBusConnection(QString());
    QString service = QLatin1String(kService);
    UPowerDeviceHot hot;
    UPowerDeviceCold cold;

    [[nodiscard]] bool isHostBacked() const noexcept
    {
        return host != nullptr && handle.isValid();
    }

    void detachFromHost(const UPowerDeviceHot* hotSnapshot = nullptr, const UPowerDeviceCold* coldSnapshot = nullptr)
    {
        if (hotSnapshot) {
            hot = *hotSnapshot;
        } else if (host && handle.isValid()) {
            if (const UPowerDeviceHot* h = host->store().hot(handle)) {
                hot = *h;
            }
        }
        if (coldSnapshot) {
            cold = *coldSnapshot;
        } else if (host && handle.isValid()) {
            if (const UPowerDeviceCold* c = host->store().cold(handle)) {
                cold = *c;
            }
        }
        host.clear();
        handle = {};
    }

    void emitChangeMask(UPowerDeviceChangeMask mask) const
    {
        if (mask == UPowerDeviceChangeNone) {
            return;
        }
        QPointer<UPowerDevice> selfGuard(owner);
        auto emitIf = [&](UPowerDeviceChangeFlag flag, void (UPowerDevice::*signal)()) -> bool {
            if ((mask & flag) == 0u) {
                return true;
            }
            Q_EMIT(owner->*signal)();
            return !selfGuard.isNull();
        };

        if (!emitIf(UPowerDeviceChangePercentage, &UPowerDevice::percentageChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeEnergy, &UPowerDevice::energyChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeEnergyCapacity, &UPowerDevice::energyCapacityChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeEnergyFullDesign, &UPowerDevice::energyFullDesignChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeEnergyRate, &UPowerDevice::energyRateChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeNativePath, &UPowerDevice::nativePathChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeModel, &UPowerDevice::modelChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeIconName, &UPowerDevice::iconNameChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeIsPresent, &UPowerDevice::isPresentChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeType, &UPowerDevice::typeChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangePowerSupply, &UPowerDevice::powerSupplyChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeState, &UPowerDevice::stateChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeTimeToEmpty, &UPowerDevice::timeToEmptyChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeTimeToFull, &UPowerDevice::timeToFullChanged)) {
            return;
        }
        if (!emitIf(UPowerDeviceChangeIsLaptopBattery, &UPowerDevice::isLaptopBatteryChanged)) {
            return;
        }
        (void)emitIf(UPowerDeviceChangeHealthPercentage, &UPowerDevice::healthPercentageChanged);
    }

    void requestAllStandalone()
    {
        QDBusMessage msg = QDBusMessage::createMethodCall(service, cold.dbusPath, QLatin1String(kPropsIface),
                                                          QStringLiteral("GetAll"));
        msg << QLatin1String(kDeviceIface);
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), owner);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [this](QDBusPendingCallWatcher* call) {
            call->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                qCDebug(lcUPowerDevice) << "GetAll failed for" << cold.dbusPath << ":" << reply.error().message();
                return;
            }
            const UPowerDeviceChangeMask mask = UPowerStore::applyPropertiesToValues(hot, cold, reply.value());
            emitChangeMask(mask);
        });
    }
};

UPowerDevice::UPowerDevice(UPowerHost* host, UPowerDeviceHandle handle, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->host = host;
    d->handle = handle;
}

UPowerDevice::UPowerDevice(const QString& dbusPath, QObject* parent)
    : UPowerDevice(dbusPath, QDBusConnection::systemBus(), QLatin1String(kService), parent)
{
}

UPowerDevice::UPowerDevice(const QString& dbusPath, const QDBusConnection& bus, const QString& service, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>())
{
    d->owner = this;
    d->cold.dbusPath = dbusPath;
    d->bus = bus;
    d->service = service;

    if (!d->bus.isConnected()) {
        qCWarning(lcUPowerDevice) << "system bus unavailable; device inert:" << dbusPath;
        return;
    }
    const bool ok =
        d->bus.connect(d->service, dbusPath, QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"), this,
                       SLOT(_q_onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (!ok) {
        qCWarning(lcUPowerDevice) << "PropertiesChanged subscription failed for" << dbusPath;
    }

    d->requestAllStandalone();
}

UPowerDevice::~UPowerDevice() = default;

UPowerDeviceHandle UPowerDevice::handle() const
{
    return d->handle;
}

QString UPowerDevice::dbusPath() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceCold* c = d->host->store().cold(d->handle)) {
            return c->dbusPath;
        }
    }
    return d->cold.dbusPath;
}

qreal UPowerDevice::percentage() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->percentage;
        }
    }
    return d->hot.percentage;
}

UPowerDevice::DeviceState UPowerDevice::state() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return static_cast<DeviceState>(h->state);
        }
    }
    return static_cast<DeviceState>(d->hot.state);
}

UPowerDevice::DeviceType UPowerDevice::type() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return static_cast<DeviceType>(h->type);
        }
    }
    return static_cast<DeviceType>(d->hot.type);
}

qreal UPowerDevice::timeToEmpty() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return static_cast<qreal>(h->timeToEmpty);
        }
    }
    return static_cast<qreal>(d->hot.timeToEmpty);
}

qreal UPowerDevice::timeToFull() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return static_cast<qreal>(h->timeToFull);
        }
    }
    return static_cast<qreal>(d->hot.timeToFull);
}

qreal UPowerDevice::energy() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->energy;
        }
    }
    return d->hot.energy;
}

qreal UPowerDevice::energyCapacity() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->energyFull;
        }
    }
    return d->hot.energyFull;
}

qreal UPowerDevice::energyFullDesign() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->energyFullDesign;
        }
    }
    return d->hot.energyFullDesign;
}

qreal UPowerDevice::energyRate() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->energyRate;
        }
    }
    return d->hot.energyRate;
}

QString UPowerDevice::nativePath() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceCold* c = d->host->store().cold(d->handle)) {
            return c->nativePath;
        }
    }
    return d->cold.nativePath;
}

QString UPowerDevice::model() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceCold* c = d->host->store().cold(d->handle)) {
            return c->model;
        }
    }
    return d->cold.model;
}

QString UPowerDevice::iconName() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceCold* c = d->host->store().cold(d->handle)) {
            return c->iconName;
        }
    }
    return d->cold.iconName;
}

bool UPowerDevice::powerSupply() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->powerSupply();
        }
    }
    return d->hot.powerSupply();
}

bool UPowerDevice::isPresent() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->isPresent();
        }
    }
    return d->hot.isPresent();
}

bool UPowerDevice::isLaptopBattery() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->isLaptopBattery();
        }
    }
    return d->hot.isLaptopBattery();
}

qreal UPowerDevice::healthPercentage() const
{
    if (d->isHostBacked()) {
        if (const UPowerDeviceHot* h = d->host->store().hot(d->handle)) {
            return h->healthPercentage();
        }
    }
    return d->hot.healthPercentage();
}

void UPowerDevice::_q_onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                                          const QStringList& invalidated)
{
    if (d->isHostBacked() || iface != QLatin1String(kDeviceIface)) {
        return;
    }
    QPointer<UPowerDevice> selfGuard(this);
    const UPowerDeviceChangeMask mask = UPowerStore::applyPropertiesToValues(d->hot, d->cold, changed);
    d->emitChangeMask(mask);
    if (selfGuard && !invalidated.isEmpty()) {
        d->requestAllStandalone();
    }
}

UPowerDevice* UPowerHostInternal::createHostFacade(UPowerHost* host, UPowerDeviceHandle handle)
{
    return new UPowerDevice(host, handle, host);
}

void UPowerHostInternal::detachFacade(UPowerDevice* device, const UPowerDeviceHot* hotSnapshot,
                                      const UPowerDeviceCold* coldSnapshot)
{
    if (device && device->d) {
        device->d->detachFromHost(hotSnapshot, coldSnapshot);
    }
}

void UPowerHostInternal::emitFacadeChanges(UPowerDevice* device, UPowerDeviceChangeMask changes)
{
    if (device && device->d) {
        device->d->emitChangeMask(changes);
    }
}

} // namespace PhosphorServiceUPower
