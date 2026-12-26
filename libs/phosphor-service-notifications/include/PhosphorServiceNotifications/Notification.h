// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNotifications/phosphorservicenotifications_export.h>

#include <PhosphorServiceNotifications/NotificationStore.h>

#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>

namespace PhosphorServiceNotifications {

class NotificationServer;

/**
 * @brief Thin QObject boundary adapter over one notification slot in
 * `NotificationStore`.
 *
 * Owned by `NotificationServer` and materialized lazily when a QObject consumer
 * connects to `NotificationServer::notificationAdded`, calls
 * `NotificationServer::notifications()`, or reads `NotificationModel::NotificationRole`.
 * All fields live in the server's dense hot/cold tables. This adapter holds
 * only a generational handle and delegates every read safely.
 */
class PHOSPHORSERVICENOTIFICATIONS_EXPORT Notification : public QObject
{
    Q_OBJECT
    Q_PROPERTY(uint id READ id CONSTANT)
    Q_PROPERTY(QString appName READ appName NOTIFY changed)
    Q_PROPERTY(QString appIcon READ appIcon NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString body READ body NOTIFY changed)
    Q_PROPERTY(QStringList actions READ actions NOTIFY changed)
    Q_PROPERTY(Urgency urgency READ urgency NOTIFY changed)
    Q_PROPERTY(QString category READ category NOTIFY changed)
    Q_PROPERTY(QString desktopEntry READ desktopEntry NOTIFY changed)
    Q_PROPERTY(QImage image READ image NOTIFY changed)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY changed)
    Q_PROPERTY(bool resident READ resident NOTIFY changed)
    Q_PROPERTY(bool transient READ transient NOTIFY changed)
    Q_PROPERTY(bool suppressSound READ suppressSound NOTIFY changed)
    Q_PROPERTY(int value READ value NOTIFY changed)
    Q_PROPERTY(int expireTimeout READ expireTimeout NOTIFY changed)
    Q_PROPERTY(QDateTime timestamp READ timestamp NOTIFY changed)
    Q_PROPERTY(QVariantMap hints READ hints NOTIFY changed)

public:
    /// Spec urgency levels (the `urgency` hint, a byte).
    enum Urgency {
        Low = 0,
        Normal = 1,
        Critical = 2,
    };
    Q_ENUM(Urgency)

    [[nodiscard]] uint id() const;
    [[nodiscard]] NotificationHandle handle() const noexcept;
    [[nodiscard]] QString appName() const;
    [[nodiscard]] QString appIcon() const;
    [[nodiscard]] QString summary() const;
    [[nodiscard]] QString body() const;
    [[nodiscard]] QStringList actions() const;
    [[nodiscard]] Urgency urgency() const;
    [[nodiscard]] QString category() const;
    [[nodiscard]] QString desktopEntry() const;
    [[nodiscard]] QImage image() const;
    [[nodiscard]] bool hasImage() const;
    [[nodiscard]] bool resident() const;
    [[nodiscard]] bool transient() const;
    [[nodiscard]] bool suppressSound() const;
    /// The `value` hint (a progress percentage by convention), or -1 when absent.
    /// Stored as sent; the server does not clamp it.
    [[nodiscard]] int value() const;
    /// The raw `expire_timeout` from `Notify` (-1 server-default, 0 never, >0 ms).
    [[nodiscard]] int expireTimeout() const;
    /// When the notification was first received (does not move on replace).
    [[nodiscard]] QDateTime timestamp() const;
    [[nodiscard]] QVariantMap hints() const;
    /// The unique bus name of the program that sent it. The bus gives this name, and the program cannot choose it. It
    /// is empty for a call without a bus.
    [[nodiscard]] QString sender() const;

Q_SIGNALS:
    /// Emitted once per `replaces_id` update: the server re-applies the full
    /// field set in place (a replacing Notify re-specifies the notification, so
    /// this fires even if the new values happen to match the old).
    void changed();

private:
    Q_DISABLE_COPY_MOVE(Notification)
    friend class NotificationServer;

    Notification(const NotificationStore* store, NotificationHandle handle, uint32_t id, QObject* parent = nullptr);
    void detach() noexcept;

    const NotificationStore* m_store = nullptr;
    NotificationHandle m_handle{};
    uint32_t m_id = 0;
};

} // namespace PhosphorServiceNotifications
