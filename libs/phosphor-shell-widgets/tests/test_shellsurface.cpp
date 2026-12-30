// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <memory>

class ShellSurfaceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theShadowGoesWithTheSurface_data()
    {
        QTest::addColumn<bool>("hasWindow");
        QTest::newRow("in a window") << true;
        QTest::newRow("with no window") << false;
    }

    /// The shadow of Qt does not delete the item that draws it.
    void theShadowGoesWithTheSurface()
    {
        QFETCH(bool, hasWindow);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import Phosphor.Widgets\nShellSurface { width: 40; height: 30 }", QUrl());
        QQuickWindow window;
        std::unique_ptr<QObject> object(component.create());
        auto* const surface = qobject_cast<QQuickItem*>(object.get());
        QVERIFY2(surface, qPrintable(component.errorString()));
        if (hasWindow) {
            surface->setParentItem(window.contentItem());
        }

        QPointer<QQuickItem> material;
        const QList<QQuickItem*> children = surface->childItems();
        for (const QQuickItem* const child : children) {
            if (const QVariant value = child->property("material"); value.isValid()) {
                material = value.value<QQuickItem*>();
            }
        }
        QVERIFY(material);
        object.reset();
        QVERIFY(!material);
    }
};

QTEST_MAIN(ShellSurfaceTest)
#include "test_shellsurface.moc"
