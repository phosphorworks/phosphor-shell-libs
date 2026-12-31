// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "icondrag.h"

#include <QDrag>
#include <QEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QPixmap>

/// Sees each QDrag that started, before Qt deletes it.
class DragWatch : public QObject
{
public:
    DragWatch()
    {
        qGuiApp->installEventFilter(this);
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::DeferredDelete) {
            if (const auto* const drag = qobject_cast<QDrag*>(watched)) {
                ++count;
                picture = drag->pixmap();
                hotSpot = drag->hotSpot();
                formats = drag->mimeData()->formats();
                list = drag->mimeData()->data(QStringLiteral("text/uri-list"));
                offersPortal = drag->mimeData()->hasUrls();
                portalAnswer = drag->mimeData()->data(QStringLiteral("application/vnd.portal.filetransfer"));
                actions = drag->supportedActions();
                const auto* const data = qobject_cast<const PhosphorShellDesktop::IconDragData*>(drag->mimeData());
                names.clear();
                ids.clear();
                for (const PhosphorShellDesktop::DraggedIcon& icon : data->icons()) {
                    names.append(icon.name);
                    ids.append(icon.fileId);
                }
                grabbed = names.value(data->grabbed());
            }
        }
        return QObject::eventFilter(watched, event);
    }

    int count = 0;
    QPixmap picture;
    QPoint hotSpot;
    QStringList formats;
    QByteArray list;
    /// Qt then adds the format of the portal, and a Qt program reads that one and not the list.
    bool offersPortal = false;
    /// What a program gets that asks for this format without an offer. When it is empty, Qt gives the files to the
    /// portal, with the right to write.
    QByteArray portalAnswer;
    Qt::DropActions actions;
    QByteArrayList names;
    QStringList ids;
    QByteArray grabbed;
};
