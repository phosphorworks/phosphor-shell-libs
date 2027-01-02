// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/IconKind.h>

#include <QAbstractListModel>
#include <QByteArrayList>
#include <QHash>

#include <algorithm>

/// A folder in memory: sorted names, with fine row signals.
class FilesModel : public QAbstractListModel
{
public:
    enum Roles {
        FileNameRole = Qt::UserRole + 1,
        LabelRole,
        HiddenRowRole,
        FileIdRole,
        KindRole,
    };

    explicit FilesModel(const QByteArrayList& names = {})
        : m_names(names)
    {
        std::ranges::sort(m_names);
    }

    [[nodiscard]] const QByteArrayList& names() const
    {
        return m_names;
    }

    void add(const QByteArray& name)
    {
        const auto place = std::ranges::lower_bound(m_names, name);
        const int row = int(place - m_names.begin());
        beginInsertRows({}, row, row);
        m_names.insert(row, name);
        endInsertRows();
    }

    void remove(const QByteArray& name)
    {
        const int row = int(m_names.indexOf(name));
        beginRemoveRows({}, row, row);
        m_names.removeAt(row);
        endRemoveRows();
    }

    void replaceAll(const QByteArrayList& names)
    {
        beginResetModel();
        m_names = names;
        endResetModel();
    }

    void reverse()
    {
        Q_EMIT layoutAboutToBeChanged();
        const QModelIndexList before = persistentIndexList();
        QModelIndexList after;
        for (const QModelIndex& old : before) {
            after.append(index(int(m_names.size()) - 1 - old.row()));
        }
        std::ranges::reverse(m_names);
        changePersistentIndexList(before, after);
        Q_EMIT layoutChanged();
    }

    /// Which file each name is. With no call, the model has no role `fileId`. A
    /// file that comes later needs its id before.
    void setIds(const QHash<QByteArray, QByteArray>& ids)
    {
        m_ids = ids;
        if (!m_names.isEmpty()) {
            Q_EMIT dataChanged(index(0), index(int(m_names.size()) - 1), {FileIdRole});
        }
    }

    /// What each name is, as `IconKind`. With no call, the model has no role
    /// `kind`. Call it before a view takes the model.
    void setKinds(const QHash<QByteArray, int>& kinds)
    {
        m_kinds = kinds;
    }

    void touch(int first, int last)
    {
        Q_EMIT dataChanged(index(first), index(last), {LabelRole});
    }

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_names.size());
    }

    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override
    {
        switch (role) {
        case FileNameRole:
            return m_names[index.row()];
        case LabelRole:
            return QString::fromUtf8(m_names[index.row()]).toUpper();
        case HiddenRowRole:
            return -7;
        case FileIdRole:
            return m_ids.value(m_names[index.row()]);
        case KindRole:
            return m_kinds.value(m_names[index.row()], PhosphorShellDesktop::IconKind::File);
        default:
            return {};
        }
    }

    [[nodiscard]] QHash<int, QByteArray> roleNames() const override
    {
        QHash<int, QByteArray> roles{{FileNameRole, "fileName"}, {LabelRole, "label"}, {HiddenRowRole, "row"}};
        if (!m_ids.isEmpty()) {
            roles.insert(FileIdRole, "fileId");
        }
        if (!m_kinds.isEmpty()) {
            roles.insert(KindRole, "kind");
        }
        return roles;
    }

private:
    QByteArrayList m_names;
    QHash<QByteArray, QByteArray> m_ids;
    QHash<QByteArray, int> m_kinds;
};
