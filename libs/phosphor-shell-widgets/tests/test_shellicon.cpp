// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <memory>

class ShellIconTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Qt does not delete a picture that a thread loads for an icon that changes or goes.
    void theDrawingLoadsAtOnce()
    {
        QQmlEngine engine;
        const std::unique_ptr<QQuickItem> icon = createIcon(engine);
        QVERIFY(icon);
        QCOMPARE(status(*icon), Ready);

        const QStringList names{QStringLiteral("window-close"), QStringLiteral("folder")};
        for (const QString& name : names) {
            icon->setProperty("source", name);
            QCOMPARE(status(*icon), Ready);
        }
        icon->setSize(QSizeF(40, 40));
        QCOMPARE(status(*icon), Ready);
        icon->setProperty("color", QColor(Qt::blue));
        QCOMPARE(status(*icon), Ready);
    }

    void theDrawingHasTheColor()
    {
        QQmlEngine engine;
        const std::unique_ptr<QQuickItem> icon = createIcon(engine);
        QVERIFY(icon);
        QQuickWindow window;
        window.setColor(Qt::white);
        window.resize(48, 48);
        icon->setSize(QSizeF(48, 48));
        icon->setProperty("color", QColor(Qt::red));
        icon->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        // The vertical line of the plus sign is at the center.
        const QImage picture = window.grabWindow();
        QCOMPARE(picture.pixelColor(24, 16), QColor(Qt::red));
        QCOMPARE(picture.pixelColor(4, 4), QColor(Qt::white));
        icon->setParentItem(nullptr);
    }

private:
    static constexpr int Ready = 1; // Image.Ready

    static std::unique_ptr<QQuickItem> createIcon(QQmlEngine& engine)
    {
        QQmlComponent component(&engine);
        component.setData("import Phosphor.Widgets\nShellIcon { source: \"list-add\" }", QUrl());
        std::unique_ptr<QQuickItem> icon(qobject_cast<QQuickItem*>(component.create()));
        if (!icon) {
            qWarning().noquote() << component.errorString();
        }
        return icon;
    }

    static int status(const QQuickItem& icon)
    {
        return icon.childItems().constFirst()->property("status").toInt();
    }
};

QTEST_MAIN(ShellIconTest)
#include "test_shellicon.moc"
