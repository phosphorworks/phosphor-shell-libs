// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// phosphor-theme-demo, entry point.
//
// Boots a QGuiApplication + QQmlApplicationEngine, points the
// PaletteStore singleton at the default palette JSON path (if one
// exists), and loads Main.qml.

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorTheme/PaletteStore.h>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QString>

namespace {

// XDG-conformant default. Edit this file (or copy a matugen output to
// it) and the demo retints in under 100 ms: that is the hot-reload check.
QString defaultPalettePath()
{
    return QDir(PhosphorPaths::appDataDir()).filePath(QStringLiteral("palettes/current.json"));
}

} // namespace

int main(int argc, char* argv[])
{
    // The CLI and the demo share one folder of the suite, so --apply drives a
    // running demo.
    PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphor-theme"));
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Phosphor"));
    QCoreApplication::setApplicationName(QStringLiteral("phosphor"));

    // Pin QtQuick.Controls to the Basic style. The demo themes every surface
    // through Theme.* tokens directly, so Basic keeps system widget chrome out
    // of the token-driven retint path.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QQmlApplicationEngine engine;

    // Touch the singleton through the engine so Theme.qml resolves
    // PaletteStore correctly. This also surfaces load errors at boot.
    // If the user has a palette JSON but it's malformed, the demo's
    // status bar shows the error. The alternative would be silently
    // falling back to defaults.
    auto* store = engine.singletonInstance<PhosphorTheme::PaletteStore*>(QStringLiteral("Phosphor.Theme"),
                                                                         QStringLiteral("PaletteStore"));
    if (store) {
        const auto path = defaultPalettePath();
        if (QFile::exists(path)) {
            store->loadFromFile(path);
        }
        QObject::connect(
            store, &PhosphorTheme::PaletteStore::loadError, &app, [](const QString& path, const QString& reason) {
                qWarning().noquote() << QStringLiteral("phosphor-theme: failed to load %1, %2").arg(path, reason);
            });
    }

    engine.loadFromModule(QStringLiteral("Phosphor.ThemeDemo"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    return app.exec();
}
