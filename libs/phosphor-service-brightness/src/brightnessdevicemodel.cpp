// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessDeviceModel.h>

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>

#include "brightnesshost_p.h"

#include <QPointer>

#include <cstdint>
#include <vector>

namespace PhosphorServiceBrightness {

static_assert(static_cast<int>(BrightnessKind::Display) == static_cast<int>(BrightnessDevice::Display));
static_assert(static_cast<int>(BrightnessKind::Keyboard) == static_cast<int>(BrightnessDevice::Keyboard));
static_assert(static_cast<int>(BrightnessKind::ExternalDisplay) == static_cast<int>(BrightnessDevice::ExternalDisplay));

namespace {

struct RowEntry
{
    BrightnessDeviceHandle handle;
    QPointer<BrightnessDevice> synthetic;
    const BrightnessDevice* syntheticKey = nullptr;
};

} // namespace

class BrightnessDeviceModel::Private final : public BrightnessHostObserver
{
public:
    explicit Private(BrightnessDeviceModel* owner)
        : q(owner)
    {
    }

    ~Private() override
    {
        disconnectBindings();
        rows.clear();
        host = nullptr;
    }

    void disconnectBindings()
    {
        if (host) {
            BrightnessHostInternal::removeObserver(host, this);
            QObject::disconnect(host, nullptr, q, nullptr);
        }
        for (const RowEntry& entry : rows) {
            if (entry.synthetic) {
                QObject::disconnect(entry.synthetic, nullptr, q, nullptr);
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

    void applyHostBinding(BrightnessHost* rawTarget)
    {
        QPointer<BrightnessHost> target =
            (rawTarget && !BrightnessHostInternal::isTearingDown(rawTarget)) ? rawTarget : nullptr;

        if (inReset) {
            pendingHost = target;
            hasPendingHost = true;
            return;
        }
        if (host == target.data()) {
            return;
        }

        const uint64_t epoch = ++hostEpoch;
        QPointer<BrightnessDeviceModel> selfGuard(q);

        // Detach old host and synthetic signals before beginResetModel() so no
        // stale updates can arrive mid-reset during modelAboutToBeReset().
        disconnectBindings();
        host = nullptr;

        inReset = true;
        q->beginResetModel();
        if (!selfGuard) {
            return;
        }

        // If a modelAboutToBeReset() slot requested a different host, honor the latest request.
        if (hasPendingHost) {
            target =
                (pendingHost && !BrightnessHostInternal::isTearingDown(pendingHost.data())) ? pendingHost : nullptr;
            hasPendingHost = false;
            pendingHost.clear();
        } else if (target && BrightnessHostInternal::isTearingDown(target.data())) {
            target.clear();
        }

        rows.clear();
        host = target.data();
        if (host) {
            const auto handles = host->store().handles();
            rows.reserve(handles.size());
            for (const BrightnessDeviceHandle handle : handles) {
                rows.push_back(RowEntry{handle, {}, nullptr});
            }
            BrightnessHostInternal::addObserver(host, this);
            QObject::connect(host, &BrightnessHost::deviceAdded, q, [this](BrightnessDevice* device) {
                onSyntheticDeviceAdded(device);
            });
            QObject::connect(host, &BrightnessHost::deviceRemoved, q, [this](BrightnessDevice* device) {
                onSyntheticDeviceRemoved(device);
            });
        }
        inReset = false;

        q->endResetModel();
        if (!selfGuard || hostEpoch != epoch) {
            return;
        }
        Q_EMIT q->hostChanged();
        if (!selfGuard || hostEpoch != epoch) {
            return;
        }
        notifyCountIfChanged();
    }

    int findStoreRow(BrightnessDeviceHandle handle) const noexcept
    {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].handle == handle) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int findSyntheticRow(const BrightnessDevice* device) const noexcept
    {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (!rows[i].handle.isValid() && rows[i].syntheticKey == device) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void emitBrightnessDataChanged(int row)
    {
        if (row < 0 || row >= static_cast<int>(rows.size())) {
            return;
        }
        static const QList<int> kBrightnessRoles = {BrightnessRole, PercentageRole};
        const QModelIndex idx = q->index(row);
        Q_EMIT q->dataChanged(idx, idx, kBrightnessRoles);
    }

    void onStoreDeviceAdded(BrightnessDeviceHandle handle) override
    {
        if (!handle.isValid() || findStoreRow(handle) >= 0) {
            return;
        }
        const int row = static_cast<int>(rows.size());
        QPointer<BrightnessDeviceModel> selfGuard(q);
        q->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        rows.push_back(RowEntry{handle, {}, nullptr});
        q->endInsertRows();
        if (selfGuard) {
            notifyCountIfChanged();
        }
    }

    void onStoreDeviceRemoved(BrightnessDeviceHandle handle) override
    {
        const int row = findStoreRow(handle);
        if (row < 0) {
            return;
        }
        QPointer<BrightnessDeviceModel> selfGuard(q);
        q->beginRemoveRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const int liveRow = findStoreRow(handle);
        if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
            rows.erase(rows.begin() + liveRow);
        }
        q->endRemoveRows();
        if (selfGuard) {
            notifyCountIfChanged();
        }
    }

    void onStoreDeviceBrightnessChanged(BrightnessDeviceHandle handle) override
    {
        emitBrightnessDataChanged(findStoreRow(handle));
    }

    void onHostDestroyed() override
    {
        // Observer was already removed by BrightnessHost::Private::teardown();
        // clear the remaining connections and reset the model to nullptr.
        applyHostBinding(nullptr);
    }

    void onSyntheticDeviceAdded(BrightnessDevice* device)
    {
        if (!device || !host) {
            return;
        }
        // Host-owned devices are already tracked through BrightnessHostObserver.
        if (const BrightnessDeviceHandle handle = BrightnessHostInternal::handleForDevice(host, device);
            handle.isValid()) {
            if (findStoreRow(handle) < 0) {
                onStoreDeviceAdded(handle);
            }
            return;
        }
        if (findSyntheticRow(device) >= 0) {
            return;
        }
        const int row = static_cast<int>(rows.size());
        QPointer<BrightnessDeviceModel> selfGuard(q);
        QPointer<BrightnessDevice> deviceGuard(device);
        q->beginInsertRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        rows.push_back(RowEntry{{}, deviceGuard, device});
        if (deviceGuard) {
            QObject::connect(deviceGuard.data(), &BrightnessDevice::brightnessChanged, q, [this, device]() {
                emitBrightnessDataChanged(findSyntheticRow(device));
            });
            QObject::connect(deviceGuard.data(), &QObject::destroyed, q, [this, device]() {
                const int deadRow = findSyntheticRow(device);
                if (deadRow < 0) {
                    return;
                }
                // Clear QPointer before beginRemoveRows so rowsAboutToBeRemoved
                // slots never dereference a partially destroyed BrightnessDevice.
                rows[static_cast<std::size_t>(deadRow)].synthetic.clear();
                QPointer<BrightnessDeviceModel> guard(q);
                q->beginRemoveRows({}, deadRow, deadRow);
                if (!guard) {
                    return;
                }
                const int liveRow = findSyntheticRow(device);
                if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
                    rows.erase(rows.begin() + liveRow);
                }
                q->endRemoveRows();
                if (guard) {
                    notifyCountIfChanged();
                }
            });
        }
        q->endInsertRows();
        if (!selfGuard) {
            return;
        }
        notifyCountIfChanged();
        if (!selfGuard) {
            return;
        }
        // If a rowsAboutToBeInserted slot destroyed `device`, remove the dead placeholder row cleanly.
        if (!deviceGuard) {
            const int deadRow = findSyntheticRow(device);
            if (deadRow >= 0) {
                q->beginRemoveRows({}, deadRow, deadRow);
                if (!selfGuard) {
                    return;
                }
                const int liveRow = findSyntheticRow(device);
                if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
                    rows.erase(rows.begin() + liveRow);
                }
                q->endRemoveRows();
                if (selfGuard) {
                    notifyCountIfChanged();
                }
            }
        }
    }

    void onSyntheticDeviceRemoved(BrightnessDevice* device)
    {
        if (!device) {
            return;
        }
        if (host) {
            if (const BrightnessDeviceHandle handle = BrightnessHostInternal::handleForDevice(host, device);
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
        QPointer<BrightnessDeviceModel> selfGuard(q);
        q->beginRemoveRows({}, row, row);
        if (!selfGuard) {
            return;
        }
        const int liveRow = findSyntheticRow(device);
        if (liveRow >= 0 && liveRow < static_cast<int>(rows.size())) {
            rows.erase(rows.begin() + liveRow);
        }
        q->endRemoveRows();
        if (selfGuard) {
            notifyCountIfChanged();
        }
    }

    BrightnessDeviceModel* q = nullptr;
    BrightnessHost* host = nullptr;
    std::vector<RowEntry> rows;
    int lastNotifiedCount = 0;
    uint64_t hostEpoch = 0;
    bool inReset = false;
    bool hasPendingHost = false;
    QPointer<BrightnessHost> pendingHost;
};

BrightnessDeviceModel::BrightnessDeviceModel(QObject* parent)
    : QAbstractListModel(parent)
    , d(std::make_unique<Private>(this))
{
}

BrightnessDeviceModel::~BrightnessDeviceModel() = default;

BrightnessHost* BrightnessDeviceModel::host() const
{
    return d->host;
}

void BrightnessDeviceModel::setHost(BrightnessHost* host)
{
    d->applyHostBinding(host);
}

int BrightnessDeviceModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(d->rows.size());
}

QVariant BrightnessDeviceModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(d->rows.size())) {
        return {};
    }
    const RowEntry& entry = d->rows[static_cast<std::size_t>(index.row())];
    if (entry.handle.isValid() && d->host) {
        const BrightnessStore& store = d->host->store();
        const BrightnessDeviceHot* hot = store.hot(entry.handle);
        const BrightnessDeviceCold* cold = store.cold(entry.handle);
        if (!hot || !cold) {
            return {};
        }
        switch (role) {
        case DeviceRole:
            return QVariant::fromValue<QObject*>(BrightnessHostInternal::ensureFacade(d->host, entry.handle));
        case IdRole:
            return cold->id;
        case NameRole:
            return cold->name;
        case KindRole:
            return static_cast<int>(hot->kind);
        case BrightnessRole:
            return hot->brightness;
        case MaxBrightnessRole:
            return hot->maxBrightness;
        case PercentageRole:
            return hot->percentage();
        default:
            return {};
        }
    }

    BrightnessDevice* device = entry.synthetic.data();
    if (!device) {
        return {};
    }
    switch (role) {
    case DeviceRole:
        return QVariant::fromValue<QObject*>(device);
    case IdRole:
        return device->id();
    case NameRole:
        return device->name();
    case KindRole:
        return static_cast<int>(device->kind());
    case BrightnessRole:
        return device->brightness();
    case MaxBrightnessRole:
        return device->maxBrightness();
    case PercentageRole:
        return device->percentage();
    default:
        return {};
    }
}

QHash<int, QByteArray> BrightnessDeviceModel::roleNames() const
{
    static const QHash<int, QByteArray> kRoles = {
        {DeviceRole, QByteArrayLiteral("device")},
        {IdRole, QByteArrayLiteral("id")},
        {NameRole, QByteArrayLiteral("name")},
        {KindRole, QByteArrayLiteral("kind")},
        {BrightnessRole, QByteArrayLiteral("brightness")},
        {MaxBrightnessRole, QByteArrayLiteral("maxBrightness")},
        {PercentageRole, QByteArrayLiteral("percentage")},
    };
    return kRoles;
}

} // namespace PhosphorServiceBrightness
