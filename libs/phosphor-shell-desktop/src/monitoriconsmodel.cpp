// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/MonitorIconsModel.h>

#include "shownicons.h"

#include <algorithm>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

QHash<int, QByteArray> withPlaceRoles(QHash<int, QByteArray> roles)
{
    const QHash<int, QByteArray> own{
        {MonitorIconsModel::ColumnRole, "column"},
        {MonitorIconsModel::RowRole, "row"},
        {MonitorIconsModel::PlaceNameRole, "placeName"},
    };
    roles.removeIf([&own](const auto& role) {
        return std::ranges::contains(own, role.value());
    });
    roles.insert(own);
    return roles;
}

/// Tells each run of the rows for which `changed` is true.
template<typename Changed, typename Tell>
void forEachRun(int rows, Changed changed, Tell tell)
{
    int first = -1;
    for (int row = 0; row <= rows; ++row) {
        const bool is = row < rows && changed(row);
        if (is && first < 0) {
            first = row;
        } else if (!is && first >= 0) {
            tell(first, row - 1);
            first = -1;
        }
    }
}

} // namespace

MonitorIconsModel::MonitorIconsModel(const QString& monitor, const QHash<int, QByteArray>& sourceRoles, QObject* parent)
    : QAbstractListModel(parent)
    , m_monitor(monitor)
    , m_roles(withPlaceRoles(sourceRoles))
{
}

QString MonitorIconsModel::monitor() const
{
    return m_monitor;
}

int MonitorIconsModel::rowOf(const QVariant& name) const
{
    return rowNumbers().value(nameFrom(name), -1);
}

const QHash<QByteArray, int>& MonitorIconsModel::rowNumbers() const
{
    if (m_rowOf.size() != qsizetype(m_icons.size())) {
        m_rowOf.clear();
        m_rowOf.reserve(qsizetype(m_icons.size()));
        for (int row = 0; row < int(m_icons.size()); ++row) {
            m_rowOf.insert(m_icons[row].name, row);
        }
    }
    return m_rowOf;
}

int MonitorIconsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_icons.size());
}

QVariant MonitorIconsModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Icon& icon = m_icons[index.row()];
    switch (role) {
    case ColumnRole:
        return icon.column;
    case RowRole:
        return icon.row;
    case PlaceNameRole:
        return icon.name;
    default:
        return icon.source.data(role);
    }
}

QHash<int, QByteArray> MonitorIconsModel::roleNames() const
{
    return m_roles;
}

void MonitorIconsModel::reset(const QHash<int, QByteArray>& sourceRoles)
{
    const bool hadIcons = !m_icons.empty();
    beginResetModel();
    m_icons.clear();
    m_rowOf.clear();
    m_roles = withPlaceRoles(sourceRoles);
    endResetModel();
    if (hadIcons) {
        Q_EMIT countChanged();
    }
}

void MonitorIconsModel::removeOthers(const ShownIcons& shown, int monitor)
{
    const auto isHere = [&](int row) {
        const int index = shown.indexOf.value(m_icons[row].name, -1);
        return index >= 0 && shown.icons[index].place.monitor == monitor;
    };
    bool removed = false;
    for (int last = int(m_icons.size()) - 1; last >= 0; --last) {
        if (isHere(last)) {
            continue;
        }
        int first = last;
        while (first > 0 && !isHere(first - 1)) {
            --first;
        }
        beginRemoveRows({}, first, last);
        m_icons.erase(m_icons.begin() + first, m_icons.begin() + last + 1);
        // Many runs can go, so the numbers follow when somebody asks.
        m_rowOf.clear();
        endRemoveRows();
        removed = true;
        last = first;
    }
    if (removed) {
        Q_EMIT countChanged();
    }
}

void MonitorIconsModel::take(const ShownIcons& shown, int monitor)
{
    // What changed for each row. The source comes first, because a new source
    // row can change each role.
    std::vector<bool> newSource(m_icons.size());
    std::vector<bool> newPlace(m_icons.size());
    for (std::size_t row = 0; row < m_icons.size(); ++row) {
        Icon& icon = m_icons[row];
        const ShownIcons::Icon& now = shown.icons[shown.indexOf.value(icon.name)];
        newSource[row] = icon.source != now.source;
        newPlace[row] = icon.column != now.place.cell.column || icon.row != now.place.cell.row;
        icon.source = now.source;
        icon.column = now.place.cell.column;
        icon.row = now.place.cell.row;
    }
    const int rows = int(m_icons.size());
    forEachRun(
        rows,
        [&](int row) {
            return newSource[row];
        },
        [this](int first, int last) {
            Q_EMIT dataChanged(index(first), index(last));
        });
    forEachRun(
        rows,
        [&](int row) {
            return newPlace[row] && !newSource[row];
        },
        [this](int first, int last) {
            Q_EMIT dataChanged(index(first), index(last), {ColumnRole, RowRole});
        });

    std::vector<Icon> added;
    const QHash<QByteArray, int>& here = rowNumbers();
    for (const ShownIcons::Icon& icon : shown.icons) {
        if (icon.place.monitor == monitor && !here.contains(icon.name)) {
            added.push_back({icon.name, icon.place.cell.column, icon.place.cell.row, icon.source});
        }
    }
    if (added.empty()) {
        return;
    }
    beginInsertRows({}, rows, rows + int(added.size()) - 1);
    for (Icon& icon : added) {
        m_rowOf.insert(icon.name, int(m_icons.size()));
        m_icons.push_back(std::move(icon));
    }
    endInsertRows();
    Q_EMIT countChanged();
}

void MonitorIconsModel::sourceChanged(int first, int last, const QList<int>& roles)
{
    std::vector<bool> changed(m_icons.size());
    std::ranges::transform(m_icons, changed.begin(), [first, last](const Icon& icon) {
        return icon.source.isValid() && icon.source.row() >= first && icon.source.row() <= last;
    });
    forEachRun(
        int(changed.size()),
        [&changed](int row) {
            return bool(changed[row]);
        },
        [&](int from, int to) {
            Q_EMIT dataChanged(index(from), index(to), roles);
        });
}

} // namespace PhosphorShellDesktop
