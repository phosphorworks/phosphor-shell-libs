// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/IconKind.h>

#include <QAbstractListModel>
#include <QByteArray>
#include <QString>

#include <utility>
#include <vector>

/// One file with each role that the view reads.
struct IconFile
{
    QByteArray fileName;
    int kind = PhosphorShellDesktop::IconKind::File;
    QString icon = {};
    QString path = {};
    double modified = 1;
    bool isSymlink = false;
    bool mayLaunch = false;
    /// Empty: the name of the file.
    QString label = {};
};

/// A folder in memory for the view. The rows keep the order of the caller.
class IconFilesModel : public QAbstractListModel
{
public:
    enum Roles {
        FileNameRole = Qt::UserRole + 1,
        NameRole,
        LabelRole,
        KindRole,
        IconRole,
        PathRole,
        ModifiedRole,
        IsSymlinkRole,
        MayLaunchRole,
    };

    explicit IconFilesModel(std::vector<IconFile> files = {})
        : m_files(std::move(files))
    {
    }

    void add(const IconFile& file)
    {
        const int row = rowCount();
        beginInsertRows({}, row, row);
        m_files.push_back(file);
        endInsertRows();
    }

    void remove(const QByteArray& name)
    {
        const int row = rowOf(name);
        beginRemoveRows({}, row, row);
        m_files.erase(m_files.begin() + row);
        endRemoveRows();
    }

    /// A new name is a remove and an insert, as in the folder model.
    void rename(const QByteArray& from, const QByteArray& to)
    {
        IconFile file = m_files[rowOf(from)];
        remove(from);
        file.fileName = to;
        add(file);
    }

    void change(const QByteArray& name, const IconFile& file)
    {
        const int row = rowOf(name);
        m_files[row] = file;
        Q_EMIT dataChanged(index(row), index(row));
    }

    [[nodiscard]] int rowOf(const QByteArray& name) const
    {
        for (int row = 0; row < rowCount(); ++row) {
            if (m_files[row].fileName == name) {
                return row;
            }
        }
        return -1;
    }

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_files.size());
    }

    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override
    {
        ++reads;
        const IconFile& file = m_files[index.row()];
        const QString name = QString::fromUtf8(file.fileName);
        switch (role) {
        case FileNameRole:
            return file.fileName;
        case NameRole:
            return name;
        case LabelRole:
            return file.label.isEmpty() ? name : file.label;
        case KindRole:
            return file.kind;
        case IconRole:
            return file.icon;
        case PathRole:
            return file.path;
        case ModifiedRole:
            return file.modified;
        case IsSymlinkRole:
            return file.isSymlink;
        case MayLaunchRole:
            return file.mayLaunch;
        default:
            return {};
        }
    }

    [[nodiscard]] QHash<int, QByteArray> roleNames() const override
    {
        return {{FileNameRole, "fileName"}, {NameRole, "name"},           {LabelRole, "label"},
                {KindRole, "kind"},         {IconRole, "icon"},           {PathRole, "path"},
                {ModifiedRole, "modified"}, {IsSymlinkRole, "isSymlink"}, {MayLaunchRole, "mayLaunch"}};
    }

    /// Counts the calls of data().
    mutable int reads = 0;

private:
    std::vector<IconFile> m_files;
};
