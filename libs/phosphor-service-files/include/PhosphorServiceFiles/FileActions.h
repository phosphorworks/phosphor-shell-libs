// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QObject>
#include <QString>

#include <memory>

namespace PhosphorServiceFiles {

/// The end of one action, as plain data.
struct PHOSPHORSERVICEFILES_EXPORT FileActionResult
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::FileAction action MEMBER action)
    Q_PROPERTY(bool isUndo MEMBER isUndo)
    Q_PROPERTY(PhosphorServiceFiles::FileActionError error MEMBER error)
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(PhosphorServiceFiles::FileNameError nameError MEMBER nameError)
    Q_PROPERTY(PhosphorServiceFiles::FolderState folderState MEMBER folderState)
    Q_PROPERTY(QString reason MEMBER reason)

public:
    /// What the call returned.
    quint64 id = 0;
    /// What the call did. For an undo, it is the action that was undone.
    FileAction action = FileAction::NoAction;
    bool isUndo = false;
    FileActionError error = FileActionError::NoError;
    /// The exact bytes of the name that the entry has now (`FileEntry::fileName`).
    /// After the undo of a new entry, it is the name of the removed entry.
    /// After a failure, it is empty. But when another program took the old
    /// name of an entry during the action, the entry has this name now.
    QByteArray fileName;
    /// Only for `InvalidName`.
    FileNameError nameError = FileNameError::Empty;
    /// Only for `FolderUnusable`: why, as in `DesktopFolderModel::state`.
    FolderState folderState = FolderState::Ready;
    /// Why the action failed, in English, for a log. It is not a text for the
    /// user.
    QString reason;
};

/// Acts on the files of one folder, normally `DesktopFolderModel::folder`.
///
/// Each call returns at once with an id. The actions run in a thread of their
/// own, in the order of the calls, and each one gives `finished()` with its id.
/// No action replaces an entry, follows a link or deletes a file with content.
/// The README tells what other programs can still do during an action.
///
/// The destructor and the exit of the program let the action that runs come to
/// its end, for 500 ms at most. An action that has not started does not run.
class PHOSPHORSERVICEFILES_EXPORT FileActions : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileActions)
    /// The absolute path of the folder. A change counts for later calls. The
    /// home folder is refused.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    /// True when `undo()` has an action to take back. It changes with the end
    /// of an action, just before `finished()`.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoActionChanged)
    /// The action that the next `undo()` takes back, or `NoAction`.
    Q_PROPERTY(PhosphorServiceFiles::FileAction undoAction READ undoAction NOTIFY undoActionChanged)

public:
    explicit FileActions(QObject* parent = nullptr);
    ~FileActions() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] FileAction undoAction() const;

    /// Makes an empty folder. When the name is taken, it gets the next free
    /// number: "New folder 2". A name that is too long gets shorter.
    Q_INVOKABLE quint64 makeFolder(const QString& baseName);
    /// Makes an empty file. The number goes before the extension.
    Q_INVOKABLE quint64 makeTextFile(const QString& baseName);
    /// Gives an entry a new name. `fileName` has the exact bytes of the old
    /// one. A name that is taken gives `Exists`. The same name is a success
    /// with no undo step.
    Q_INVOKABLE quint64 rename(const QByteArray& fileName, const QString& newName);
    /// Makes a symbolic link to an entry, with its absolute path. The link gets
    /// a number like a new folder. A link to a link leads to that link.
    Q_INVOKABLE quint64 makeLink(const QByteArray& fileName, const QString& baseName);
    /// Takes back the last action that is not undone, also one of a call that
    /// still waits. 50 actions can be undone. It works in the folder of that
    /// action. An undo that fails leaves the entry as it is, and its action
    /// cannot be undone again. When another program takes the name of the entry
    /// during the undo, the entry can have another name after the failure, and
    /// `FileActionResult::fileName` tells it.
    Q_INVOKABLE quint64 undo();

Q_SIGNALS:
    void folderChanged();
    void undoActionChanged();
    void finished(const PhosphorServiceFiles::FileActionResult& result);

private:
    struct Queue;

    quint64 start(FileAction action, const QByteArray& entry, const QString& name);

    std::unique_ptr<Queue> m_queue;
    QString m_folder;
    FileAction m_undoAction = FileAction::NoAction;
};

} // namespace PhosphorServiceFiles
