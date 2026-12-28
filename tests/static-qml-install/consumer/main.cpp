// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Checks that each static QML module of phosphor-shell-libs is linked into this
// program, registers the Phosphor.Service.* modules as a shell does, then
// creates main.qml, which imports each static module. Exits 0 when all of it
// works.

#include <PhosphorShell/QmlRegistration.h>
#include <PhosphorServiceBluetooth/QmlRegistration.h>
#include <PhosphorServiceBrightness/QmlRegistration.h>
#include <PhosphorServiceClipboard/QmlRegistration.h>
#include <PhosphorServiceFiles/QmlRegistration.h>
#include <PhosphorServiceIconTheme/QmlRegistration.h>
#include <PhosphorServiceIdle/QmlRegistration.h>
#include <PhosphorServiceLock/QmlRegistration.h>
#include <PhosphorServiceMpris/QmlRegistration.h>
#include <PhosphorServiceNetwork/QmlRegistration.h>
#include <PhosphorServiceNightLight/QmlRegistration.h>
#include <PhosphorServiceNotifications/QmlRegistration.h>
#include <PhosphorServicePipeWire/QmlRegistration.h>
#include <PhosphorServicePolkit/QmlRegistration.h>
#include <PhosphorServiceSession/QmlRegistration.h>
#include <PhosphorServiceSni/QmlRegistration.h>
#include <PhosphorServiceUPower/QmlRegistration.h>
#include <PhosphorShellFilePicker/QmlRegistration.h>

#include <QGuiApplication>
#include <QJsonArray>
#include <QPluginLoader>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QStringList>
#include <QUrl>

#include <cstdio>
#include <memory>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);

    // The URIs of the QML plugins linked into the program.
    QStringList linked;
    const auto plugins = QPluginLoader::staticPlugins();
    for (const QStaticPlugin& plugin : plugins) {
        const QJsonArray uris = plugin.metaData().value(QLatin1String("uri")).toArray();
        for (const auto& uri : uris) {
            linked.append(uri.toString());
        }
    }
    const QStringList expected{
        QStringLiteral("Phosphor.Theme"),
        QStringLiteral("Phosphor.Popout"),
        QStringLiteral("Phosphor.Shell"),
        QStringLiteral("Phosphor.Widgets"),
        QStringLiteral("Phosphor.Notifications"),
        QStringLiteral("Phosphor.ControlCenter"),
        QStringLiteral("Phosphor.Launcher"),
        QStringLiteral("Phosphor.Bar"),
        QStringLiteral("Phosphor.Power"),
        QStringLiteral("Phosphor.Dashboard"),
        QStringLiteral("Phosphor.Picker"),
        QStringLiteral("Phosphor.Polkit"),
        QStringLiteral("Phosphor.Lock"),
        QStringLiteral("Phosphor.Desktop"),
        // The phosphor-libs and phosphor-components modules that surfaces link.
        QStringLiteral("org.phosphor.animation"),
        QStringLiteral("Phosphor.Design"),
    };
    bool ok = true;
    for (const QString& uri : expected) {
        if (!linked.contains(uri)) {
            std::fprintf(stderr, "no static plugin for %s is linked\n", qPrintable(uri));
            ok = false;
        }
    }
    if (!ok) {
        return 1;
    }

    // The modules that a shell registers at run time, which the QML of the
    // surfaces imports.
    PhosphorShell::registerQmlTypes();
    PhosphorServiceBluetooth::registerQmlTypes();
    PhosphorServiceBrightness::registerQmlTypes();
    PhosphorServiceClipboard::registerQmlTypes();
    PhosphorServiceFiles::registerQmlTypes();
    PhosphorServiceIconTheme::registerQmlTypes();
    PhosphorServiceIdle::registerQmlTypes();
    PhosphorServiceLock::registerQmlTypes();
    PhosphorServiceMpris::registerQmlTypes();
    PhosphorServiceNetwork::registerQmlTypes();
    PhosphorServiceNightLight::registerQmlTypes();
    PhosphorServiceNotifications::registerQmlTypes();
    PhosphorServicePipeWire::registerQmlTypes();
    PhosphorServicePolkit::registerQmlTypes();
    PhosphorServiceSession::registerQmlTypes();
    PhosphorServiceSni::registerQmlTypes();
    PhosphorServiceUPower::registerQmlTypes();
    PhosphorShellFilePicker::registerQmlTypes();

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(MAIN_QML)));
    std::unique_ptr<QObject> root(component.create());
    if (!root) {
        std::fprintf(stderr, "main.qml: %s\n", qPrintable(component.errorString()));
        return 1;
    }
    if (!root->property("typesWork").toBool()) {
        std::fprintf(stderr, "main.qml: a C++ type of Phosphor.Theme or Phosphor.Popout does not work\n");
        return 1;
    }
    std::printf("loaded %s\n", qPrintable(expected.join(QLatin1String(", "))));
    return 0;
}
