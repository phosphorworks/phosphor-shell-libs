// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "icondrag.h"

#include "dragshare.h"
#include "shownicons.h"

#include <QDrag>
#include <QGuiApplication>
#include <QLatin1StringView>
#include <QPixmap>
#include <QPointer>
#include <QScreen>

#include <algorithm>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

constexpr QLatin1StringView kPortalFormat("application/vnd.portal.files");

} // namespace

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

void IconDragData::offerKey(std::function<QByteArray()> question)
{
    m_question = std::move(question);
    setData(kPortalFormat, {});
}

QVariant IconDragData::retrieveData(const QString& format, QMetaType type) const
{
    if (format == QLatin1String("application/vnd.portal.filetransfer")) {
        return QByteArrayLiteral("none");
    }
    return format == kPortalFormat && m_question ? m_question() : QMimeData::retrieveData(format, type);
}

bool IconDragData::hasFormat(const QString& format) const
{
    return format != QLatin1String("text/uri-list") && QMimeData::hasFormat(format);
}

void IconDrag::start(const QVariantList& names, const QStringList& fileIds, const QByteArray& fileList, int grabbed,
                     const QImage& picture, QSizeF size, QObject* fileShare)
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
    const auto run = [icons = std::move(icons), fileList, grabbed, pixmap, fileShare = QPointer(fileShare)] {
        static bool s_runs = false;
        if (s_runs || !QGuiApplication::mouseButtons().testFlag(Qt::LeftButton)) {
            return;
        }
        s_runs = true;
        auto* const drag = new QDrag(qGuiApp);
        auto* const data = new IconDragData(icons, grabbed, fileList);
        drag->setMimeData(data);
        drag->setPixmap(pixmap);
        drag->setHotSpot({});
        // The views do what the drop needs. Another program does its copy or move itself, so its answer deletes no
        // file.
        // exec() returns when the other program has told that it is done with the drop. Qt also returns before that,
        // when the user presses Escape or releases a button above this program.
        const DragShare share(fileShare, drag, data);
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
