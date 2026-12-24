// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A color of the palette shows the pointer, and a disabled one does not.

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTest>

#include <memory>

namespace {
const QByteArray scene = R"QML(
import QtQuick
import Phosphor.Picker

Window {
    property alias on: swatches.enabled

    width: 200
    height: 60

    LookSwatches {
        id: swatches

        x: 10
        y: 10
        current: "blue"
        options: [
            {
                value: "blue",
                name: "Blue",
                color: "#3b82f6"
            },
            {
                value: "rose",
                name: "Rose",
                color: "#f43f5e"
            }
        ]
    }
}
)QML";

QQuickItem* below(QQuickItem* top, const QString& name)
{
    for (QQuickItem* child : top->childItems()) {
        QQuickItem* found = child->objectName() == name ? child : below(child, name);
        if (found) {
            return found;
        }
    }
    return nullptr;
}
} // namespace

class TestLookSwatches : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // The offscreen platform has no hover effects of its own.
        QGuiApplication::styleHints()->setUseHoverEffects(true);
    }

    void aColorShowsThePointer()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(scene, QUrl());
        const std::unique_ptr<QObject> root(component.create());
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        QVERIFY2(window, qPrintable(component.errorString()));
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // A Repeater makes items that are not QObject children of the row.
        QQuickItem* swatch = below(window->contentItem(), QStringLiteral("swatch-rose"));
        QVERIFY(swatch);
        const QPoint rose = swatch->mapToScene(swatch->boundingRect().center()).toPoint();
        const auto colorBelow = [window, rose] {
            // The color changes in an animation.
            QTest::qWait(400);
            return window->grabWindow().pixelColor(rose);
        };
        QTest::mouseMove(window, QPoint(190, 50));
        const QColor rest = colorBelow();
        QCOMPARE(rest.name(), QStringLiteral("#f43f5e"));
        QTest::mouseMove(window, rose);
        QVERIFY(colorBelow() != rest);

        QVERIFY(root->setProperty("on", false));
        QCOMPARE(colorBelow(), rest);
    }
};

QTEST_MAIN(TestLookSwatches)
#include "test_lookswatches.moc"
