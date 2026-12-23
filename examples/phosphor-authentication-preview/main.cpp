// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <PhosphorIpc/IpcEngine.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorTheme/AppearanceStore.h>

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Phosphor"));
    QCoreApplication::setApplicationName(QStringLiteral("phosphor-authentication-preview"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Preview-only authentication fixture. No Polkit or PAM access."));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("socket"), QStringLiteral("Preview IPC socket."), QStringLiteral("path")});
    parser.addOption({QStringLiteral("example"), QStringLiteral("file, software, accounts, code, background, or long."),
                      QStringLiteral("name"), QStringLiteral("file")});
    parser.addOption({QStringLiteral("state"),
                      QStringLiteral("ready, error, checking, success, cancel, or unavailable."),
                      QStringLiteral("name"), QStringLiteral("ready")});
    parser.addOption({QStringLiteral("appearance"),
                      QStringLiteral("Show the colors of this appearance file. The default is the default appearance."),
                      QStringLiteral("path")});
    parser.addOption({QStringLiteral("windowed"), QStringLiteral("Open a resizable window instead of fullscreen.")});
    parser.process(app);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setDefaultAlphaBuffer(true);

    QString socketPath = parser.value(QStringLiteral("socket"));
    if (socketPath.isEmpty()) {
        socketPath = qEnvironmentVariable("PHOSPHOR_AUTHENTICATION_PREVIEW_SOCKET");
    }
    if (socketPath.isEmpty()) {
        socketPath = QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation))
                         .filePath(QStringLiteral("phosphor-authentication-preview.sock"));
    }
    PhosphorIpc::IpcRouter router;
    if (!router.start(socketPath)) {
        qWarning("Authentication preview could not start its IPC socket.");
        return 1;
    }

    QVariantMap appearance;
    if (parser.isSet(QStringLiteral("appearance"))) {
        const QString path = parser.value(QStringLiteral("appearance"));
        // The store takes the default appearance for a file that it cannot read, so the file is checked here.
        QFile file(path);
        if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)
            || !QJsonDocument::fromJson(file.readAll()).isObject()) {
            qWarning("The appearance file is not a JSON file that the preview can read.");
            return 1;
        }
        appearance = PhosphorTheme::AppearanceStore::effectiveValues(path);
    }

    QQmlApplicationEngine engine;
    PhosphorIpc::IpcEngine::install(&engine, &router);
    engine.setInitialProperties({{QStringLiteral("initialExample"), parser.value(QStringLiteral("example"))},
                                 {QStringLiteral("initialState"), parser.value(QStringLiteral("state"))},
                                 {QStringLiteral("appearance"), appearance},
                                 {QStringLiteral("windowed"), parser.isSet(QStringLiteral("windowed"))}});
    engine.loadFromModule(QStringLiteral("Phosphor.AuthenticationPreview"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    return app.exec();
}
