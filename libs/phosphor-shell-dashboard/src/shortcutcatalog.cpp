// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "shortcutcatalog.h"

#include <PhosphorProtocol/ServiceConstants.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <utility>

Q_LOGGING_CATEGORY(lcShortcutCatalog, "phosphordashboard.shortcuts")

namespace PhosphorShellDashboard {
namespace {
using PhosphorProtocol::Service::Name;
using PhosphorProtocol::Service::ObjectPath;
constexpr QLatin1String KeyTriggers("triggers");

bool parseValidatedRows(const QString& json, QVariantList& outRows)
{
    outRows.clear();
    const auto document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isArray()) {
        return false;
    }
    const QJsonArray array = document.array();
    outRows.reserve(array.size());
    QSet<QString> ids;
    ids.reserve(array.size());
    for (const auto& value : array) {
        if (!value.isObject()) {
            outRows.clear();
            return false;
        }
        const QJsonObject obj = value.toObject();
        const QString id = obj.value(QLatin1String("id")).toString();
        const QJsonValue triggersVal = obj.value(KeyTriggers);
        if (id.isEmpty() || ids.contains(id) || !triggersVal.isArray()) {
            outRows.clear();
            return false;
        }
        ids.insert(id);

        const QJsonArray triggersArr = triggersVal.toArray();
        QStringList triggers;
        triggers.reserve(triggersArr.size());
        for (const auto& trigger : triggersArr) {
            if (!trigger.isString()) {
                outRows.clear();
                return false;
            }
            triggers.append(trigger.toString());
        }

        QVariantMap row = obj.toVariantMap();
        row.insert(KeyTriggers, std::move(triggers));
        outRows.append(std::move(row));
    }
    return true;
}
} // namespace

ShortcutCatalog::ShortcutCatalog(QObject* parent)
    : QObject(parent)
    , m_watcher(
          new QDBusServiceWatcher(Name, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange, this))
{
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString&, const QString&, const QString& owner) {
                setOwner(owner);
            });
    QDBusConnection::sessionBus().connect(Name, ObjectPath, PhosphorProtocol::Service::Interface::Control,
                                          QStringLiteral("shortcutsChanged"), this, SLOT(refresh()));
    retry();
}

ShortcutCatalog::~ShortcutCatalog() = default;

bool ShortcutCatalog::isAvailable() const
{
    return m_available;
}
QVariantList ShortcutCatalog::rows() const
{
    return m_rows;
}

void ShortcutCatalog::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    Q_EMIT loadingChanged();
}

void ShortcutCatalog::setError(const QString& error)
{
    if (m_error == error)
        return;
    m_error = error;
    Q_EMIT errorChanged();
}

void ShortcutCatalog::setOwner(const QString& owner)
{
    // An owner replacement can leave available=true. It must still discard
    // the former daemon's bindings and invalidate every outstanding reply.
    const auto generation = ++m_generation;
    const bool available = !owner.isEmpty();
    const auto error = available
        ? QString()
        : QCoreApplication::translate("PhosphorShellDashboard", "The shortcut service could not be reached.");
    const bool availabilityChanged = m_available != available;
    const bool rowsDiffer = !m_rows.isEmpty();
    const bool loadingDiffers = m_loading != available;
    const bool errorDiffers = m_error != error;
    m_owner = owner;
    m_rows.clear();
    m_available = available;
    m_loading = available;
    m_error = error;
    const QPointer<ShortcutCatalog> self(this);
    if (availabilityChanged)
        Q_EMIT availableChanged();
    if (self && rowsDiffer)
        Q_EMIT rowsChanged();
    if (self && loadingDiffers)
        Q_EMIT loadingChanged();
    if (self && errorDiffers)
        Q_EMIT errorChanged();
    if (self && available && generation == m_generation)
        refresh();
}

void ShortcutCatalog::finishRequest(quint64 generation, const QVariantList& rows, const QString& error)
{
    if (generation != m_generation)
        return;
    const bool rowsDiffer = m_rows != rows;
    const bool loadingDiffers = m_loading;
    const bool errorDiffers = m_error != error;
    m_rows = rows;
    m_loading = false;
    m_error = error;
    // Notify only after committing the complete response. A rowsChanged
    // handler may start another fetch, whose loading state must survive.
    const QPointer<ShortcutCatalog> self(this);
    if (rowsDiffer)
        Q_EMIT rowsChanged();
    if (self && loadingDiffers)
        Q_EMIT loadingChanged();
    if (self && errorDiffers)
        Q_EMIT errorChanged();
}

void ShortcutCatalog::retry()
{
    const auto generation = ++m_generation;
    setLoading(true);
    setError({});
    if (generation != m_generation)
        return;
    // Resolve without activation, including on explicit retry. This cannot
    // launch an installed daemon when a nested shell or test has none.
    auto message =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    message.setArguments({Name});
    message.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (generation != m_generation)
            return;
        const QDBusPendingReply<QString> reply = *call;
        setOwner(reply.isError() ? QString() : reply.value());
    });
}

void ShortcutCatalog::refresh()
{
    if (m_owner.isEmpty()) {
        retry();
        return;
    }
    const auto generation = ++m_generation;
    setLoading(true);
    setError({});
    if (generation != m_generation)
        return;
    // Address the unique owner so a delayed call cannot silently reach its
    // replacement under the same well-known name.
    auto message = QDBusMessage::createMethodCall(m_owner, ObjectPath, PhosphorProtocol::Service::Interface::Control,
                                                  QStringLiteral("getShortcutsJson"));
    message.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (generation != m_generation)
            return;
        const QDBusPendingReply<QString> reply = *call;
        if (reply.isError()) {
            qCDebug(lcShortcutCatalog) << "getShortcutsJson:" << reply.error().message();
            finishRequest(generation, {},
                          QCoreApplication::translate("PhosphorShellDashboard",
                                                      "Your shortcuts could not be loaded. Try again."));
        } else {
            QVariantList parsed;
            if (!parseValidatedRows(reply.value(), parsed)) {
                finishRequest(generation, {},
                              QCoreApplication::translate("PhosphorShellDashboard",
                                                          "The shortcut service returned an invalid catalog."));
            } else {
                finishRequest(generation, parsed, {});
            }
        }
    });
}

QVariantList ShortcutCatalog::parseRows(const QString& json)
{
    QVariantList rows;
    const auto document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isArray()) {
        return rows;
    }
    const QJsonArray array = document.array();
    rows.reserve(array.size());
    for (const auto& value : array) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject obj = value.toObject();
        QVariantMap row = obj.toVariantMap();
        row.insert(KeyTriggers, row.value(KeyTriggers).toStringList());
        rows.append(std::move(row));
    }
    return rows;
}
} // namespace PhosphorShellDashboard
