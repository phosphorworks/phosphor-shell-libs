// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/phosphorservicenetwork_export.h>

#include <QObject>
#include <QString>

#include <memory>

namespace PhosphorServiceNetwork {

namespace Detail {
class ConnectionFacadeAccess;
}

/// QObject facade for one `org.freedesktop.NetworkManager.Settings.Connection`.
/// When vended by `NetworkConnectionModel`, it reads live state from the
/// model's `NetworkStore`. Standalone instances own a single-entry store and
/// subscribe directly to the connection's `Updated` signal.
class PHOSPHORSERVICENETWORK_EXPORT NetworkConnection : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NetworkConnection)

    Q_PROPERTY(QString id READ id NOTIFY idChanged)
    Q_PROPERTY(QString uuid READ uuid NOTIFY uuidChanged)
    Q_PROPERTY(QString connectionType READ connectionType NOTIFY connectionTypeChanged)
    Q_PROPERTY(QString ssid READ ssid NOTIFY settingsChanged)
    Q_PROPERTY(QString security READ security NOTIFY settingsChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect NOTIFY settingsChanged)

public:
    explicit NetworkConnection(const QString& dbusPath, QObject* parent = nullptr);
    ~NetworkConnection() override;

    [[nodiscard]] QString dbusPath() const;
    [[nodiscard]] QString id() const;
    [[nodiscard]] QString uuid() const;
    /// The NetworkManager connection type token, e.g. "802-11-wireless",
    /// "802-3-ethernet", "vpn".
    [[nodiscard]] QString connectionType() const;
    [[nodiscard]] QString ssid() const;
    [[nodiscard]] QString security() const;
    [[nodiscard]] bool autoConnect() const;

Q_SIGNALS:
    void idChanged();
    void uuidChanged();
    void connectionTypeChanged();
    void settingsChanged();

private Q_SLOTS:
    void _q_onUpdated();

private:
    friend class Detail::ConnectionFacadeAccess;
    class Private;
    explicit NetworkConnection(std::unique_ptr<Private> priv, QObject* parent);
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceNetwork
