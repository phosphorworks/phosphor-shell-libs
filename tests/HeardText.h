// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QAccessible>
#include <QObject>

/// Tells whether a program that listens to the accessibility bus gets a text. Qt sends the old text of a field in plain
/// text there, also for a password. It keeps no text and no length, so a test cannot write one to the log.
class HeardText : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    ~HeardText() override
    {
        stop();
    }

    /// False when accessibility does not come on. The test then proves nothing.
    Q_INVOKABLE bool start()
    {
        stop();
        s_heard = false;
        QAccessible::setActive(true);
        s_previous = QAccessible::installUpdateHandler(&HeardText::update);
        m_listens = true;
        return QAccessible::isActive();
    }

    /// Ends the check. True when an event had more than one character.
    Q_INVOKABLE bool stop()
    {
        if (m_listens) {
            QAccessible::installUpdateHandler(s_previous);
            QAccessible::setActive(false);
            m_listens = false;
        }
        return s_heard;
    }

private:
    static void update(QAccessibleEvent* event)
    {
        if (event->type() == QAccessible::TextUpdated) {
            const auto* text = static_cast<QAccessibleTextUpdateEvent*>(event);
            s_heard = s_heard || text->textRemoved().size() > 1 || text->textInserted().size() > 1;
        } else if (event->type() == QAccessible::TextRemoved) {
            s_heard = s_heard || static_cast<QAccessibleTextRemoveEvent*>(event)->textRemoved().size() > 1;
        } else if (event->type() == QAccessible::TextInserted) {
            s_heard = s_heard || static_cast<QAccessibleTextInsertEvent*>(event)->textInserted().size() > 1;
        }
    }

    inline static bool s_heard = false;
    inline static QAccessible::UpdateHandler s_previous = nullptr;
    bool m_listens = false;
};
