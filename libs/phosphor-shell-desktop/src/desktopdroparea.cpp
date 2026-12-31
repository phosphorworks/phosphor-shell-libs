// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desktopdroparea.h"

#include "shownicons.h"

#include <PhosphorShellDesktop/IconKind.h>

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QRectF>

#include <algorithm>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

Qt::DropAction answerFor(DropAction::Action action)
{
    return action == DropAction::CopyToDesktop || action == DropAction::CopyToFolder ? Qt::CopyAction : Qt::MoveAction;
}

} // namespace

DesktopDropArea::DesktopDropArea(QQuickItem* parent)
    : QQuickItem(parent)
{
    setFlag(ItemAcceptsDrops);
    connect(this, &DesktopDropArea::iconsChanged, this, &DesktopDropArea::check);
    connect(this, &DesktopDropArea::originChanged, this, &DesktopDropArea::check);
    connect(this, &DesktopDropArea::cellSizeChanged, this, &DesktopDropArea::check);
    connect(this, &DesktopDropArea::iconSizeChanged, this, &DesktopDropArea::check);
    connect(this, &DesktopDropArea::acceptsFilesChanged, this, &DesktopDropArea::check);
    connect(this, &DesktopDropArea::sameDiskFoldersChanged, this, &DesktopDropArea::check);
}

DesktopPlaces* DesktopDropArea::places() const
{
    return m_places;
}

void DesktopDropArea::setPlaces(DesktopPlaces* places)
{
    if (m_places == places) {
        return;
    }
    if (m_places) {
        m_places->disconnect(this);
    }
    m_places = places;
    if (places) {
        connect(places, &DesktopPlaces::iconsChanged, this, &DesktopDropArea::check);
        connect(places, &DesktopPlaces::lockedChanged, this, &DesktopDropArea::check);
    }
    Q_EMIT placesChanged();
}

int DesktopDropArea::action() const
{
    return m_shown.action;
}

int DesktopDropArea::count() const
{
    return int(m_shown.icons.size());
}

QString DesktopDropArea::label() const
{
    return m_shown.icons.size() == 1 ? dataOf(m_shown.icons.front().name, "label").toString() : QString();
}

QVariant DesktopDropArea::target() const
{
    return m_shown.target.name.isEmpty() ? QVariant() : QVariant(m_shown.target.name);
}

QString DesktopDropArea::targetLabel() const
{
    return m_shown.target.name.isEmpty() ? QString() : dataOf(m_shown.target.name, "label").toString();
}

QPointF DesktopDropArea::pointer() const
{
    return m_drag ? m_drag->pointer : QPointF();
}

void DesktopDropArea::dragEnterEvent(QDragEnterEvent* event)
{
    end();
    // The desktop takes nothing from other programs.
    const auto* const data = qobject_cast<const IconDragData*>(event->mimeData());
    if (!data) {
        event->ignore();
        return;
    }
    m_drag = Drag{.icons = data->icons(), .grabbed = data->grabbed()};
    follow(event);
    // An item that refuses here gets no moves.
    event->accept();
}

void DesktopDropArea::dragMoveEvent(QDragMoveEvent* event)
{
    follow(event);
}

void DesktopDropArea::dragLeaveEvent(QDragLeaveEvent* event)
{
    end();
    event->accept();
}

void DesktopDropArea::dropEvent(QDropEvent* event)
{
    // The answer stays the one of the last move. A source can wait for a long time after another one.
    event->setDropAction(answerFor(m_shown.action));
    event->accept();
    if (!m_drag) {
        return;
    }
    check();
    const Plan plan = m_shown;
    const QPointF at = m_drag->pointer - m_origin;
    end();
    if (plan.action == DropAction::Refuse) {
        return;
    }
    QVariantList names;
    QStringList ids;
    for (const DraggedIcon& icon : plan.icons) {
        names.append(icon.name);
        ids.append(icon.fileId);
    }
    Q_EMIT iconsDropped(plan.action, names, ids, plan.grabbed,
                        plan.target.name.isEmpty() ? QVariant() : QVariant(plan.target.name), plan.target.fileId,
                        (at.x() - m_iconSize.width() / 2) / m_cellSize.width(),
                        (at.y() - m_iconSize.height() / 2) / m_cellSize.height());
}

void DesktopDropArea::follow(QDragMoveEvent* event)
{
    if (!m_drag) {
        event->ignore();
        return;
    }
    m_drag->modifiers = event->modifiers();
    if (m_drag->pointer != event->position()) {
        m_drag->pointer = event->position();
        Q_EMIT pointerChanged();
    }
    show(planNow());
    event->setDropAction(answerFor(m_shown.action));
    event->setAccepted(m_shown.action != DropAction::Refuse);
}

DesktopDropArea::Plan DesktopDropArea::planNow() const
{
    Plan plan;
    if (!m_drag || !m_places || !m_model || m_cellSize.isEmpty()) {
        return plan;
    }
    IconDragState state{.acceptsFiles = m_acceptsFiles,
                        .isLocked = m_places->isLocked(),
                        .modifiers = m_drag->modifiers};
    for (int i = 0; i < int(m_drag->icons.size()); ++i) {
        const DraggedIcon& icon = m_drag->icons[i];
        // The file went away, or another one has its name now.
        if (!m_places->hasIcon(icon.name) || dataOf(icon.name, "fileId").toString() != icon.fileId) {
            continue;
        }
        if (i == m_drag->grabbed) {
            plan.grabbed = int(plan.icons.size());
        }
        plan.icons.push_back(icon);
        const int kind = kindOf(icon.name);
        state.hasTrash |= kind == IconKind::Trash;
        state.hasAppLink |= kind == IconKind::AppLink;
        state.hasFile |= kind != IconKind::Trash && kind != IconKind::AppLink;
    }
    if (plan.icons.empty()) {
        return plan;
    }
    const DraggedIcon below{iconAt(m_drag->pointer - m_origin), {}};
    if (!below.name.isEmpty()) {
        const int kind = kindOf(below.name);
        state.target = kind == IconKind::Trash ? DropTarget::Trash
            : kind == IconKind::Folder         ? DropTarget::Folder
                                               : DropTarget::Desktop;
        state.isOntoItself = std::ranges::contains(plan.icons, below.name, &DraggedIcon::name);
        state.isSameDisk = std::ranges::contains(m_sameDiskFolders, below.name, &nameFrom);
    }
    plan.action = planIconDrop(state);
    switch (plan.action) {
    case DropAction::MoveToFolder:
    case DropAction::CopyToFolder:
    case DropAction::MoveToTrash:
    case DropAction::RemoveLinks:
        plan.target = {below.name, dataOf(below.name, "fileId").toString()};
        break;
    case DropAction::Refuse:
    case DropAction::Place:
    case DropAction::CopyToDesktop:
        break;
    }
    return plan;
}

void DesktopDropArea::check()
{
    if (m_drag && m_shown.action != DropAction::Refuse && planNow() != m_shown) {
        show({});
    }
}

void DesktopDropArea::show(Plan plan)
{
    if (plan == m_shown) {
        return;
    }
    m_shown = std::move(plan);
    Q_EMIT planChanged();
}

void DesktopDropArea::end()
{
    const bool moves = !pointer().isNull();
    m_drag.reset();
    show({});
    if (moves) {
        Q_EMIT pointerChanged();
    }
}

QByteArray DesktopDropArea::iconAt(QPointF at) const
{
    // The last one is in front.
    for (int row = m_model->rowCount() - 1; row >= 0; --row) {
        const QModelIndex index = m_model->index(row);
        const QPointF corner(index.data(MonitorIconsModel::ColumnRole).toDouble() * m_cellSize.width(),
                             index.data(MonitorIconsModel::RowRole).toDouble() * m_cellSize.height());
        if (QRectF(corner, m_iconSize).contains(at)) {
            return index.data(MonitorIconsModel::PlaceNameRole).toByteArray();
        }
    }
    return {};
}

int DesktopDropArea::kindOf(const QByteArray& name) const
{
    const QVariant kind = dataOf(name, "kind");
    return kind.isValid() ? kind.toInt() : int(IconKind::File);
}

QVariant DesktopDropArea::dataOf(const QByteArray& name, const char* role) const
{
    return m_places ? m_places->iconData(name, role) : QVariant();
}

} // namespace PhosphorShellDesktop
