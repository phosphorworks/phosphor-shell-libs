// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Loads the installed SHARED module Phosphor.Theme from the QML import
// directory that the first argument names, and uses each of its C++ types. The
// program links no module, so only the plugin can register them.

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QUrl>

#include <cstdio>
#include <memory>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    const QStringList arguments = app.arguments();
    if (arguments.size() != 2) {
        std::fprintf(stderr, "usage: shared_theme_plugin <QML import directory>\n");
        return 1;
    }

    QQmlEngine engine;
    engine.addImportPath(arguments.at(1));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(THEME_TYPES_QML)));
    std::unique_ptr<QObject> root(component.create());
    if (!root) {
        std::fprintf(stderr, "ThemeTypes.qml: %s\n", qPrintable(component.errorString()));
        return 1;
    }
    if (!root->property("work").toBool()) {
        std::fprintf(stderr, "ThemeTypes.qml: a C++ type of Phosphor.Theme does not work\n");
        return 1;
    }
    std::printf("loaded the shared Phosphor.Theme from %s\n", qPrintable(arguments.at(1)));
    return 0;
}
