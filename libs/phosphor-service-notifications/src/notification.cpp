// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNotifications/Notification.h>

namespace PhosphorServiceNotifications {

Notification::Notification(const NotificationStore* store, NotificationHandle handle, uint32_t id, QObject* parent)
    : QObject(parent)
    , m_store(store)
    , m_handle(handle)
    , m_id(id)
{
}

void Notification::detach() noexcept
{
    m_store = nullptr;
    m_handle = {};
}

uint Notification::id() const
{
    return m_id;
}

NotificationHandle Notification::handle() const noexcept
{
    return m_handle;
}

QString Notification::appName() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->appName : QString();
}

QString Notification::appIcon() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->appIcon : QString();
}

QString Notification::summary() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->summary : QString();
}

QString Notification::body() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->body : QString();
}

QStringList Notification::actions() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->actions : QStringList();
}

Notification::Urgency Notification::urgency() const
{
    if (!m_store)
        return Normal;
    return static_cast<Urgency>(m_store->urgency(m_handle));
}

QString Notification::category() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->category : QString();
}

QString Notification::desktopEntry() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->desktopEntry : QString();
}

QString Notification::sender() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->sender : QString();
}

QImage Notification::image() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->image : QImage();
}

bool Notification::hasImage() const
{
    return m_store && m_store->hasImage(m_handle);
}

bool Notification::resident() const
{
    return m_store && m_store->isResident(m_handle);
}

bool Notification::transient() const
{
    return m_store && m_store->isTransient(m_handle);
}

bool Notification::suppressSound() const
{
    return m_store && m_store->isSuppressSound(m_handle);
}

int Notification::value() const
{
    return m_store ? m_store->value(m_handle) : -1;
}

int Notification::expireTimeout() const
{
    return m_store ? m_store->expireTimeout(m_handle) : -1;
}

QDateTime Notification::timestamp() const
{
    if (!m_store || !m_store->isReadable(m_handle))
        return {};
    return QDateTime::fromMSecsSinceEpoch(m_store->timestampMs(m_handle));
}

QVariantMap Notification::hints() const
{
    const NotificationCold* c = m_store ? m_store->cold(m_handle) : nullptr;
    return c ? c->hints : QVariantMap();
}

} // namespace PhosphorServiceNotifications
