// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The popup with the folder of the palettes: its path has the text menu of the design, and the popup stays when that
// menu opens and closes.

#include <PhosphorPaths/SuiteDirectories.h>

#include <QClipboard>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QtQuickTest/quicktest.h>

#include <memory>

namespace {
const QByteArray scene = R"QML(
import QtQuick
import QtQuick.Controls.Basic
import Phosphor.Design as Design
import Phosphor.Picker

ApplicationWindow {
    readonly property Item overlay: Overlay.overlay
    property alias field: field

    width: 900
    height: 700

    Design.InputField {
        id: field

        visible: false
    }
    AppearancePalettes {
        width: 900
    }
}
)QML";

/// The visible items below `parent` that fit.
template<typename Fits>
QList<QQuickItem*> itemsBelow(const QQuickItem* parent, const Fits& fits)
{
    QList<QQuickItem*> found;
    const QList<QQuickItem*> children = parent->childItems();
    for (QQuickItem* const child : children) {
        if (!child->isVisible()) {
            continue;
        }
        if (fits(child)) {
            found.append(child);
        }
        found += itemsBelow(child, fits);
    }
    return found;
}
} // namespace

class TestPaletteFolder : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshellpicker-test"));
    }

    void thePathHasTheTextMenu()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(scene, QUrl());
        const std::unique_ptr<QObject> root(component.create());
        auto* const window = qobject_cast<QQuickWindow*>(root.get());
        QVERIFY2(window != nullptr, qPrintable(component.errorString()));
        window->show();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QObject* const folder = window->findChild<QObject*>(QStringLiteral("paletteFolder"));
        QVERIFY(folder != nullptr);
        QVERIFY(QMetaObject::invokeMethod(folder, "open"));
        QTRY_VERIFY(folder->property("opened").toBool());

        const auto* const overlay = window->property("overlay").value<QQuickItem*>();
        QVERIFY(overlay != nullptr);
        const QList<QQuickItem*> paths = itemsBelow(overlay, [](const QQuickItem* item) {
            return item->objectName() == QLatin1String("paletteFolderPath");
        });
        QCOMPARE(paths.size(), 1);
        QQuickItem* const path = paths.first();
        const QString text = path->property("text").toString();
        QVERIFY(!text.isEmpty());
        // The marked text has the colors of the fields of the design.
        const auto* const field = window->property("field").value<QQuickItem*>();
        for (const char* const color : {"selectionColor", "selectedTextColor"}) {
            QCOMPARE(path->property(color), field->property(color));
        }

        const auto entry = [overlay](QLatin1StringView title) -> QQuickItem* {
            const QList<QQuickItem*> found = itemsBelow(overlay, [title](const QQuickItem* item) {
                return item->property("iconSpace").isValid() && item->property("text").toString() == title;
            });
            return found.size() == 1 ? found.first() : nullptr;
        };
        const auto click = [window](const QQuickItem* item, QPointF at, Qt::MouseButton button) {
            // The rows place their items at the next frame.
            QVERIFY(QQuickTest::qWaitForPolish(window));
            QTest::mouseClick(window, button, {}, item->mapToScene(at).toPoint());
        };
        const auto choose = [&](QLatin1StringView title) {
            const QQuickItem* const item = entry(title);
            QVERIFY(item != nullptr);
            click(item, item->boundingRect().center(), Qt::LeftButton);
        };
        const auto isMenuOpen = [&entry] {
            return entry(QLatin1StringView("Select all")) != nullptr;
        };

        click(path, {8, 6}, Qt::RightButton);
        QTRY_VERIFY(isMenuOpen());
        // The user can only read the path.
        for (const QLatin1StringView title : {QLatin1StringView("Cut"), QLatin1StringView("Paste")}) {
            QVERIFY(entry(title) != nullptr);
            QVERIFY(!entry(title)->isEnabled());
        }
        // Escape closes only the menu.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!isMenuOpen());
        QVERIFY(folder->property("opened").toBool());
        QTRY_VERIFY(path->hasActiveFocus());

        click(path, {8, 6}, Qt::RightButton);
        QTRY_VERIFY(isMenuOpen());
        choose(QLatin1StringView("Select all"));
        QTRY_VERIFY(!isMenuOpen());
        QCOMPARE(path->property("selectedText").toString(), text);
        QVERIFY(folder->property("opened").toBool());

        click(path, {8, 6}, Qt::RightButton);
        QTRY_VERIFY(isMenuOpen());
        choose(QLatin1StringView("Copy"));
        QTRY_VERIFY(!isMenuOpen());
        QCOMPARE(QGuiApplication::clipboard()->text(), text);
        QVERIFY(folder->property("opened").toBool());
        QCOMPARE(path->property("text").toString(), text);
    }
};

QTEST_MAIN(TestPaletteFolder)
#include "test_palettefolder.moc"
