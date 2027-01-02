// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArrayList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

namespace PhosphorServiceFiles {

/// What the rows of `DesktopFolderModel` do not tell about one or several entries, as plain data.
struct PHOSPHORSERVICEFILES_EXPORT FilePropertiesResult
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::FileActionError error MEMBER error)
    Q_PROPERTY(PhosphorServiceFiles::FileNameError nameError MEMBER nameError)
    Q_PROPERTY(PhosphorServiceFiles::FolderState folderState MEMBER folderState)
    Q_PROPERTY(QString reason MEMBER reason)
    Q_PROPERTY(QString typeText MEMBER typeText)
    Q_PROPERTY(bool isAccessKnown MEMBER isAccessKnown)
    Q_PROPERTY(bool canRead MEMBER canRead)
    Q_PROPERTY(bool canChange MEMBER canChange)

public:
    /// What the call returned.
    quint64 id = 0;
    /// `ChangedSince` when a name has another file now. With an error, there are no facts and no size.
    FileActionError error = FileActionError::NoError;
    /// Only for `InvalidName`.
    FileNameError nameError = FileNameError::Empty;
    /// Only for `FolderUnusable`.
    FolderState folderState = FolderState::Ready;
    /// In English, for a log.
    QString reason;
    /// The name of the type in the language of the user, such as "plain text document". It is safe to show. Empty when
    /// the MIME database has none, for a link, and when several entries have more than one type.
    QString typeText;
    /// False for a link, and when the system does not tell the rights. The two values below then mean nothing.
    bool isAccessKnown = false;
    /// The user can read the file, or list the folder and go into it. For several entries, each one.
    bool canRead = false;
    /// The user can write into the file, or change the entries of the folder. For several entries, each one.
    bool canChange = false;

    [[nodiscard]] bool operator==(const FilePropertiesResult&) const = default;
};

/// Reads the type, the rights and the size of entries of one folder, for a dialog with their properties. It changes
/// nothing and follows no link.
///
/// It works in threads of its own, so no call waits for a disk. Only the newest `read()` counts: after `stop()`, a new
/// `read()` or another `folder`, no signal of an older one comes, also when its disk hangs.
class PHOSPHORSERVICEFILES_EXPORT FileProperties : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileProperties)
    /// The folder of the entries, as in `FileActions`. A change stops the read.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)

public:
    explicit FileProperties(QObject* parent = nullptr);
    ~FileProperties() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);

    /// Reads the entries, and ends the read before it. `fileNames` and `fileIds` are the roles `fileName` and `fileId`
    /// of the rows. It gives the `id` of the signals, which come after the return.
    Q_INVOKABLE quint64 read(const QByteArrayList& fileNames, const QStringList& fileIds);
    /// Ends the read. Call it when the dialog closes, because the size of a large folder takes long.
    Q_INVOKABLE void stop();

Q_SIGNALS:
    void folderChanged();
    /// One time for each read, before the size.
    void found(const PhosphorServiceFiles::FilePropertiesResult& result);
    /// The bytes of all files in the entries together. A file with several names in them counts one time. It comes only
    /// when each part has a size: not for a link, for a part that cannot be read, or for one that is on another mount.
    /// A link inside of a folder counts as 0.
    void sized(quint64 id, quint64 size);
    /// The read ended, and there is no `sized()` for it. It comes only after a `found()` with no error. An entry that
    /// goes away during the count also gives it, so a later read can have a size.
    void unsized(quint64 id);

private:
    class Reads;

    const std::unique_ptr<Reads> m_reads;
};

} // namespace PhosphorServiceFiles
