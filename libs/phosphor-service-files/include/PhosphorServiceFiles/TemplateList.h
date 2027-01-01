// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArrayList>
#include <QObject>
#include <QStringList>

#include <memory>

namespace PhosphorServiceFiles {

class FolderScanner;

/// The files in the folder of the templates (`XDG_TEMPLATES_DIR`), for the entries "New file" of a menu.
///
/// It follows the changes of other programs, and a thread of its own reads the folder. The three lists have one value
/// for each template, in the same order, and `changed()` comes for all of them at the same time. They are empty until
/// the first read ends, when the folder is missing or cannot be read, and when it is the home folder.
///
/// It has the first 100 plain files in the order of their names. It leaves out folders, links, `.desktop` files, and
/// hidden and backup files.
class PHOSPHORSERVICEFILES_EXPORT TemplateList : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TemplateList)
    /// The names with no extension, such as "Letter" for "Letter.odt". They are safe to show. Where two would be equal,
    /// both are the full name. Two full names can still look the same, such as two with another invalid byte.
    Q_PROPERTY(QStringList labels READ labels NOTIFY changed)
    /// The exact bytes of the paths, for `FileActions::makeFromTemplate()`. In QML, each one is an `ArrayBuffer`.
    Q_PROPERTY(QByteArrayList paths READ paths NOTIFY changed)
    /// Which files these are, for `FileActions::makeFromTemplate()`.
    Q_PROPERTY(QStringList fileIds READ fileIds NOTIFY changed)

public:
    /// The most templates in the list.
    static constexpr int kMaxTemplates = 100;

    explicit TemplateList(QObject* parent = nullptr);
    ~TemplateList() override;

    [[nodiscard]] QStringList labels() const;
    [[nodiscard]] QByteArrayList paths() const;
    [[nodiscard]] QStringList fileIds() const;

    /// Reads the path of the folder and the folder again, such as after a mount over it.
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void changed();

private:
    /// The values of the properties.
    struct Lists
    {
        QStringList labels;
        QByteArrayList paths;
        QStringList fileIds;

        bool operator==(const Lists&) const = default;
    };

    void takeResult();
    void setLists(Lists lists);

    std::unique_ptr<FolderScanner> m_scanner;
    QString m_folder;
    Lists m_lists;
};

} // namespace PhosphorServiceFiles
