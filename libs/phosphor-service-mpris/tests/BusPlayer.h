// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QVariantMap>

#include <utility>

/// A player with a bus connection of its own, as each app has.
class BusPlayer final : public QDBusVirtualObject
{
public:
    explicit BusPlayer(const QString& id, bool playing = false, QVariantMap more = {})
        : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, id))
        , m_id(id)
        , m_status(statusOf(playing))
        , m_more(std::move(more))
    {
        m_registered = m_bus.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), this)
            && m_bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.") + id);
    }
    ~BusPlayer() override
    {
        m_bus.unregisterService(QStringLiteral("org.mpris.MediaPlayer2.") + m_id);
        m_bus.unregisterObject(QStringLiteral("/org/mpris/MediaPlayer2"));
        QDBusConnection::disconnectFromBus(m_id);
    }
    [[nodiscard]] bool isRegistered() const
    {
        return m_registered;
    }
    void setPlaying(bool playing)
    {
        m_status = statusOf(playing);
        sendProperties();
    }
    /// The number of writes, all of which the player refuses.
    [[nodiscard]] int writes() const
    {
        return m_writes;
    }
    void setMore(QVariantMap more)
    {
        m_more = std::move(more);
        sendProperties();
    }
    void sendProperties()
    {
        QDBusMessage signal = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"),
                                                         QStringLiteral("org.freedesktop.DBus.Properties"),
                                                         QStringLiteral("PropertiesChanged"));
        signal << QStringLiteral("org.mpris.MediaPlayer2.Player") << properties() << QStringList();
        m_bus.send(signal);
    }
    [[nodiscard]] QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.member() == QLatin1String("Set")) {
            ++m_writes;
            return connection.send(message.createErrorReply(QDBusError::PropertyReadOnly, QStringLiteral("no")));
        }
        if (message.member() != QLatin1String("GetAll"))
            return false;
        const bool root = message.arguments().value(0) == QLatin1String("org.mpris.MediaPlayer2");
        return connection.send(
            message.createReply(root ? QVariantMap{{QStringLiteral("Identity"), m_id}} : properties()));
    }

private:
    static QString statusOf(bool playing)
    {
        return playing ? QStringLiteral("Playing") : QStringLiteral("Paused");
    }
    [[nodiscard]] QVariantMap properties() const
    {
        QVariantMap properties = m_more;
        properties.insert(QStringLiteral("PlaybackStatus"), m_status);
        return properties;
    }

    QDBusConnection m_bus;
    QString m_id;
    QString m_status;
    QVariantMap m_more;
    int m_writes = 0;
    bool m_registered = false;
};
