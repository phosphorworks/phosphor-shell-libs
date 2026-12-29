// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;

/// A window with one dialog. The QML of the dialog has the object name "dialog", and it calls `root.note()` with
/// what it asks.
class DialogScene
{
public:
    explicit DialogScene(const char* dialogQml)
    {
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors) {
                warnings.append(error.toString());
            }
        });
        QQmlComponent component(&engine);
        component.setData(QByteArray(R"(
            import QtQuick
            import Phosphor.Desktop

            Window {
                id: root

                property list<string> asked: []

                function note(...what): void {
                    asked.push(what.join(" "));
                }

                width: 700
                height: 800
        )") + dialogQml + "}",
                          QUrl(u"qrc:/scene.qml"_s));
        object.reset(component.create());
        if (!object) {
            qFatal("%s", qPrintable(component.errorString()));
        }
        window = qobject_cast<QQuickWindow*>(object.get());
        dialog = window->findChild<QQuickItem*>(u"dialog"_s);
        window->show();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window)) {
            qFatal("the window is not active");
        }
        settle();
    }

    /// Renders a frame, so each item is at its place. A click before that goes to the old place.
    void settle() const
    {
        for (int i = 0; i < 4; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
        if (window->isVisible()) {
            window->grabWindow();
        }
    }

    void set(const char* property, const QVariant& value) const
    {
        dialog->setProperty(property, value);
        settle();
        if (dialog->property("_calmTime").toInt() == 0) {
            QVERIFY(QTest::qWaitFor([this] {
                return isCalm();
            }));
        }
    }

    /// The dialog takes an answer that changes a file.
    [[nodiscard]] bool isCalm() const
    {
        return dialog->property("_isCalm").toBool();
    }

    /// Another window has the keyboard, and then this one again.
    template<typename Change>
    void whileInactive(const Change& change) const
    {
        QQuickWindow other;
        other.show();
        other.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        change();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        settle();
    }

    void focus() const
    {
        dialog->forceActiveFocus(Qt::TabFocusReason);
        settle();
    }

    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) const
    {
        QTest::keyClick(window, key, modifiers);
        settle();
    }

    /// Tab, until the item has the keyboard.
    [[nodiscard]] bool tabTo(const QQuickItem* item) const
    {
        for (int i = 0; i < 9 && !item->hasActiveFocus(); ++i) {
            key(Qt::Key_Tab);
        }
        return item->hasActiveFocus();
    }

    void type(const QString& text) const
    {
        for (const QChar letter : text) {
            QTest::keyClick(window, letter.toLatin1());
        }
        settle();
    }

    void click(const QQuickItem* item) const
    {
        QVERIFY(item);
        QTest::mouseClick(window, Qt::LeftButton, {}, centerOf(item));
        settle();
    }

    void click(const QString& button) const
    {
        click(this->button(button));
    }

    [[nodiscard]] static QPoint centerOf(const QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    }

    [[nodiscard]] QQuickItem* button(const QString& text) const
    {
        for (QQuickItem* const item : items(dialog)) {
            if (item->inherits("QQuickAbstractButton") && nameOf(item) == text) {
                return item;
            }
        }
        return nullptr;
    }

    [[nodiscard]] QQuickItem* named(const QString& name) const
    {
        for (QQuickItem* const item : items(dialog)) {
            if (item->objectName() == name) {
                return item;
            }
        }
        return nullptr;
    }

    /// The text without the override of the direction that a command has around it.
    [[nodiscard]] static QString textOf(const QQuickItem* item)
    {
        return withoutDirections(item->property("text").toString());
    }

    [[nodiscard]] static QString withoutDirections(QString text)
    {
        for (const char16_t mark : {0x202C, 0x202D, 0x2068, 0x2069}) {
            text.remove(QChar(mark));
        }
        return text;
    }

    /// Each text that shows and that is not in a button, in the order of the scene.
    [[nodiscard]] QStringList texts() const
    {
        QStringList found;
        for (const QQuickItem* const item : items(dialog)) {
            const QString text = item->property("text").toString();
            if (item->inherits("QQuickText") && !text.isEmpty() && !isInButton(item)) {
                found.append(textOf(item));
            }
        }
        return found;
    }

    /// The buttons that show, in the order of the scene.
    [[nodiscard]] QStringList buttons() const
    {
        QStringList found;
        for (const QQuickItem* const item : items(dialog)) {
            if (item->inherits("QQuickAbstractButton") && !nameOf(item).isEmpty()) {
                found.append(nameOf(item));
            }
        }
        return found;
    }

    [[nodiscard]] QStringList asked() const
    {
        return object->property("asked").toStringList();
    }

    static void collect(QQuickItem* item, QList<QQuickItem*>& found)
    {
        if (!item->isVisible()) {
            return;
        }
        found.append(item);
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            collect(child, found);
        }
    }

    /// The items that show, with the top one.
    [[nodiscard]] static QList<QQuickItem*> items(QQuickItem* top)
    {
        QList<QQuickItem*> found;
        collect(top, found);
        return found;
    }

    QQmlEngine engine;
    QStringList warnings;
    std::unique_ptr<QObject> object;
    QQuickWindow* window = nullptr;
    QQuickItem* dialog = nullptr;

private:
    /// A row of a list is a button with no text, and its parent has the text.
    [[nodiscard]] static QString nameOf(const QQuickItem* button)
    {
        const QString text = button->property("text").toString();
        return text.isEmpty() ? button->parentItem()->property("text").toString() : text;
    }

    [[nodiscard]] static bool isInButton(const QQuickItem* item)
    {
        for (; item; item = item->parentItem()) {
            if (item->inherits("QQuickAbstractButton")) {
                return true;
            }
        }
        return false;
    }
};
