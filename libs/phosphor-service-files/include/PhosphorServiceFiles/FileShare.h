// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <chrono>
#include <memory>

namespace PhosphorServiceFiles {

/// The most files of one drag that a program in a sandbox can read. They are open until the portal
/// has them or the drag ends. When the portal hangs, those of one message stay open until the next
/// drag that can be shared.
inline constexpr qsizetype kMaxSharedFiles = 200;

/// Lets browsers in a sandbox, and programs built on them, read the files of a drag, through the interface
/// `org.freedesktop.portal.FileTransfer` of the desktop portal.
///
/// The portal gives a key, and a program that has the key gets the files. The key is the content
/// of the format `application/vnd.portal.files` of the drag. The access is for all files of a
/// drag or for none, and only for a read.
///
/// `prepare()` at the start of the drag asks the portal for an empty transfer. `share()` gives
/// the files to the portal, when the drag has left the windows of this program. `keyReady()` comes
/// when the portal has all of them. Call `end()` at each end of the drag. It ends the transfer,
/// but a program that used the key keeps its access until the user logs out.
///
/// The calls return at once, except `waitForKey()`. The work runs in a thread of its own.
class PHOSPHORSERVICEFILES_EXPORT FileShare : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileShare)
    /// The folder of the files, normally `DesktopFolderModel::folder`.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)

public:
    explicit FileShare(QObject* parent = nullptr);
    /// `portalLimit` is how long the portal can take for the transfer, and then for all the files.
    /// It is 2 s with the other constructor. A test can need more.
    explicit FileShare(std::chrono::milliseconds portalLimit, QObject* parent = nullptr);
    ~FileShare() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);

    /// The names and the ids are the roles `fileName` and `fileId`, in the same order. It opens
    /// the files, and asks for a transfer when each one is a regular file with its id. It ends the
    /// drag before this one.
    ///
    /// Gives the id of the drag, or 0 when the names tell already that the files cannot be shared. No
    /// signal comes then. This is the case for no file, for more than `kMaxSharedFiles`, for a name
    /// that is not UTF-8, for a `.desktop` file, and for a file with no id.
    Q_INVOKABLE quint64 prepare(const QByteArrayList& fileNames, const QStringList& fileIds);
    /// Does nothing for a drag that has ended, or for a second time.
    Q_INVOKABLE void share(quint64 id);
    /// The key, for a program that asks before `keyReady()`. It waits until the portal has all files or
    /// the share has failed, for `limitMs` at most. The thread of the caller makes no call to the
    /// portal and runs no event loop.
    ///
    /// Empty when there is no key. It returns at once before `share()`, after the end of the drag
    /// and after a failure. When the time is over, the drag gets no key any more: the transfer ends,
    /// and `failed()` comes.
    Q_INVOKABLE [[nodiscard]] QByteArray waitForKey(quint64 id, int limitMs);
    /// No signal comes for this drag after it.
    Q_INVOKABLE void end(quint64 id);

Q_SIGNALS:
    void folderChanged();
    void keyReady(quint64 id, const QByteArray& key);
    /// The files cannot be shared, or there is no portal that answers. `reason` is for a log. The
    /// drag goes on without a key.
    void failed(quint64 id, const QString& reason);

private:
    struct Queue;

    QString m_folder;
    quint64 m_lastId = 0;
    /// The drag that runs, or 0.
    quint64 m_id = 0;
    /// `share()` was called for it.
    bool m_isShared = false;
    /// The drag with a wait that was too long, until `failed()` comes, or 0.
    quint64 m_lateId = 0;
    std::unique_ptr<Queue> m_queue;
};

} // namespace PhosphorServiceFiles
