// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "dropplan.h"
#include "icondrag.h"

#include <PhosphorShellDesktop/DesktopPlaces.h>
#include <PhosphorShellDesktop/MonitorIconsModel.h>

#include <QPointer>
#include <QQuickItem>
#include <QSizeF>

#include <optional>

namespace PhosphorShellDesktop {

/// Takes the icons that the user drags above one monitor.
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
    /// How many icons the drag has, and the text of the only one.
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

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Plan
    {
        DropAction::Action action = DropAction::Refuse;
        std::vector<DraggedIcon> icons;
        int grabbed = 0;
        DraggedIcon target;

        bool operator==(const Plan&) const = default;
    };
    struct Drag
    {
        std::vector<DraggedIcon> icons;
        int grabbed = 0;
        QPointF pointer = {};
        Qt::KeyboardModifiers modifiers = {};
    };

    /// Shows what a release does now, and answers with it.
    void follow(QDragMoveEvent* event);
    [[nodiscard]] Plan planNow() const;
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
};

} // namespace PhosphorShellDesktop
