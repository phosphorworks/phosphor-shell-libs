// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/phosphorservicenetwork_export.h>

#include <PhosphorServiceNetwork/NetworkConnection.h>

#include <QAbstractListModel>
#include <QDBusMessage>
#include <QDBusObjectPath>

#include <memory>

namespace PhosphorServiceNetwork {

namespace Detail {
class ConnectionModelAccess;
}

/// List model over the saved connection profiles NetworkManager knows about
/// (`org.freedesktop.NetworkManager.Settings`). Stores profile state in a
/// QObject-free NetworkStore, tracks updates via one service-scoped
/// subscription, and materializes NetworkConnection facades lazily on
/// ConnectionRole or connectionAt().
class PHOSPHORSERVICENETWORK_EXPORT NetworkConnectionModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NetworkConnectionModel)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        ConnectionRole = Qt::UserRole + 1,
        IdRole,
        UuidRole,
        ConnectionTypeRole,
    };
    Q_ENUM(Roles)

    explicit NetworkConnectionModel(QObject* parent = nullptr);
    ~NetworkConnectionModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE PhosphorServiceNetwork::NetworkConnection* connectionAt(int index) const;

Q_SIGNALS:
    void countChanged();

private Q_SLOTS:
    void _q_onNewConnection(const QDBusObjectPath& path);
    void _q_onConnectionRemoved(const QDBusObjectPath& path);
    void _q_onConnectionUpdated(const QDBusMessage& message);

private:
    friend class Detail::ConnectionModelAccess;
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceNetwork
