// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceUPower/phosphorserviceupower_export.h>

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerHost.h>

#include <QAbstractListModel>

#include <memory>

namespace PhosphorServiceUPower {

class PHOSPHORSERVICEUPOWER_EXPORT UPowerDeviceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(UPowerDeviceModel)
    Q_PROPERTY(PhosphorServiceUPower::UPowerHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        DeviceRole = Qt::UserRole + 1,
        PercentageRole,
        StateRole,
        TypeRole,
        IconNameRole,
        IsLaptopBatteryRole,
    };
    Q_ENUM(Roles)

    explicit UPowerDeviceModel(QObject* parent = nullptr);
    ~UPowerDeviceModel() override;

    [[nodiscard]] UPowerHost* host() const;
    void setHost(UPowerHost* host);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void hostChanged();
    void countChanged();

private:
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceUPower
