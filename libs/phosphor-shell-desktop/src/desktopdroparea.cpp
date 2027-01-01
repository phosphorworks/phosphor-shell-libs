// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desktopdroparea.h"

#include "shownicons.h"

#include <PhosphorShellDesktop/IconKind.h>
#include <PhosphorWayland/DragOfferReader.h>

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QLoggingCategory>
#include <QMimeData>
#include <QQuickWindow>
#include <QRectF>

#include <algorithm>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

Q_LOGGING_CATEGORY(lcDrop, "phosphor.shell.desktop.drop")

void logRefusal(const QString& reason)
{
    qCInfo(lcDrop, "The desktop refuses the files of another program: %s", qUtf8Printable(reason));
}

bool isOwnDrag(const QDropEvent& event)
{
    return qobject_cast<const IconDragData*>(event.mimeData()) != nullptr;
}

QByteArrayList namesFrom(const QVariantList& values)
{
    QByteArrayList names;
    names.reserve(values.size());
    for (const QVariant& value : values) {
        names.append(nameFrom(value));
    }
    return names;
}

/// The answer to a drag of the icons. The one to another program is always "copy".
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
    return int(m_shown.icons.size() + m_shown.paths.size());
}

QString DesktopDropArea::label() const
{
    if (m_shown.paths.size() == 1) {
        return m_shown.pathLabel;
    }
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
    QDragMoveEvent* const windowEvent = std::exchange(m_windowEvent, nullptr);
    if (const auto* const data = qobject_cast<const IconDragData*>(event->mimeData())) {
        m_drag = Drag{.icons = data->icons(), .grabbed = data->grabbed()};
    } else if (!m_acceptsFiles || !m_model || !event->mimeData()->hasFormat(QStringLiteral("text/uri-list"))) {
        event->ignore();
        return;
    } else {
        const std::expected<quint64, QString> read = readList(*event);
        if (!read) {
            logRefusal(read.error());
            event->ignore();
            return;
        }
        m_drag = Drag{.files = FileDrag{.read = *read}};
        // When this enter is a motion inside the window, Qt takes the yes from below and gives the action of the event
        // of the window. This can be "move". Else a move follows at once, with the real answer.
        if (windowEvent) {
            windowEvent->setDropAction(Qt::CopyAction);
        }
    }
    follow(event);
    // An item that refuses here gets no moves.
    event->accept();
    if (m_drag->files) {
        m_drag->files->isAccepted = true;
        m_lists->answerOnlyCopy(*event);
    }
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
    const bool isOurs = isOwnDrag(*event);
    // The answer stays the one of the last move. A source can wait for a long time after another one.
    event->setDropAction(isOurs ? answerFor(m_shown.action) : Qt::CopyAction);
    const bool isKnown = m_drag ? isOfDrag(*event) : isOurs;
    // Qt puts "move" in place of "copy" when the other program does not allow a copy any more. After a yes, a drop that
    // does nothing gets its "copy" too, because a source without an answer can wait until the next drag.
    if (!isKnown || (!isOurs && (!m_drag->files->isAccepted || event->dropAction() != Qt::CopyAction))) {
        event->ignore();
        end();
        return;
    }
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
    const double column = (at.x() - m_iconSize.width() / 2) / m_cellSize.width();
    const double row = (at.y() - m_iconSize.height() / 2) / m_cellSize.height();
    if (!isOurs) {
        const QVariantList paths(plan.paths.begin(), plan.paths.end());
        if (plan.target.name.isEmpty()) {
            Q_EMIT filesDropped(paths, plan.action == DropAction::MoveToDesktop, column, row);
        } else {
            Q_EMIT filesDroppedInto(paths, plan.action == DropAction::MoveToFolder, plan.target.name,
                                    plan.target.fileId);
        }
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
                        column, row);
}

void DesktopDropArea::itemChange(ItemChange change, const ItemChangeData& value)
{
    if (change == ItemSceneChange) {
        end();
        m_lists.reset();
        m_windowEvent = nullptr;
        if (m_window) {
            m_window->removeEventFilter(this);
        }
        m_window = value.window;
        if (m_window) {
            m_window->installEventFilter(this);
        }
    }
    QQuickItem::itemChange(change, value);
}

bool DesktopDropArea::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_window) {
        const bool canEnter = event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove;
        m_windowEvent = canEnter ? static_cast<QDragMoveEvent*>(event) : nullptr;
    }
    return QQuickItem::eventFilter(watched, event);
}

void DesktopDropArea::setListSource(std::unique_ptr<DragListSource> source)
{
    m_lists = std::move(source);
    connect(m_lists.get(), &DragListSource::finished, this, &DesktopDropArea::takeList);
}

std::expected<quint64, QString> DesktopDropArea::readList(const QDropEvent& event)
{
    if (!event.possibleActions().testFlag(Qt::CopyAction)) {
        return std::unexpected(QStringLiteral("The other program does not allow a copy."));
    }
    if (!m_lists) {
        setListSource(DragListSource::make(window()));
    }
    return m_lists->read(event);
}

void DesktopDropArea::takeList(quint64 read, const std::expected<QByteArray, QString>& list)
{
    if (!m_drag || !m_drag->files || m_drag->files->read != read) {
        return;
    }
    if (!list) {
        if (!list.error().isEmpty()) {
            logRefusal(list.error());
        }
        return;
    }
    static quint64 lastRequest = 0;
    m_drag->files->request = ++lastRequest;
    m_drag->files->hasLineEnd = PhosphorWayland::DragOfferReader::endsWithLineEnd(*list);
    Q_EMIT dragListRead(double(lastRequest), *list);
}

DesktopDropArea::FileDrag* DesktopDropArea::waitingFor(double id)
{
    const bool waits = m_drag && m_drag->files && m_drag->files->request != 0 && double(m_drag->files->request) == id;
    return waits ? &*m_drag->files : nullptr;
}

void DesktopDropArea::setDragList(double id, const QVariantList& paths, const QString& label,
                                  const QVariantList& refusedFolders)
{
    FileDrag* const files = waitingFor(id);
    if (!files) {
        return;
    }
    files->request = 0;
    QByteArrayList all = namesFrom(paths);
    if (all.isEmpty() || !std::ranges::all_of(all, [](const QByteArray& path) {
            return path.startsWith('/');
        })) {
        logRefusal(QStringLiteral("The app gave no list of absolute paths."));
        return;
    }
    if (all.size() == 1 && label.isEmpty()) {
        logRefusal(QStringLiteral("The app gave no name for the only file."));
        return;
    }
    QByteArrayList refused = namesFrom(refusedFolders);
    if (std::ranges::any_of(refused, [](const QByteArray& name) {
            return name.isEmpty() || name.contains('/');
        })) {
        logRefusal(QStringLiteral("A refused folder is not the name of an icon."));
        return;
    }
    files->paths = std::move(all);
    files->label = label;
    files->refusedFolders = std::move(refused);
}

void DesktopDropArea::refuseDragList(double id, const QString& reason)
{
    if (FileDrag* const files = waitingFor(id)) {
        files->request = 0;
        logRefusal(reason);
    }
}

bool DesktopDropArea::isOfDrag(const QDropEvent& event) const
{
    const bool isOurs = isOwnDrag(event);
    if (!m_drag->files) {
        return isOurs;
    }
    return !isOurs && m_lists && m_lists->isReadOf(m_drag->files->read, event);
}

void DesktopDropArea::follow(QDragMoveEvent* event)
{
    const bool isOurs = isOwnDrag(*event);
    if (!isOurs) {
        event->setDropAction(Qt::CopyAction);
    }
    if (!m_drag) {
        event->ignore();
        return;
    }
    if (!isOfDrag(*event)) {
        if (m_drag->files) {
            m_drag->files->isAccepted = false;
        }
        show({});
        event->ignore();
        return;
    }
    m_drag->modifiers = event->modifiers();
    if (m_drag->files) {
        m_drag->files->allowed = event->possibleActions();
    }
    if (m_drag->pointer != event->position()) {
        m_drag->pointer = event->position();
        Q_EMIT pointerChanged();
    }
    show(planNow());
    if (isOurs) {
        event->setDropAction(answerFor(m_shown.action));
    }
    event->setAccepted(m_shown.action != DropAction::Refuse);
    if (m_drag->files) {
        m_drag->files->isAccepted = event->isAccepted();
        if (event->isAccepted()) {
            m_lists->answerOnlyCopy(*event);
        }
    }
}

DesktopDropArea::Plan DesktopDropArea::planNow() const
{
    Plan plan;
    if (!m_drag || !m_places || !m_model || m_cellSize.isEmpty()) {
        return plan;
    }
    if (m_drag->files) {
        return planFiles();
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
        state.target = targetOf(below.name);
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
    case DropAction::MoveToDesktop:
        break;
    }
    return plan;
}

DesktopDropArea::Plan DesktopDropArea::planFiles() const
{
    const FileDrag& files = *m_drag->files;
    if (files.paths.isEmpty()) {
        return {};
    }
    const QByteArray below = iconAt(m_drag->pointer - m_origin);
    const DropAction::Action action = planFileDrop({.target = targetOf(below),
                                                    .acceptsFiles = m_acceptsFiles,
                                                    .allowsCopy = files.allowed.testFlag(Qt::CopyAction),
                                                    .allowsMove = files.allowed.testFlag(Qt::MoveAction),
                                                    .hasLineEnd = files.hasLineEnd,
                                                    .isOntoItself = files.refusedFolders.contains(below),
                                                    .modifiers = m_drag->modifiers});
    if (action == DropAction::Refuse) {
        return {};
    }
    Plan plan;
    plan.action = action;
    plan.paths = files.paths;
    plan.pathLabel = files.label;
    if (action == DropAction::CopyToFolder || action == DropAction::MoveToFolder) {
        plan.target = {below, dataOf(below, "fileId").toString()};
    }
    return plan;
}

DropTarget DesktopDropArea::targetOf(const QByteArray& name) const
{
    if (name.isEmpty()) {
        return DropTarget::Desktop;
    }
    const int kind = kindOf(name);
    return kind == IconKind::Trash ? DropTarget::Trash
        : kind == IconKind::Folder ? DropTarget::Folder
                                   : DropTarget::Desktop;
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
    const bool reads = m_drag && m_drag->files;
    m_drag.reset();
    if (reads && m_lists) {
        m_lists->cancel();
    }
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
