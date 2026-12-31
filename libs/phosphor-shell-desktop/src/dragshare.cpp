// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dragshare.h"

#include <QByteArrayList>
#include <QDrag>
#include <QEvent>
#include <QGuiApplication>
#include <QStringList>

namespace PhosphorShellDesktop {

DragShare::DragShare(QObject* service, const QDrag* drag, IconDragData* data)
    : m_service(service)
    , m_data(data)
{
    if (!m_service) {
        return;
    }
    QByteArrayList names;
    QStringList fileIds;
    for (const DraggedIcon& icon : data->icons()) {
        names.append(icon.name);
        fileIds.append(icon.fileId);
    }
    QMetaObject::invokeMethod(m_service, "prepare", Qt::DirectConnection, Q_RETURN_ARG(quint64, m_id),
                              Q_ARG(QByteArrayList, names), Q_ARG(QStringList, fileIds));
    if (m_id == 0) {
        return;
    }
    m_data->offerKey([this] {
        return keyForQuestion();
    });
    connect(m_service, SIGNAL(keyReady(quint64, QByteArray)), this, SLOT(takeKey(quint64, QByteArray)));
    // A real action needs a program that accepted the drag. A window of this program does that only after its enter. So
    // this is another program, when there was no enter.
    connect(drag, &QDrag::actionChanged, this, [this](Qt::DropAction action) {
        if (action != Qt::IgnoreAction) {
            look();
        }
    });
    qGuiApp->installEventFilter(this);
}

DragShare::~DragShare()
{
    if (m_id != 0 && m_data) {
        m_data->offerKey({});
    }
    if (m_id != 0 && m_service) {
        QMetaObject::invokeMethod(m_service, "end", Qt::DirectConnection, Q_ARG(quint64, m_id));
    }
}

bool DragShare::eventFilter(QObject* watched, QEvent* event)
{
    if (watched->isWindowType()) {
        if (event->type() == QEvent::DragEnter) {
            m_window = watched;
        } else if (event->type() == QEvent::DragLeave) {
            m_window.clear();
            // On the way to another window of this program, the enter comes directly after this.
            QMetaObject::invokeMethod(this, &DragShare::look, Qt::QueuedConnection);
        } else if (event->type() == QEvent::Drop) {
            // A leave can come after it.
            m_isDropped = true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void DragShare::look()
{
    if (!m_window && !m_isDropped) {
        share();
    }
}

void DragShare::share()
{
    if (m_isShared || !m_service) {
        return;
    }
    m_isShared = true;
    QMetaObject::invokeMethod(m_service, "share", Qt::DirectConnection, Q_ARG(quint64, m_id));
}

void DragShare::takeKey(quint64 id, const QByteArray& key)
{
    // After a wait, the key has come with it or it is too late.
    if (id == m_id && !m_hasWaited) {
        m_key = key;
    }
}

QByteArray DragShare::keyForQuestion()
{
    // The windows of this program never ask for the key. So the drag was above another program, also when no leave told
    // it.
    share();
    if (m_key.isEmpty() && m_isShared && !m_hasWaited && m_service) {
        m_hasWaited = true;
        QMetaObject::invokeMethod(m_service, "waitForKey", Qt::DirectConnection, Q_RETURN_ARG(QByteArray, m_key),
                                  Q_ARG(quint64, m_id), Q_ARG(int, kKeyWaitMs));
    }
    return m_key;
}

} // namespace PhosphorShellDesktop
