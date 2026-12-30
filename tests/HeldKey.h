// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QCoreApplication>
#include <QKeyEvent>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

/// Sends the events of a key that the user holds. The key functions of Qt Quick Test cannot send a repeat.
class HeldKey : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// The first press, to the item with the keyboard in the window of `item`.
    Q_INVOKABLE void press(QQuickItem* item, int key)
    {
        send(item, QEvent::KeyPress, key, false);
    }

    /// One repeat: Qt sends a release and a press for it.
    Q_INVOKABLE void repeat(QQuickItem* item, int key)
    {
        send(item, QEvent::KeyRelease, key, true);
        send(item, QEvent::KeyPress, key, true);
    }

    Q_INVOKABLE void release(QQuickItem* item, int key)
    {
        send(item, QEvent::KeyRelease, key, false);
    }

    /// A press with 4 repeats and the release.
    Q_INVOKABLE void hold(QQuickItem* item, int key)
    {
        press(item, key);
        for (int i = 0; i < 4; ++i) {
            repeat(item, key);
        }
        release(item, key);
    }

private:
    static void send(QQuickItem* item, QEvent::Type type, int key, bool isRepeat)
    {
        if (!item || !item->window()) {
            qFatal("HeldKey: the item has no window");
        }
        const QString text = key == Qt::Key_Space           ? QStringLiteral(" ")
            : key == Qt::Key_Return || key == Qt::Key_Enter ? QStringLiteral("\r")
                                                            : QString();
        QKeyEvent event(type, key, Qt::NoModifier, text, isRepeat);
        QCoreApplication::sendEvent(item->window(), &event);
    }
};
