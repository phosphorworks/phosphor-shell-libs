// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArrayList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

namespace PhosphorServiceFiles {

/// The folder icons that `FileActions::moveInto()` reaches with a rename, because they are on the disk of the desktop
/// folder. A view moves files there without a question, and copies them to each other folder.
///
/// It looks at the disks in threads of its own, so no call waits for a disk. A folder with no answer is not in `names`:
/// one that is new, one whose disk does not answer within a second, and one that cannot be opened. A late answer still
/// counts.
class PHOSPHORSERVICEFILES_EXPORT SameDiskFolders : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SameDiskFolders)
    /// The desktop folder, as in `FileActions`. A change forgets the icons.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    /// The exact names of the icons on its disk, in the order of `look()`.
    Q_PROPERTY(QByteArrayList names READ names NOTIFY namesChanged)

public:
    explicit SameDiskFolders(QObject* parent = nullptr);
    ~SameDiskFolders() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);
    [[nodiscard]] QByteArrayList names() const;

    /// Looks at these icons, and forgets each other one. `folderNames` and `folderIds` are the roles `fileName` and
    /// `fileId` of the rows, as for `moveInto()`. Call it when the rows of the folders change. An icon with the same
    /// name and the same id keeps its answer until the new one comes, for a second at most. The object itself looks
    /// again when a disk comes or goes.
    Q_INVOKABLE void look(const QByteArrayList& folderNames, const QStringList& folderIds);

Q_SIGNALS:
    void folderChanged();
    void namesChanged();

private:
    class Looks;

    const std::unique_ptr<Looks> m_looks;
};

} // namespace PhosphorServiceFiles
