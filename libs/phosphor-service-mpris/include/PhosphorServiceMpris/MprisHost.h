// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceMpris/phosphorservicempris_export.h>

#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisStore.h>

#include <QDBusMessage>
#include <QList>
#include <QObject>
#include <QVariantMap>

#include <memory>

namespace PhosphorServiceMpris {

class MprisPlayerModel;

class PHOSPHORSERVICEMPRIS_EXPORT MprisHost : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MprisHost)
    Q_PROPERTY(int playerCount READ playerCount NOTIFY playerCountChanged)

public:
    explicit MprisHost(QObject* parent = nullptr);
    ~MprisHost() override;

    [[nodiscard]] int playerCount() const;
    [[nodiscard]] QList<MprisPlayer*> players() const;
    [[nodiscard]] Q_INVOKABLE PhosphorServiceMpris::MprisPlayer* playerAt(int index) const;

    /// Read-only access to the underlying data-oriented player store.
    [[nodiscard]] const MprisStore& store() const noexcept;

Q_SIGNALS:
    void playerAdded(PhosphorServiceMpris::MprisPlayer* player);
    void playerRemoved(PhosphorServiceMpris::MprisPlayer* player);
    void playerCountChanged();

private Q_SLOTS:
    /// org.freedesktop.DBus.NameOwnerChanged handler. Connected via
    /// QDBusConnection::connect with a SLOT() string match because Qt's
    /// D-Bus API has no lambda-friendly overload.
    void _q_nameOwnerChanged(const QString& service, const QString& oldOwner, const QString& newOwner);
    void _q_onPropertiesChanged(const QString& iface, const QVariantMap& changed, const QStringList& invalidated,
                                const QDBusMessage& msg);
    void _q_onSeeked(qlonglong position, const QDBusMessage& msg);

private:
    friend class MprisPlayer;
    friend class MprisPlayerModel;

    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceMpris
