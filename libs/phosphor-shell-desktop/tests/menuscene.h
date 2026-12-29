// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "iconfiles.h"

#include <PhosphorShell/PopupWindow.h>

#include <QCursor>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;

/// Puts each popup at the side of its anchor before it shows, as the compositor does. The offscreen platform shows a
/// popup at its last place, or at the pointer, and gives it the hover there.
class PopupPlacer : public QObject
{
public:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // Qt sends this event before the platform shows the window.
        auto* const popup = event->type() == QEvent::Show ? qobject_cast<QWindow*>(watched) : nullptr;
        if (popup && popup->transientParent()) {
            const QRect anchor = popup->property("_q_waylandPopupAnchorRect").toRect();
            const auto side = Qt::Edges::fromInt(popup->property("_q_waylandPopupAnchor").toInt());
            const QPoint at(side.testFlag(Qt::RightEdge) ? anchor.x() + anchor.width() : anchor.x(),
                            side.testFlag(Qt::BottomEdge) ? anchor.y() + anchor.height() : anchor.y());
            popup->setPosition(popup->transientParent()->position() + at);
        }
        return QObject::eventFilter(watched, event);
    }
};

/// The desktop of one monitor with a menu. The QML has a window with the property
/// `asked`, and a menu and a view with these object names.
class MenuScene
{
public:
    explicit MenuScene(const char* qml, std::vector<IconFile> icons = {{.fileName = "Notes.txt"}})
        : files(std::move(icons))
    {
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors) {
                warnings.append(error.toString());
            }
        });
        QQmlComponent component(&engine);
        component.setData(qml, QUrl(u"qrc:/scene.qml"_s));
        object.reset(component.createWithInitialProperties(
            {{u"files"_s, QVariant::fromValue(static_cast<QAbstractItemModel*>(&files))}}));
        if (!object) {
            qFatal("%s", qPrintable(component.errorString()));
        }
        window = qobject_cast<QQuickWindow*>(object.get());
        menu = window->findChild<QQuickItem*>(u"menu"_s);
        main = window->findChild<PhosphorShell::PopupWindow*>(u"menuWindow"_s);
        sub = window->findChild<PhosphorShell::PopupWindow*>(u"submenuWindow"_s);
        window->show();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window)) {
            qFatal("the window is not active");
        }
        // An entry under the pointer opens its submenu. No popup comes to this place.
        QCursor::setPos(window->position() - QPoint(50, 50));
        qApp->installEventFilter(&placer);
        settle();
    }

    void settle() const
    {
        for (int i = 0; i < 4; ++i) {
            QCoreApplication::processEvents();
        }
    }

    /// The window of a popup, or null while it does not show.
    static QQuickWindow* windowOf(PhosphorShell::PopupWindow* popup)
    {
        if (!popup->isPopupVisible()) {
            return nullptr;
        }
        auto* const content = popup->findChild<QQuickItem*>(u"PopupWindowContent"_s);
        return content ? content->window() : nullptr;
    }

    void open(QPointF at = {200, 100})
    {
        QMetaObject::invokeMethod(menu, "open", Q_ARG(QPointF, at));
        settle();
    }

    [[nodiscard]] bool isShown() const
    {
        return menu->property("shown").toBool();
    }

    /// No entry and no window of the menu is there.
    [[nodiscard]] bool isGone() const
    {
        return !isShown() && !main->isPopupVisible() && !sub->isPopupVisible();
    }

    /// As the compositor of the shell: the keyboard stays with the desktop, and Qt gives the keys to the menu.
    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) const
    {
        window->requestActivate();
        QCoreApplication::processEvents();
        QTest::keyClick(window, key, modifiers);
        settle();
    }

    [[nodiscard]] QStringList asked() const
    {
        return object->property("asked").toStringList();
    }

    static void collect(QQuickItem* item, const QString& name, QList<QQuickItem*>& found)
    {
        if (!item->isVisible()) {
            return;
        }
        if (item->objectName() == name) {
            found.append(item);
        }
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            collect(child, name, found);
        }
    }

    /// The rows of a menu as text: "-" for a line, "# " before a heading, "~" before a dim entry, "*" after a check.
    static QStringList rows(PhosphorShell::PopupWindow* popup)
    {
        QStringList texts;
        QQuickWindow* const shown = windowOf(popup);
        if (!shown) {
            return texts;
        }
        QList<std::pair<qreal, QString>> found;
        for (const QString& name : {u"menuItem"_s, u"menuSection"_s, u"menuSeparator"_s}) {
            QList<QQuickItem*> items;
            collect(shown->contentItem(), name, items);
            for (QQuickItem* const item : std::as_const(items)) {
                QString text = item->property("text").toString();
                if (name == "menuSeparator"_L1) {
                    text = u"-"_s;
                } else if (name == "menuSection"_L1) {
                    text.prepend(u"# "_s);
                } else {
                    if (!item->isEnabled()) {
                        text.prepend(u'~');
                    }
                    if (item->property("isChecked").toBool()) {
                        text.append(u'*');
                    }
                }
                found.emplaceBack(item->mapToScene({}).y(), text);
            }
        }
        std::ranges::stable_sort(found, {}, &std::pair<qreal, QString>::first);
        for (const auto& [y, text] : std::as_const(found)) {
            texts.append(text);
        }
        return texts;
    }

    static QQuickItem* row(PhosphorShell::PopupWindow* popup, const QString& text)
    {
        QList<QQuickItem*> items;
        if (QQuickWindow* const shown = windowOf(popup)) {
            collect(shown->contentItem(), u"menuItem"_s, items);
        }
        for (QQuickItem* const item : std::as_const(items)) {
            if (item->property("text").toString() == text) {
                return item;
            }
        }
        return nullptr;
    }

    /// The panel of an open menu.
    static QQuickItem* panel(PhosphorShell::PopupWindow* popup)
    {
        QList<QQuickItem*> items;
        if (QQuickWindow* const shown = windowOf(popup)) {
            collect(shown->contentItem(), u"menuPanel"_s, items);
            collect(shown->contentItem(), u"submenuPanel"_s, items);
        }
        return items.value(0);
    }

    static QPoint centerOf(const QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    }

    void click(PhosphorShell::PopupWindow* popup, const QString& text)
    {
        const QQuickItem* const item = row(popup, text);
        QVERIFY2(item, qPrintable(text));
        QTest::mouseMove(item->window(), centerOf(item) + QPoint(1, 0));
        QTest::mouseMove(item->window(), centerOf(item));
        settle();
        QTest::mouseClick(item->window(), Qt::LeftButton, {}, centerOf(item));
        settle();
    }

    PopupPlacer placer;
    IconFilesModel files;
    QQmlEngine engine;
    QStringList warnings;
    std::unique_ptr<QObject> object;
    QQuickWindow* window = nullptr;
    QQuickItem* menu = nullptr;
    PhosphorShell::PopupWindow* main = nullptr;
    PhosphorShell::PopupWindow* sub = nullptr;
};
