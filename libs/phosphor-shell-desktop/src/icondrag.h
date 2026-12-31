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

/// The icons of a drag, for each view of this program. Another program gets only the list of the files.
class IconDragData : public QMimeData
{
    Q_OBJECT

public:
    /// `grabbed` is the number of the icon that the user holds. Other programs get `fileList`, a "text/uri-list".
    IconDragData(std::vector<DraggedIcon> icons, int grabbed, const QByteArray& fileList = {});

    [[nodiscard]] const std::vector<DraggedIcon>& icons() const;
    [[nodiscard]] int grabbed() const;

    /// Says no for the list of the files, which formats() and data() still give. After a yes, Qt also offers the files
    /// through the desktop portal, and a Qt program then takes them from there. The portal loses a name that is not
    /// UTF-8, it gives the target of a link in place of the link, and without its service the program gets nothing.
    [[nodiscard]] bool hasFormat(const QString& format) const override;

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
    /// corner of `picture`, which shows with this size on each monitor. `names` and `fileIds` belong together. Another
    /// program can take `fileList`, and it can copy or move the files. Nothing here depends on what it did.
    Q_INVOKABLE static void start(const QVariantList& names, const QStringList& fileIds, const QByteArray& fileList,
                                  int grabbed, const QImage& picture, QSizeF size);
    /// The highest scale of all monitors. The picture of a drag cannot change on the way to another one.
    Q_INVOKABLE [[nodiscard]] static qreal pictureScale();
};

} // namespace PhosphorShellDesktop
