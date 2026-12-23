// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// phosphor-osd-demo entry point.
//
// QGuiApplication + QQmlApplicationEngine + an IpcRouter so the
// display can be driven from a terminal (`<app>ctl call osd.show
// --arg kind=volume --arg value=62`).

#include "registerbartypes.h"

#include <PhosphorIpc/IpcEngine.h>
#include <PhosphorIpc/IpcRouter.h>

#include <QGuiApplication>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QString>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Phosphor"));
    QCoreApplication::setApplicationName(QStringLiteral("phosphor-osd-demo"));

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    registerBarTypes();

    // IPC router so `<app>ctl call osd.show ...` reaches the display.
    // Socket: $PHOSPHOR_OSD_DEMO_SOCKET (the variable phosphor-ipc gives the
    // app phosphor-osd-demo), else a CMake-injected per-build path. The name
    // PHOSPHOR_SOCKET belongs to the compositor.
    PhosphorIpc::IpcRouter router;
    QString socketPath = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PHOSPHOR_OSD_DEMO_SOCKET"));
#ifdef PHOSPHOR_OSD_DEMO_SOCKET
    if (socketPath.isEmpty()) {
        socketPath = QStringLiteral(PHOSPHOR_OSD_DEMO_SOCKET);
    }
#endif
    if (!router.start(socketPath)) {
        qWarning(
            "phosphor-osd-demo: IPC router failed to start on '%s' (see preceding log); "
            "the in-window buttons still work",
            qPrintable(socketPath.isEmpty() ? QStringLiteral("<no path>") : socketPath));
    }

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("ipcSocketPath"), router.socketPath());
    PhosphorIpc::IpcEngine::install(&engine, &router);

    engine.loadFromModule(QStringLiteral("Phosphor.OsdDemo"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    return app.exec();
}
