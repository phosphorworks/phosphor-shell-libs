// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "icondrag.h"

#include "shownicons.h"

#include <QDrag>
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>

#include <algorithm>
#include <utility>

namespace PhosphorShellDesktop {

IconDragData::IconDragData(std::vector<DraggedIcon> icons, int grabbed, const QByteArray& fileList)
    : m_icons(std::move(icons))
    , m_grabbed(grabbed)
{
    // A drag needs a format. No other program knows this one, and it has no content.
    setData(QStringLiteral("application/x-desktop-icons"), {});
    if (!fileList.isEmpty()) {
        setData(QStringLiteral("text/uri-list"), fileList);
    }
}

const std::vector<DraggedIcon>& IconDragData::icons() const
{
    return m_icons;
}

int IconDragData::grabbed() const
{
    return m_grabbed;
}

bool IconDragData::hasFormat(const QString& format) const
{
    return format != QLatin1String("text/uri-list") && QMimeData::hasFormat(format);
}

QVariant IconDragData::retrieveData(const QString& format, QMetaType type) const
{
    if (format == QLatin1String("application/vnd.portal.filetransfer")) {
        return QByteArrayLiteral("none");
    }
    return QMimeData::retrieveData(format, type);
}

void IconDrag::start(const QVariantList& names, const QStringList& fileIds, const QByteArray& fileList, int grabbed,
                     const QImage& picture, QSizeF size)
{
    if (names.isEmpty() || names.size() != fileIds.size() || grabbed < 0 || grabbed >= names.size()) {
        return;
    }
    std::vector<DraggedIcon> icons;
    icons.reserve(names.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        icons.push_back({nameFrom(names[i]), fileIds[i]});
    }
    // A picture that Qt Quick took of an item can have more pixels than the caller wanted: Qt multiplies the size by
    // the scale of the window.
    const qreal scale = pictureScale();
    QPixmap pixmap =
        QPixmap::fromImage(picture.scaled((size * scale).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(scale);

    // exec() runs an event loop, in which the view can go away with its monitor. So no code of the view is on the
    // stack then, and the application owns the drag.
    const auto run = [icons = std::move(icons), fileList, grabbed, pixmap] {
        static bool s_runs = false;
        if (s_runs || !QGuiApplication::mouseButtons().testFlag(Qt::LeftButton)) {
            return;
        }
        s_runs = true;
        auto* const drag = new QDrag(qGuiApp);
        drag->setMimeData(new IconDragData(icons, grabbed, fileList));
        drag->setPixmap(pixmap);
        drag->setHotSpot({});
        // The views do what the drop needs. Another program does its copy or move itself, so its answer deletes no
        // file.
        drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::MoveAction);
        s_runs = false;
    };
    QMetaObject::invokeMethod(qGuiApp, run, Qt::QueuedConnection);
}

qreal IconDrag::pictureScale()
{
    qreal scale = 1;
    const QList<QScreen*> screens = QGuiApplication::screens();
    for (const QScreen* const screen : screens) {
        scale = std::max(scale, screen->devicePixelRatio());
    }
    return scale;
}

} // namespace PhosphorShellDesktop
