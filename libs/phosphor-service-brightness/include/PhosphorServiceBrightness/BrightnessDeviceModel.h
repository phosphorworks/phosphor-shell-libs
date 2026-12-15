// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBrightness/phosphorservicebrightness_export.h>

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>

#include <QAbstractListModel>

#include <memory>

namespace PhosphorServiceBrightness {

/// List model over a BrightnessHost's devices. Bind `host`, then drive a
/// Repeater/ListView off the rows. Store-backed rows read directly from
/// `BrightnessHost::store()` through generational handles without eager
/// `BrightnessDevice` QObject creation, while synthetic `deviceAdded` /
/// `deviceRemoved` signals remain supported.
class PHOSPHORSERVICEBRIGHTNESS_EXPORT BrightnessDeviceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BrightnessDeviceModel)
    Q_PROPERTY(PhosphorServiceBrightness::BrightnessHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        DeviceRole = Qt::UserRole + 1,
        IdRole,
        NameRole,
        KindRole,
        BrightnessRole,
        MaxBrightnessRole,
        PercentageRole,
    };
    Q_ENUM(Roles)

    explicit BrightnessDeviceModel(QObject* parent = nullptr);
    ~BrightnessDeviceModel() override;

    [[nodiscard]] BrightnessHost* host() const;
    void setHost(BrightnessHost* host);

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

} // namespace PhosphorServiceBrightness
