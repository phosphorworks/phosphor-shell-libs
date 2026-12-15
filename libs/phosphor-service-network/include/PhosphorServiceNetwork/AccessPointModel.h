// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/phosphorservicenetwork_export.h>

#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>

#include <QAbstractListModel>
#include <QDBusMessage>
#include <QDBusObjectPath>

#include <memory>

namespace PhosphorServiceNetwork {

namespace Detail {
class AccessPointModelAccess;
}

/// List model over the access points a single Wi-Fi `NetworkDevice` last
/// scanned. Stores access-point state in a QObject-free NetworkStore, tracks
/// property updates via one service-scoped subscription, and materializes
/// AccessPoint QObject facades lazily on AccessPointRole or accessPointAt().
class PHOSPHORSERVICENETWORK_EXPORT AccessPointModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AccessPointModel)
    Q_PROPERTY(PhosphorServiceNetwork::NetworkDevice* device READ device WRITE setDevice NOTIFY deviceChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        AccessPointRole = Qt::UserRole + 1,
        SsidRole,
        StrengthRole,
        FrequencyRole,
        BssidRole,
        SecurityRole,
        SecuredRole,
    };
    Q_ENUM(Roles)

    explicit AccessPointModel(QObject* parent = nullptr);
    ~AccessPointModel() override;

    [[nodiscard]] NetworkDevice* device() const;
    void setDevice(NetworkDevice* device);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE PhosphorServiceNetwork::AccessPoint* accessPointAt(int index) const;

Q_SIGNALS:
    void deviceChanged();
    void countChanged();

private Q_SLOTS:
    void _q_onAccessPointAdded(const QDBusObjectPath& path);
    void _q_onAccessPointRemoved(const QDBusObjectPath& path);
    void _q_onPropertiesChanged(const QString& iface, const QVariantMap& changed, const QStringList& invalidated,
                                const QDBusMessage& message);

private:
    friend class Detail::AccessPointModelAccess;
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceNetwork
