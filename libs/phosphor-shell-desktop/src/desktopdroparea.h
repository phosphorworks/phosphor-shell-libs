// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "draglistsource.h"
#include "dropplan.h"
#include "icondrag.h"

#include <PhosphorShellDesktop/DesktopPlaces.h>
#include <PhosphorShellDesktop/MonitorIconsModel.h>

#include <QPointer>
#include <QQuickItem>
#include <QSizeF>

#include <expected>
#include <memory>
#include <optional>

namespace PhosphorShellDesktop {

/// Takes the icons that the user drags above one monitor, and the files from other programs.
///
/// The text and the frame show `action`. The drop does exactly this, or nothing. So when a file or a target changes
/// between the last move of the pointer and the drop, nothing happens.
class DesktopDropArea : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PhosphorShellDesktop::DesktopPlaces* places READ places WRITE setPlaces NOTIFY placesChanged)
    /// The icons that show. With none, the monitor takes no drag.
    Q_PROPERTY(PhosphorShellDesktop::MonitorIconsModel* icons MEMBER m_model NOTIFY iconsChanged)
    /// Where the first cell starts in this item.
    Q_PROPERTY(QPointF origin MEMBER m_origin NOTIFY originChanged)
    /// From one cell to the next one, and the part of it that an icon takes.
    Q_PROPERTY(QSizeF cellSize MEMBER m_cellSize NOTIFY cellSizeChanged)
    Q_PROPERTY(QSizeF iconSize MEMBER m_iconSize NOTIFY iconSizeChanged)
    Q_PROPERTY(bool acceptsFiles MEMBER m_acceptsFiles NOTIFY acceptsFilesChanged)
    Q_PROPERTY(QVariantList sameDiskFolders MEMBER m_sameDiskFolders NOTIFY sameDiskFoldersChanged)

    /// What a release does now, a value of DropAction. `Refuse` while no drag is here.
    Q_PROPERTY(int action READ action NOTIFY planChanged)
    /// How many icons or files the drag has, and the text of the only one.
    Q_PROPERTY(int count READ count NOTIFY planChanged)
    Q_PROPERTY(QString label READ label NOTIFY planChanged)
    /// The icon that takes them, and its text. Undefined with none.
    Q_PROPERTY(QVariant target READ target NOTIFY planChanged)
    Q_PROPERTY(QString targetLabel READ targetLabel NOTIFY planChanged)
    Q_PROPERTY(QPointF pointer READ pointer NOTIFY pointerChanged)

public:
    explicit DesktopDropArea(QQuickItem* parent = nullptr);

    [[nodiscard]] DesktopPlaces* places() const;
    void setPlaces(DesktopPlaces* places);
    [[nodiscard]] int action() const;
    [[nodiscard]] int count() const;
    [[nodiscard]] QString label() const;
    [[nodiscard]] QVariant target() const;
    [[nodiscard]] QString targetLabel() const;
    [[nodiscard]] QPointF pointer() const;

    /// The answer to `dragListRead()`: the exact bytes of absolute paths, and the name of the only file, which must be
    /// safe to show. The text shows with the next move. Only the first answer for the present drag counts.
    /// `refusedFolders` has the folder icons that cannot take the files, because they are among them or in one of them.
    Q_INVOKABLE void setDragList(double id, const QVariantList& paths, const QString& label,
                                 const QVariantList& refusedFolders);
    /// The other answer: the desktop does not take these files. `reason` is for the log.
    Q_INVOKABLE void refuseDragList(double id, const QString& reason);

    /// Reads the lists of the drags over the present window.
    void setListSource(std::unique_ptr<DragListSource> source);

Q_SIGNALS:
    void placesChanged();
    void iconsChanged();
    void originChanged();
    void cellSizeChanged();
    void iconSizeChanged();
    void acceptsFilesChanged();
    void sameDiskFoldersChanged();
    void planChanged();
    void pointerChanged();
    /// The user released the icons. `names` and `fileIds` belong together, and `grabbed` is the number of the icon that
    /// the user held. `column` and `row` are for the top left corner of an icon below the pointer.
    void iconsDropped(int action, const QVariantList& names, const QStringList& fileIds, int grabbed,
                      const QVariant& target, const QString& targetId, double column, double row);
    /// Another program drags files here, and `list` is its "text/uri-list". The app reads it and answers.
    void dragListRead(double id, const QByteArray& list);
    /// The user released files of another program. The app copies or moves them. The place is as above.
    void filesDropped(const QVariantList& paths, bool isMove, double column, double row);
    /// The same onto a folder icon.
    void filesDroppedInto(const QVariantList& paths, bool isMove, const QVariant& folder, const QString& folderId);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Plan
    {
        DropAction::Action action = DropAction::Refuse;
        std::vector<DraggedIcon> icons;
        int grabbed = 0;
        DraggedIcon target;
        /// The files of another program, in place of the icons.
        QByteArrayList paths;
        QString pathLabel;

        bool operator==(const Plan&) const = default;
    };
    /// A drag of another program.
    struct FileDrag
    {
        /// The number of the read.
        quint64 read = 0;
        /// The number that the app gets, or 0 when it owes no answer. No other view has the same one.
        quint64 request = 0;
        bool hasLineEnd = false;
        Qt::DropActions allowed = {};
        /// The last answer to the other program was a yes. The compositor gives a drop only after one.
        bool isAccepted = false;
        /// Empty until the app takes the files.
        QByteArrayList paths = {};
        QString label = {};
        /// The folder icons that are among the files or in one of them.
        QByteArrayList refusedFolders = {};
    };
    struct Drag
    {
        std::vector<DraggedIcon> icons = {};
        int grabbed = 0;
        std::optional<FileDrag> files = {};
        QPointF pointer = {};
        Qt::KeyboardModifiers modifiers = {};
    };

    /// Shows what a release does now, and answers with it.
    void follow(QDragMoveEvent* event);
    [[nodiscard]] Plan planNow() const;
    [[nodiscard]] Plan planFiles() const;
    [[nodiscard]] DropTarget targetOf(const QByteArray& name) const;
    /// True when the event belongs to `m_drag`. After a modal window, Qt can give the moves of a new drag without an
    /// enter.
    [[nodiscard]] bool isOfDrag(const QDropEvent& event) const;
    /// The number of the new read, or the reason for the log.
    [[nodiscard]] std::expected<quint64, QString> readList(const QDropEvent& event);
    void takeList(quint64 read, const std::expected<QByteArray, QString>& list);
    /// The drag that waits for this answer of the app, or null.
    [[nodiscard]] FileDrag* waitingFor(double id);
    /// Hides a text that is not true any more. Only a move of the pointer gives a new one.
    void check();
    void show(Plan plan);
    void end();
    /// The icon below the pointer, or an empty name.
    [[nodiscard]] QByteArray iconAt(QPointF at) const;
    [[nodiscard]] int kindOf(const QByteArray& name) const;
    [[nodiscard]] QVariant dataOf(const QByteArray& name, const char* role) const;

    QPointer<DesktopPlaces> m_places;
    QPointer<MonitorIconsModel> m_model;
    QPointF m_origin;
    QSizeF m_cellSize;
    QSizeF m_iconSize;
    bool m_acceptsFiles = false;
    QVariantList m_sameDiskFolders;
    /// The drag above this monitor.
    std::optional<Drag> m_drag;
    Plan m_shown;
    std::unique_ptr<DragListSource> m_lists;
    QPointer<QQuickWindow> m_window;
    /// The last event of the window, when it can give an enter, or null. It is not valid after its delivery, so only
    /// dragEnterEvent() uses it: an enter comes only from the event that the window delivers then.
    QDragMoveEvent* m_windowEvent = nullptr;
};

} // namespace PhosphorShellDesktop
