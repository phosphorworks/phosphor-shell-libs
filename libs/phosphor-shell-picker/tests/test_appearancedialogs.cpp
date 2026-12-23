// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The questions of the Appearance window have the shade of the design behind
// them, in the dark and in the light mode.

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <memory>

namespace {
const QByteArray scene = R"QML(
import QtQuick
import QtQuick.Controls.Basic
import Phosphor.Picker
import Phosphor.Theme
import Phosphor.Widgets

ApplicationWindow {
    id: root

    readonly property Item overlay: Overlay.overlay

    function applyPreset(name: string): bool {
        return AppearanceStore.applyPreset(name);
    }
    function ask(kind: string) {
        dialogs.show(kind, {
            name: "Sample"
        });
    }

    width: 800
    height: 600

    ThemeSync {}
    AppearanceDialogs {
        id: dialogs

        parent: root.contentItem
        controller: QtObject {
            property bool closePending: false

            function keepEditing() {
            }
        }
    }
}
)QML";

void collectShades(const QQuickItem* parent, QList<const QQuickItem*>& shades)
{
    const QList<QQuickItem*> children = parent->childItems();
    for (const QQuickItem* const child : children) {
        if (child->objectName() == QLatin1String("appearanceShade")) {
            shades.append(child);
        }
        collectShades(child, shades);
    }
}
} // namespace

class TestAppearanceDialogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void eachQuestionHasTheShadeOfTheDesign_data()
    {
        QTest::addColumn<QString>("preset");
        QTest::addColumn<QColor>("shade");
        QTest::newRow("dark") << QStringLiteral("phosphor") << QColor(0, 0, 0, 0x80);
        QTest::newRow("light") << QStringLiteral("paper") << QColor(0x0b, 0x17, 0x30, 0x33);
    }

    void eachQuestionHasTheShadeOfTheDesign()
    {
        QFETCH(QString, preset);
        QFETCH(QColor, shade);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(scene, QUrl());
        const std::unique_ptr<QObject> root(component.create());
        auto* const window = qobject_cast<QQuickWindow*>(root.get());
        QVERIFY2(window != nullptr, qPrintable(component.errorString()));
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        bool applied = false;
        QVERIFY(QMetaObject::invokeMethod(window, "applyPreset", Q_RETURN_ARG(bool, applied), Q_ARG(QString, preset)));
        QVERIFY(applied);

        const auto* const overlay = window->property("overlay").value<QQuickItem*>();
        QVERIFY(overlay != nullptr);
        for (const QString& question : {QStringLiteral("save"), QStringLiteral("close"), QStringLiteral("delete")}) {
            QVERIFY(QMetaObject::invokeMethod(window, "ask", Q_ARG(QString, question)));
            QList<const QQuickItem*> shades;
            collectShades(overlay, shades);
            QCOMPARE(shades.size(), 1);
            QTRY_COMPARE(shades.first()->property("color").value<QColor>(), shade);
            QTRY_COMPARE(shades.first()->opacity(), 1.0);
            QVERIFY(shades.first()->isVisible());
            QCOMPARE(shades.first()->size(), QSizeF(window->size()));
        }
    }
};

QTEST_MAIN(TestAppearanceDialogs)
#include "test_appearancedialogs.moc"
