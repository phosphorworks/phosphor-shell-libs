// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "shortcutcatalog.h"

#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcReconnectingClient.h>
#include <PhosphorIpc/IpcRouter.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QSet>
#include <QStringList>

#include <utility>

Q_LOGGING_CATEGORY(lcShortcutCatalog, "phosphordashboard.shortcuts")

namespace PhosphorShellDashboard {
namespace {
constexpr QLatin1StringView Target("placement");
constexpr QLatin1StringView ShortcutsChanged("shortcutsChanged");

QString unreachable()
{
    return QCoreApplication::translate("PhosphorShellDashboard", "The shortcut service could not be reached.");
}
} // namespace

ShortcutCatalog::ShortcutCatalog(QObject* parent)
    : QObject(parent)
{
    const QString path = PhosphorIpc::IpcRouter::displaySocketPathForApp(QStringLiteral("phosphor-placement"));
    if (path.isEmpty()) {
        m_error = unreachable();
        return;
    }
    m_client = std::make_unique<PhosphorIpc::IpcReconnectingClient>(path);
    m_client->subscribe(QString(Target), QString(ShortcutsChanged));
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, [this] {
        // It can be another host now, so the rows of the one before are wrong.
        ++m_generation;
        publish({.rows = {}, .available = true, .loading = true, .error = {}});
        refresh();
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this] {
        ++m_generation;
        publish({.rows = {}, .available = false, .loading = false, .error = unreachable()});
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::eventReceived, this, &ShortcutCatalog::refresh);
    m_loading = true;
    m_client->start();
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

std::optional<QVariantList> ShortcutCatalog::readRows(const QJsonValue& answer)
{
    if (!answer.isArray()) {
        return std::nullopt;
    }
    const QJsonArray array = answer.toArray();
    QVariantList rows;
    rows.reserve(array.size());
    QSet<QString> ids;
    ids.reserve(array.size());
    for (const QJsonValue& value : array) {
        const QString id = value[QLatin1StringView("id")].toString();
        const QJsonValue sequences = value[QLatin1StringView("sequences")];
        if (id.isEmpty() || ids.contains(id) || !sequences.isArray()) {
            return std::nullopt;
        }
        ids.insert(id);
        QStringList triggers;
        const QJsonArray list = sequences.toArray();
        triggers.reserve(list.size());
        for (const QJsonValue& sequence : list) {
            if (!sequence.isString()) {
                return std::nullopt;
            }
            triggers.append(sequence.toString());
        }
        const auto text = [&value](QLatin1StringView key) {
            return value[key].toString();
        };
        rows.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), text(QLatin1StringView("label"))},
            {QStringLiteral("description"), text(QLatin1StringView("description"))},
            {QStringLiteral("templatesDescription"), text(QLatin1StringView("templateDescription"))},
            {QStringLiteral("category"), text(QLatin1StringView("group"))},
            {QStringLiteral("mode"), text(QLatin1StringView("mode"))},
            {QStringLiteral("assigned"), !triggers.isEmpty()},
            {QStringLiteral("triggers"), triggers},
        });
    }
    return rows;
}

void ShortcutCatalog::publish(const State& state)
{
    // All of it is in place before the first signal. A handler can start another read, and its state must stay.
    const bool availableDiffers = std::exchange(m_available, state.available) != state.available;
    const bool rowsDiffer = m_rows != state.rows;
    m_rows = state.rows;
    const bool loadingDiffers = std::exchange(m_loading, state.loading) != state.loading;
    const bool errorDiffers = m_error != state.error;
    m_error = state.error;
    if (availableDiffers) {
        Q_EMIT availableChanged();
    }
    if (rowsDiffer) {
        Q_EMIT rowsChanged();
    }
    if (loadingDiffers) {
        Q_EMIT loadingChanged();
    }
    if (errorDiffers) {
        Q_EMIT errorChanged();
    }
}

void ShortcutCatalog::retry()
{
    if (m_available) {
        refresh();
        return;
    }
    if (!m_client) {
        return;
    }
    // The client also connects on its own. This tells the result of one more try now.
    ++m_generation;
    m_client->stop();
    publish({.rows = {}, .available = false, .loading = true, .error = {}});
    m_client->start();
}

void ShortcutCatalog::refresh()
{
    if (!m_available) {
        retry();
        return;
    }
    const quint64 generation = ++m_generation;
    publish({.rows = m_rows, .available = true, .loading = true, .error = {}});
    if (generation != m_generation) {
        return;
    }
    m_client->call(QString(Target), QStringLiteral("shortcuts"), {},
                   [this, generation](const PhosphorIpc::IpcReply& reply) {
                       if (generation != m_generation) {
                           return;
                       }
                       State state{.rows = {}, .available = true, .loading = false, .error = {}};
                       if (reply.isError()) {
                           qCDebug(lcShortcutCatalog) << "shortcuts:" << reply.errorCode << reply.errorMessage;
                           state.error = QCoreApplication::translate("PhosphorShellDashboard",
                                                                     "Your shortcuts could not be loaded. Try again.");
                       } else if (const auto rows = readRows(reply.result)) {
                           state.rows = *rows;
                       } else {
                           state.error = QCoreApplication::translate(
                               "PhosphorShellDashboard", "The shortcut service returned an invalid catalog.");
                       }
                       publish(state);
                   });
}

} // namespace PhosphorShellDashboard
