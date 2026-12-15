// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceUPower/UPowerDeviceModel.h>

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerHost.h>
#include <PhosphorServiceUPower/UPowerStore.h>

#include "upowerhost_p.h"

#include <QPointer>

#include <cstdint>
#include <vector>

namespace PhosphorServiceUPower {

static_assert(static_cast<int>(UPowerDeviceState::Unknown) == static_cast<int>(UPowerDevice::UnknownState));
static_assert(static_cast<int>(UPowerDeviceState::PendingDischarge)
              == static_cast<int>(UPowerDevice::PendingDischarge));
static_assert(static_cast<int>(UPowerDeviceType::Unknown) == static_cast<int>(UPowerDevice::UnknownType));
static_assert(static_cast<int>(UPowerDeviceType::BluetoothGeneric) == static_cast<int>(UPowerDevice::BluetoothGeneric));

namespace {

struct RowEntry
{
    UPowerDeviceHandle handle;
    QPointer<UPowerDevice> synthetic;
    const UPowerDevice* syntheticKey = nullptr;
};

const QList<int>& singleRoleList(int role)
{
    static const QList<int> kPercentage = {UPowerDeviceModel::PercentageRole};
    static const QList<int> kState = {UPowerDeviceModel::StateRole};
    static const QList<int> kType = {UPowerDeviceModel::TypeRole};
    static const QList<int> kIconName = {UPowerDeviceModel::IconNameRole};
    static const QList<int> kIsLaptopBattery = {UPowerDeviceModel::IsLaptopBatteryRole};
    static const QList<int> kEmpty;
    switch (role) {
    case UPowerDeviceModel::PercentageRole:
        return kPercentage;
    case UPowerDeviceModel::StateRole:
        return kState;
    case UPowerDeviceModel::TypeRole:
        return kType;
    case UPowerDeviceModel::IconNameRole:
        return kIconName;
    case UPowerDeviceModel::IsLaptopBatteryRole:
        return kIsLaptopBattery;
    default:
        return kEmpty;
    }
}

} // namespace

class UPowerDeviceModel::Private final : public UPowerHostObserver
{
public:
    explicit Private(UPowerDeviceModel* owner)
        : q(owner)
    {
    }

    ~Private() override
    {
        disconnectBindings();
        rows.clear();
        host.clear();
    }

    void disconnectBindings()
    {
        if (host) {
            UPowerHostInternal::removeObserver(host.data(), this);
            QObject::disconnect(host.data(), nullptr, q, nullptr);
        }
        for (const RowEntry& entry : rows) {
            if (entry.synthetic) {
                QObject::disconnect(entry.synthetic.data(), nullptr, q, nullptr);
            }
        }
    }

    void notifyCountIfChanged()
    {
        const int current = static_cast<int>(rows.size());
        if (current != lastNotifiedCount) {
            lastNotifiedCount = current;
            Q_EMIT q->countChanged();
        }
    }

    void resyncFromCurrentHost()
    {
        if (modelTransactionDepth > 0) {
            needsResync = true;
            return;
        }
        const uint64_t epoch = ++hostEpoch;
        QPointer<UPowerDeviceModel> selfGuard(q);

        // Preserve live synthetic rows while refreshing store-backed rows cleanly.
        std::vector<RowEntry> preservedSynthetics;
        for (const RowEntry& entry : rows) {
            if (!entry.handle.isValid() && entry.synthetic) {
                preservedSynthetics.push_back(entry);
            }
        }

        ++modelTransactionDepth;
        q->beginResetModel();
        if (!selfGuard) {
            return;
        }
        needsResync = false;
        if (hasPendingHost) {
            UPowerHost* next = pendingHost.data();
            hasPendingHost = false;
            pendingHost.clear();
            finishHostResetBody(next, selfGuard, epoch);
            return;
        }

        rows.clear();
        if (host && !UPowerHostInternal::isTearingDown(host.data())) {
            const auto handles = host->store().listHandles();
            rows.reserve(handles.size() + preservedSynthetics.size());
            for (const UPowerDeviceHandle handle : handles) {
                rows.push_back(RowEntry{handle, {}, nullptr});
            }
            for (const RowEntry& syn : preservedSynthetics) {
                if (syn.synthetic) {
                    rows.push_back(syn);
                }
            }
        } else {
            host.clear();
        }
        --modelTransactionDepth;

        q->endResetModel();
        if (!selfGuard || hostEpoch != epoch) {
            return;
        }
        if (!matchesLastNotifiedHost(host.data())) {
            lastNotifiedHost = host;
            lastNotifiedHostNonNull = (host != nullptr);
            Q_EMIT q->hostChanged();
            if (!selfGuard || hostEpoch != epoch) {
                return;
            }
        }
        notifyCountIfChanged();
    }

    void flushDeferredAfterRowTransaction(const QPointer<UPowerDeviceModel>& selfGuard)
    {
        if (!selfGuard || modelTransactionDepth > 0) {
            return;
        }
        if (hasPendingHost) {
            UPowerHost* next = pendingHost.data();
            hasPendingHost = false;
            pendingHost.clear();
            needsResync = false;
            applyHostBinding(next, /*forceReset=*/true);
            return;
        }
        if (needsResync) {
            needsResync = false;
            resyncFromCurrentHost();
        }
    }

    void finishHostResetBody(UPowerHost* rawTarget, const QPointer<UPowerDeviceModel>& selfGuard, uint64_t epoch)
    {
        QPointer<UPowerHost> target =
            (rawTarget && !UPowerHostInternal::isTearingDown(rawTarget)) ? rawTarget : nullptr;
        disconnectBindings();
        rows.clear();
        host = target;
        if (host) {
            const auto handles = host->store().listHandles();
            rows.reserve(handles.size());
            for (const UPowerDeviceHandle handle : handles) {
                rows.push_back(RowEntry{handle, {}, nullptr});
            }
            UPowerHostInternal::addObserver(host.data(), this);
            QObject::connect(host.data(), &UPowerHost::deviceAdded, q, [this](UPowerDevice* device) {
                onSyntheticDeviceAdded(device);
            });
            QObject::connect(host.data(), &UPowerHost::deviceRemoved, q, [this](UPowerDevice* device) {
                onSyntheticDeviceRemoved(device);
            });
        }
        --modelTransactionDepth;

        q->endResetModel();
        if (!selfGuard || hostEpoch != epoch) {
            return;
        }
        if (!matchesLastNotifiedHost(host.data())) {
            lastNotifiedHost = host;
            lastNotifiedHostNonNull = (host != nullptr);
            Q_EMIT q->hostChanged();
            if (!selfGuard || hostEpoch != epoch) {
                return;
            }
        }
        notifyCountIfChanged();
    }

    void applyHostBinding(UPowerHost* rawTarget, bool forceReset = false)
    {
        QPointer<UPowerHost> target =
            (rawTarget && !UPowerHostInternal::isTearingDown(rawTarget)) ? rawTarget : nullptr;

        if (modelTransactionDepth > 0) {
            pendingHost = target;
            hasPendingHost = true;
            return;
        }
        // Any direct setHost() outside an active model transaction supersedes
        // earlier deferred host changes queued during rowsAboutToBeInserted/Removed.
        hasPendingHost = false;
        pendingHost.clear();

        if (!forceReset && host.data() == target.data() && matchesLastNotifiedHost(target.data())) {
            return;
        }

        const uint64_t epoch = ++hostEpoch;
        QPointer<UPowerDeviceModel> selfGuard(q);

        // Detach old observer and signal connections before beginResetModel() so
        // no stale updates arrive mid-reset, while keeping `host` readable so
        // model.data() returns valid pre-reset values during modelAboutToBeReset().
        disconnectBindings();

        ++modelTransactionDepth;
        q->beginResetModel();
        if (!selfGuard) {
            return;
        }
        needsResync = false;

        if (hasPendingHost) {
            target = (pendingHost && !UPowerHostInternal::isTearingDown(pendingHost.data())) ? pendingHost : nullptr;
            hasPendingHost = false;
            pendingHost.clear();
        } else if (target && UPowerHostInternal::isTearingDown(target.data())) {
            target.clear();
        }

        finishHostResetBody(target.data(), selfGuard, epoch);
    }

    int findStoreRow(UPowerDeviceHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].handle == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int findSyntheticRow(const UPowerDevice* device) const noexcept
    {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (!rows[i].handle.isValid() && rows[i].syntheticKey == device) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void emitRolesChanged(int row, const QList<int>& roles)
    {
        if (modelTransactionDepth > 0 || row < 0 || row >= static_cast<int>(rows.size()) || roles.isEmpty()) {
            return;
        }
        const QModelIndex idx = q->index(row);
        Q_EMIT q->dataChanged(idx, idx, roles);
    }

    void onStoreDeviceAdded(UPowerDeviceHandle handle) override
    {
        if (!handle.isValid() || findStoreRow(handle) >= 0) {
            return;
        }
        if (modelTransactionDepth > 0) {
            needsResync = true;
            return;
        }
        const int row = static_cast<int>(rows.size());
        QPointer<UPowerDeviceModel> selfGuard(q);
        ++modelTransactionDepth;
        q->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        rows.push_back(RowEntry{handle, {}, nullptr});
        --modelTransactionDepth;
        q->endInsertRows();
        if (!selfGuard) {
            return;
        }
        notifyCountIfChanged();
        flushDeferredAfterRowTransaction(selfGuard);
    }

    void onStoreDeviceRemoved(UPowerDeviceHandle handle) override
    {
        const int row = findStoreRow(handle);
        if (row < 0) {
            return;
        }
        if (modelTransactionDepth > 0) {
            needsResync = true;
            return;
        }
        QPointer<UPowerDeviceModel> selfGuard(q);
        ++modelTransactionDepth;
        q->beginRemoveRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const int liveRow = findStoreRow(handle);
        if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
            rows.erase(rows.begin() + liveRow);
        }
        --modelTransactionDepth;
        q->endRemoveRows();
        if (!selfGuard) {
            return;
        }
        notifyCountIfChanged();
        flushDeferredAfterRowTransaction(selfGuard);
    }

    void onStoreDeviceChanged(UPowerDeviceHandle handle, UPowerDeviceChangeMask changes) override
    {
        const UPowerDeviceChangeMask modelMask = changes & UPowerDeviceModelRolesMask;
        if (modelMask == 0u || modelTransactionDepth > 0) {
            return;
        }
        const int row = findStoreRow(handle);
        if (row < 0) {
            return;
        }
        // Fast zero-alloc path when exactly one model role changed.
        if ((modelMask & (modelMask - 1u)) == 0u) {
            switch (modelMask) {
            case UPowerDeviceChangePercentage:
                emitRolesChanged(row, singleRoleList(PercentageRole));
                return;
            case UPowerDeviceChangeState:
                emitRolesChanged(row, singleRoleList(StateRole));
                return;
            case UPowerDeviceChangeType:
                emitRolesChanged(row, singleRoleList(TypeRole));
                return;
            case UPowerDeviceChangeIconName:
                emitRolesChanged(row, singleRoleList(IconNameRole));
                return;
            case UPowerDeviceChangeIsLaptopBattery:
                emitRolesChanged(row, singleRoleList(IsLaptopBatteryRole));
                return;
            default:
                return;
            }
        }
        QList<int> roles;
        roles.reserve(5);
        if ((modelMask & UPowerDeviceChangePercentage) != 0u) {
            roles.append(PercentageRole);
        }
        if ((modelMask & UPowerDeviceChangeState) != 0u) {
            roles.append(StateRole);
        }
        if ((modelMask & UPowerDeviceChangeType) != 0u) {
            roles.append(TypeRole);
        }
        if ((modelMask & UPowerDeviceChangeIconName) != 0u) {
            roles.append(IconNameRole);
        }
        if ((modelMask & UPowerDeviceChangeIsLaptopBattery) != 0u) {
            roles.append(IsLaptopBatteryRole);
        }
        emitRolesChanged(row, roles);
    }

    void onHostDestroyed() override
    {
        applyHostBinding(nullptr, /*forceReset=*/true);
    }

    void onSyntheticDeviceAdded(UPowerDevice* device)
    {
        if (!device || !host) {
            return;
        }
        if (const UPowerDeviceHandle handle = UPowerHostInternal::handleForDevice(host.data(), device);
            handle.isValid()) {
            if (findStoreRow(handle) < 0) {
                onStoreDeviceAdded(handle);
            }
            return;
        }
        if (findSyntheticRow(device) >= 0) {
            return;
        }
        if (modelTransactionDepth > 0) {
            needsResync = true;
            return;
        }
        const int row = static_cast<int>(rows.size());
        QPointer<UPowerDeviceModel> selfGuard(q);
        QPointer<UPowerDevice> deviceGuard(device);
        ++modelTransactionDepth;
        q->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        rows.push_back(RowEntry{{}, deviceGuard, device});
        if (deviceGuard) {
            UPowerDevice* devPtr = deviceGuard.data();
            QObject::connect(devPtr, &UPowerDevice::percentageChanged, q, [this, device]() {
                emitRolesChanged(findSyntheticRow(device), singleRoleList(PercentageRole));
            });
            QObject::connect(devPtr, &UPowerDevice::stateChanged, q, [this, device]() {
                emitRolesChanged(findSyntheticRow(device), singleRoleList(StateRole));
            });
            QObject::connect(devPtr, &UPowerDevice::typeChanged, q, [this, device]() {
                emitRolesChanged(findSyntheticRow(device), singleRoleList(TypeRole));
            });
            QObject::connect(devPtr, &UPowerDevice::iconNameChanged, q, [this, device]() {
                emitRolesChanged(findSyntheticRow(device), singleRoleList(IconNameRole));
            });
            QObject::connect(devPtr, &UPowerDevice::isLaptopBatteryChanged, q, [this, device]() {
                emitRolesChanged(findSyntheticRow(device), singleRoleList(IsLaptopBatteryRole));
            });
            QObject::connect(devPtr, &QObject::destroyed, q, [this, device]() {
                const int deadRow = findSyntheticRow(device);
                if (deadRow < 0) {
                    return;
                }
                rows[static_cast<std::size_t>(deadRow)].synthetic.clear();
                if (modelTransactionDepth > 0) {
                    needsResync = true;
                    return;
                }
                QPointer<UPowerDeviceModel> guard(q);
                ++modelTransactionDepth;
                q->beginRemoveRows({}, deadRow, deadRow);
                if (!guard) {
                    return;
                }
                const int liveRow = findSyntheticRow(device);
                if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
                    rows.erase(rows.begin() + liveRow);
                }
                --modelTransactionDepth;
                q->endRemoveRows();
                if (!guard) {
                    return;
                }
                notifyCountIfChanged();
                flushDeferredAfterRowTransaction(guard);
            });
        }
        --modelTransactionDepth;
        q->endInsertRows();
        if (!selfGuard) {
            return;
        }
        notifyCountIfChanged();
        if (!selfGuard) {
            return;
        }
        if (hasPendingHost || needsResync) {
            flushDeferredAfterRowTransaction(selfGuard);
            return;
        }
        if (!deviceGuard) {
            const int deadRow = findSyntheticRow(device);
            if (deadRow >= 0) {
                ++modelTransactionDepth;
                q->beginRemoveRows({}, deadRow, deadRow);
                if (!selfGuard) {
                    return;
                }
                const int liveRow = findSyntheticRow(device);
                if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
                    rows.erase(rows.begin() + liveRow);
                }
                --modelTransactionDepth;
                q->endRemoveRows();
                if (!selfGuard) {
                    return;
                }
                notifyCountIfChanged();
                flushDeferredAfterRowTransaction(selfGuard);
            }
        }
    }

    void onSyntheticDeviceRemoved(UPowerDevice* device)
    {
        if (!device) {
            return;
        }
        if (host) {
            if (const UPowerDeviceHandle handle = UPowerHostInternal::handleForDevice(host.data(), device);
                handle.isValid()) {
                onStoreDeviceRemoved(handle);
                return;
            }
        }
        const int row = findSyntheticRow(device);
        if (row < 0) {
            return;
        }
        QObject::disconnect(device, nullptr, q, nullptr);
        if (modelTransactionDepth > 0) {
            rows[static_cast<std::size_t>(row)].synthetic.clear();
            needsResync = true;
            return;
        }
        QPointer<UPowerDeviceModel> selfGuard(q);
        ++modelTransactionDepth;
        q->beginRemoveRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const int liveRow = findSyntheticRow(device);
        if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
            rows.erase(rows.begin() + liveRow);
        }
        --modelTransactionDepth;
        q->endRemoveRows();
        if (!selfGuard) {
            return;
        }
        notifyCountIfChanged();
        flushDeferredAfterRowTransaction(selfGuard);
    }

    [[nodiscard]] bool matchesLastNotifiedHost(const UPowerHost* candidate) const noexcept
    {
        if (!candidate) {
            return !lastNotifiedHostNonNull;
        }
        return lastNotifiedHostNonNull && lastNotifiedHost.data() == candidate;
    }

    UPowerDeviceModel* q = nullptr;
    QPointer<UPowerHost> host;
    QPointer<UPowerHost> lastNotifiedHost;
    bool lastNotifiedHostNonNull = false;
    std::vector<RowEntry> rows;
    int lastNotifiedCount = 0;
    uint64_t hostEpoch = 0;
    int modelTransactionDepth = 0;
    bool hasPendingHost = false;
    bool needsResync = false;
    QPointer<UPowerHost> pendingHost;
};

UPowerDeviceModel::UPowerDeviceModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>(this))
{
}

UPowerDeviceModel::~UPowerDeviceModel() = default;

UPowerHost* UPowerDeviceModel::host() const
{
    return d->host.data();
}

void UPowerDeviceModel::setHost(UPowerHost* host)
{
    d->applyHostBinding(host);
}

int UPowerDeviceModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->rows.size());
}

QVariant UPowerDeviceModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(d->rows.size())) {
        return {};
    }
    const RowEntry& entry = d->rows[static_cast<std::size_t>(index.row())];
    if (entry.handle.isValid() && d->host) {
        const UPowerStore& store = d->host->store();
        const UPowerDeviceHot* hot = store.hot(entry.handle);
        const UPowerDeviceCold* cold = store.cold(entry.handle);
        if (!hot || !cold) {
            return {};
        }
        switch (role) {
        case DeviceRole:
            return QVariant::fromValue<QObject*>(UPowerHostInternal::ensureFacade(d->host.data(), entry.handle));
        case PercentageRole:
            return hot->percentage;
        case StateRole:
            return static_cast<int>(hot->state);
        case TypeRole:
            return static_cast<int>(hot->type);
        case IconNameRole:
            return cold->iconName;
        case IsLaptopBatteryRole:
            return hot->isLaptopBattery();
        default:
            return {};
        }
    }

    UPowerDevice* device = entry.synthetic.data();
    if (!device) {
        return {};
    }
    switch (role) {
    case DeviceRole:
        return QVariant::fromValue<QObject*>(device);
    case PercentageRole:
        return device->percentage();
    case StateRole:
        return static_cast<int>(device->state());
    case TypeRole:
        return static_cast<int>(device->type());
    case IconNameRole:
        return device->iconName();
    case IsLaptopBatteryRole:
        return device->isLaptopBattery();
    default:
        return {};
    }
}

QHash<int, QByteArray> UPowerDeviceModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {DeviceRole, QByteArrayLiteral("device")},     {PercentageRole, QByteArrayLiteral("percentage")},
        {StateRole, QByteArrayLiteral("deviceState")}, {TypeRole, QByteArrayLiteral("deviceType")},
        {IconNameRole, QByteArrayLiteral("iconName")}, {IsLaptopBatteryRole, QByteArrayLiteral("isLaptopBattery")},
    };
    return kRoles;
}

} // namespace PhosphorServiceUPower
