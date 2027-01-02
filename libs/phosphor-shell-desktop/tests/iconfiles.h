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
    double changed = 1;
    bool isSymlink = false;
    bool mayLaunch = false;
    bool isSystemApp = false;
    /// Empty: the name of the file.
    QString label = {};
    /// Which file it is. Empty: a new file with an id of its own.
    QString id = {};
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
        ChangedRole,
        IsSymlinkRole,
        MayLaunchRole,
        FileIdRole,
        IsSystemAppRole,
    };

    explicit IconFilesModel(std::vector<IconFile> files = {})
        : m_files(std::move(files))
    {
        for (IconFile& file : m_files) {
            identify(file);
        }
    }

    void add(const IconFile& file)
    {
        const int row = rowCount();
        beginInsertRows({}, row, row);
        m_files.push_back(file);
        identify(m_files.back());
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
        const QString id = m_files[row].id;
        m_files[row] = file;
        m_files[row].id = file.id.isEmpty() ? id : file.id;
        Q_EMIT dataChanged(index(row), index(row));
    }

    /// A program saves the file as a new one with the same name.
    void replace(const QByteArray& name)
    {
        IconFile file = m_files[rowOf(name)];
        file.id = newId();
        change(name, file);
    }

    [[nodiscard]] QString idOf(const QByteArray& name) const
    {
        return m_files[rowOf(name)].id;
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
        case ChangedRole:
            return file.changed;
        case IsSymlinkRole:
            return file.isSymlink;
        case MayLaunchRole:
            return file.mayLaunch;
        case IsSystemAppRole:
            return file.isSystemApp;
        case FileIdRole:
            return file.id;
        default:
            return {};
        }
    }

    [[nodiscard]] QHash<int, QByteArray> roleNames() const override
    {
        QHash<int, QByteArray> roles{{FileNameRole, "fileName"},
                                     {NameRole, "name"},
                                     {LabelRole, "label"},
                                     {KindRole, "kind"},
                                     {IconRole, "icon"},
                                     {PathRole, "path"},
                                     {ModifiedRole, "modified"},
                                     {ChangedRole, "changed"},
                                     {IsSymlinkRole, "isSymlink"},
                                     {MayLaunchRole, "mayLaunch"},
                                     {IsSystemAppRole, "isSystemApp"}};
        if (hasIds) {
            roles.insert(FileIdRole, "fileId");
        }
        return roles;
    }

    /// Counts the calls of data().
    mutable int reads = 0;
    /// False for a source with no role `fileId`. Set it before the first use.
    bool hasIds = true;

private:
    QString newId()
    {
        return QStringLiteral("file %1").arg(++m_lastId);
    }

    void identify(IconFile& file)
    {
        if (file.id.isEmpty()) {
            file.id = newId();
        }
    }

    int m_lastId = 0;
    std::vector<IconFile> m_files;
};
