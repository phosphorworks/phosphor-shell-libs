// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNotifications/phosphorservicenotifications_export.h>

#include <PhosphorServiceNotifications/Notification.h>
#include <PhosphorServiceNotifications/NotificationServer.h>
#include <PhosphorServiceNotifications/NotificationStore.h>

#include <QAbstractListModel>

#include <cstdint>
#include <vector>

namespace PhosphorServiceNotifications {

/// List model over a `NotificationServer`'s live notifications. Bind `server`,
/// then drive a `ListView` / `Repeater` off the rows. Rows mirror the server's
/// ascending-id order using generational `NotificationHandle` entries and read
/// scalar and metadata fields directly from `NotificationStore` without per-row
/// signal connections.
class PHOSPHORSERVICENOTIFICATIONS_EXPORT NotificationModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NotificationModel)
    Q_PROPERTY(
        PhosphorServiceNotifications::NotificationServer* server READ server WRITE setServer NOTIFY serverChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        NotificationRole = Qt::UserRole + 1,
        IdRole,
        AppNameRole,
        AppIconRole,
        SummaryRole,
        BodyRole,
        ActionsRole,
        UrgencyRole,
        CategoryRole,
        DesktopEntryRole,
        ImageRole,
        HasImageRole,
        ResidentRole,
        TransientRole,
        SuppressSoundRole,
        ValueRole,
        ExpireTimeoutRole,
        TimestampRole,
    };
    Q_ENUM(Roles)

    explicit NotificationModel(QObject* parent = nullptr);
    ~NotificationModel() override;

    [[nodiscard]] NotificationServer* server() const;
    void setServer(NotificationServer* server);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void serverChanged();
    void countChanged();

private:
    friend class NotificationServer;

    void handleInserted(uint32_t id, NotificationHandle handle, uint32_t hintIndex);
    void handleUpdated(NotificationHandle handle, uint32_t hintIndex);
    void handleRemoved(NotificationHandle handle, uint32_t hintIndex);
    void handleServerDestroyed();

    NotificationServer* m_server = nullptr;
    const NotificationStore* m_store = nullptr;
    std::vector<NotificationHandle> m_rows;
};

} // namespace PhosphorServiceNotifications
