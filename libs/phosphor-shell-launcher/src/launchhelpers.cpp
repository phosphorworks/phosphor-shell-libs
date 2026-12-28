// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "launchhelpers_p.h"

#include <PhosphorDesktopLaunch/ExecLine.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QVariantMap>

#include <algorithm>

namespace {
Q_LOGGING_CATEGORY(lcLaunch, "phosphor.launcher.launch")
} // namespace

namespace PhosphorShellLauncher::Private {

using namespace PhosphorDesktopLaunch;

LaunchContext launchContext(const LaunchOptions& options)
{
    return {.variables = QProcessEnvironment::systemEnvironment(),
            .home = QDir::currentPath(),
            .terminalCommand = options.terminalCommand,
            .removedVariables = options.removedVariables};
}

std::expected<LaunchPlan, QString> planFor(const DesktopEntry& entry, const LaunchContext& context)
{
    const auto command = readExec(entry.exec,
                                  {.name = entry.name,
                                   .icon = entry.icon,
                                   .location = entry.filePath,
                                   .documents = {},
                                   .hasOnlyPlainValues = entry.terminal && !startsEachWord(context)});
    if (!command) {
        return std::unexpected(command.error());
    }
    if (!command->fault.isEmpty()) {
        qCWarning(lcLaunch) << entry.filePath << "breaks the Desktop Entry Specification:" << command->fault;
    }
    auto plan = makePlan({.command = command->arguments,
                          .workingFolder = entry.path,
                          .isInTerminal = entry.terminal,
                          .origin = Origin::Installed},
                         context);
    if (!plan) {
        return std::unexpected(plan.error().reason);
    }
    return *plan;
}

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

std::expected<void, QString> activateOverBus(const DesktopEntry& entry, const QString& activationToken)
{
    const QString name = busNameOf(entry.filePath);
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
    QDBusMessage message = QDBusMessage::createMethodCall(name, path, QStringLiteral("org.freedesktop.Application"),
                                                          QStringLiteral("Activate"));
    QVariantMap platformData;
    if (!activationToken.isEmpty()) {
        platformData.insert(QStringLiteral("activation-token"), activationToken);
        platformData.insert(QStringLiteral("desktop-startup-id"), activationToken);
    }
    message << platformData;
    // The answer comes when the app runs, so nothing waits for it.
    auto* const answer = new QDBusPendingCallWatcher(bus.asyncCall(message), QCoreApplication::instance());
    QObject::connect(answer, &QDBusPendingCallWatcher::finished, answer, [answer, name] {
        if (const QDBusPendingReply<> reply = *answer; reply.isError()) {
            qCWarning(lcLaunch) << "cannot start" << name << "over D-Bus:" << reply.error().message();
        }
        answer->deleteLater();
    });
    return {};
}

} // namespace PhosphorShellLauncher::Private
