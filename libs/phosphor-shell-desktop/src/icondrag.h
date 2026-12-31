// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QImage>
#include <QMimeData>
#include <QObject>
#include <QSizeF>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <vector>

namespace PhosphorShellDesktop {

/// Which icon it is. Another file can get its name during the drag, so the id counts too.
struct DraggedIcon
{
    QByteArray name;
    /// The role `fileId`, or empty for a source that has none.
    QString fileId;

    bool operator==(const DraggedIcon&) const = default;
};

/// The icons of a drag, for each view of this program. Another program gets no data of it.
class IconDragData : public QMimeData
{
    Q_OBJECT

public:
    /// `grabbed` is the number of the icon that the user holds.
    IconDragData(std::vector<DraggedIcon> icons, int grabbed);

    [[nodiscard]] const std::vector<DraggedIcon>& icons() const;
    [[nodiscard]] int grabbed() const;

private:
    std::vector<DraggedIcon> m_icons;
    int m_grabbed;
};

/// Starts the drag of the selected icons.
class IconDrag : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    using QObject::QObject;

    /// Starts in the next pass of the event loop, when the user still holds the button. The pointer holds the top left
    /// corner of `picture`, which shows with this size on each monitor. `names` and `fileIds` belong together.
    Q_INVOKABLE static void start(const QVariantList& names, const QStringList& fileIds, int grabbed,
                                  const QImage& picture, QSizeF size);
    /// The highest scale of all monitors. The picture of a drag cannot change on the way to another one.
    Q_INVOKABLE [[nodiscard]] static qreal pictureScale();
};

} // namespace PhosphorShellDesktop
