// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/phosphorservicenetwork_export.h>

#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkHost.h>

#include <QAbstractListModel>

#include <memory>

namespace PhosphorServiceNetwork {

namespace Detail {
class DeviceModelObserverAccess;
}

/// List model over a NetworkHost's devices. Bind `host`, then drive a
/// Repeater/ListView off the rows. Reads scalar roles directly from
/// NetworkStore via generational handles and materializes NetworkDevice
/// facades lazily on DeviceRole reads.
class PHOSPHORSERVICENETWORK_EXPORT NetworkDeviceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NetworkDeviceModel)
    Q_PROPERTY(PhosphorServiceNetwork::NetworkHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        DeviceRole = Qt::UserRole + 1,
        InterfaceNameRole,
        DeviceTypeRole,
        StateRole,
        ManagedRole,
    };
    Q_ENUM(Roles)

    explicit NetworkDeviceModel(QObject* parent = nullptr);
    ~NetworkDeviceModel() override;

    [[nodiscard]] NetworkHost* host() const;
    void setHost(NetworkHost* host);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void hostChanged();
    void countChanged();

private:
    friend class Detail::DeviceModelObserverAccess;
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceNetwork
