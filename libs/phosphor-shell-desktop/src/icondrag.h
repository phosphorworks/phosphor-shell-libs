// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QImage>
#include <QMetaType>
#include <QMimeData>
#include <QObject>
#include <QSizeF>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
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

    /// Offers the files to browsers in a sandbox too, after the list. They get the files for a key. `question` gives it
    /// when a program asks, or nothing. Call this before the drag, because a drag that runs gets no new format. Qt does
    /// not read this older name of the format, so a Qt program still takes the list.
    void offerKey(std::function<QByteArray()> question);

    /// Says no for the list of the files, which formats() and data() still give. After a yes, Qt also offers the files
    /// through the desktop portal, and a Qt program then takes them from there. The portal loses a name that is not
    /// UTF-8, it gives the target of a link in place of the link, and without its service the program gets nothing.
    [[nodiscard]] bool hasFormat(const QString& format) const override;

protected:
    /// A program can ask for the newer format of the desktop portal also when nothing offers it. With an empty answer,
    /// Qt gives the files and folders of the list to the portal itself, with the right to write. So the answer is a
    /// text that is no key.
    [[nodiscard]] QVariant retrieveData(const QString& format, QMetaType type) const override;

private:
    std::function<QByteArray()> m_question;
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
    /// program can take `fileList`, and it can copy or move the files. Nothing here depends on what it did. `fileShare`
    /// lets browsers in a sandbox read the files, see `DragShare`. It can be null.
    Q_INVOKABLE static void start(const QVariantList& names, const QStringList& fileIds, const QByteArray& fileList,
                                  int grabbed, const QImage& picture, QSizeF size, QObject* fileShare = nullptr);
    /// The highest scale of all monitors. The picture of a drag cannot change on the way to another one.
    Q_INVOKABLE [[nodiscard]] static qreal pictureScale();
};

} // namespace PhosphorShellDesktop
