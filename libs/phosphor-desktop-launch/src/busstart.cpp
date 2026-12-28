// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorDesktopLaunch/BusStart.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QVariantMap>

#include <algorithm>

namespace {
Q_LOGGING_CATEGORY(lcBusStart, "phosphor.desktoplaunch.bus")
} // namespace

namespace PhosphorDesktopLaunch {

namespace {

/// The bus itself answers at once, also when an app hangs.
constexpr int kBusWaitMs = 2000;

QDBusMessage askBus(const QString& method, const QVariantList& arguments = {})
{
    const QString bus = QStringLiteral("org.freedesktop.DBus");
    QDBusMessage message = QDBusMessage::createMethodCall(bus, QStringLiteral("/org/freedesktop/DBus"), bus, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, kBusWaitMs);
}

/// Calls a method of `org.freedesktop.Application`. The data about the start is
/// its last argument.
std::expected<void, QString> callApp(const QString& name, const QString& method, QVariantList arguments,
                                     const QString& activationToken, QObject* owner)
{
    if (name.isEmpty()) {
        return std::unexpected(QStringLiteral("The app has no command and no D-Bus name"));
    }
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return std::unexpected(QStringLiteral("The app has only a D-Bus name, and there is no session bus"));
    }
    // The specification gives the path: "org.example.My-App" has the object
    // "/org/example/My_App".
    QString path = u'/' + name;
    path.replace(u'.', u'/').replace(u'-', u'_');
    QVariantMap platformData;
    if (!activationToken.isEmpty()) {
        platformData.insert(QStringLiteral("activation-token"), activationToken);
        platformData.insert(QStringLiteral("desktop-startup-id"), activationToken);
    }
    arguments.append(platformData);
    QDBusMessage message =
        QDBusMessage::createMethodCall(name, path, QStringLiteral("org.freedesktop.Application"), method);
    message.setArguments(arguments);
    auto* const answer = new QDBusPendingCallWatcher(bus.asyncCall(message), owner);
    QObject::connect(answer, &QDBusPendingCallWatcher::finished, answer, [answer, name] {
        if (const QDBusPendingReply<> reply = *answer; reply.isError()) {
            qCWarning(lcBusStart) << "cannot start" << name << "over D-Bus:" << reply.error().message();
        }
        answer->deleteLater();
    });
    return {};
}

} // namespace

QString busNameOf(const QString& filePath)
{
    const QString name = QFileInfo(filePath).completeBaseName();
    const QStringList parts = name.split(u'.');
    const auto isPart = [](const QString& part) {
        return !part.isEmpty() && !(part[0] >= u'0' && part[0] <= u'9') && std::ranges::all_of(part, [](QChar c) {
            return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_'
                || c == u'-';
        });
    };
    return parts.size() > 1 && std::ranges::all_of(parts, isPart) ? name : QString();
}

bool isOnTheBus(const QString& name)
{
    if (const QDBusReply<bool> runs = askBus(QStringLiteral("NameHasOwner"), {name}); runs.isValid() && runs.value()) {
        return true;
    }
    const QDBusReply<QStringList> names = askBus(QStringLiteral("ListActivatableNames"));
    return names.isValid() && names.value().contains(name);
}

std::expected<void, QString> activateOverBus(const QString& name, const QString& activationToken, QObject* owner)
{
    return callApp(name, QStringLiteral("Activate"), {}, activationToken, owner);
}

std::expected<void, QString> openOverBus(const QString& name, const QStringList& documents,
                                         const QString& activationToken, QObject* owner)
{
    return callApp(name, QStringLiteral("Open"), {documents}, activationToken, owner);
}

} // namespace PhosphorDesktopLaunch
