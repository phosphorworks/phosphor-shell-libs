// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <chrono>
#include <memory>

namespace PhosphorServiceFiles {

struct FileOpenResult;

/// Opens the entries of one folder, normally `DesktopFolderModel::folder`, with
/// the installed apps, lists these apps, and changes the default app of a type.
///
/// The defaults and the associations are those of the MIME applications
/// specification of freedesktop.org (`mimeapps.list`).
///
/// A file goes to its app as a path or as a `file` address, and it is never
/// executed. A `.desktop` file of an app is an app link: `open()` starts it as
/// `AppLinks::launch()` does, and only when the user allowed it. A location
/// link opens its address. `openAddress()` opens one that is in no file.
///
/// Each call returns at once with an id. The calls run in a thread of their
/// own, one after the other, and each one gives `finished()` with its id. The
/// destructor and the exit of the program wait 500 ms at most for the call
/// that runs. A call that has not started does not run.
class PHOSPHORSERVICEFILES_EXPORT FileOpener : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileOpener)
    /// These have the same meaning as those of `AppLinks`. Give both objects the
    /// same values.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QString approvalStore READ approvalStore WRITE setApprovalStore NOTIFY approvalStoreChanged)
    Q_PROPERTY(QStringList terminalCommand READ terminalCommand WRITE setTerminalCommand NOTIFY terminalCommandChanged)
    Q_PROPERTY(
        QStringList removedVariables READ removedVariables WRITE setRemovedVariables NOTIFY removedVariablesChanged)

public:
    enum class Operation : quint8 {
        NoOperation,
        Open,
        ListApps,
        SetDefaultApp,
        OpenAddress,
        OpenFolder,
        ShowInFolder,
    };
    Q_ENUM(Operation)

    /// Why an entry was not opened, or why a call failed. The `reason` has the
    /// details for the log.
    enum class Error : quint8 {
        NoError,
        /// The name cannot be the name of a file. `nameError` tells why.
        InvalidName,
        /// The file is not there, or it is a link that leads to no file.
        FileMissing,
        /// The entry is a device, a pipe or a socket.
        NotOpenable,
        /// The entry is an app link, and the user has not allowed its present
        /// content. Ask with `AppLinks::inspect()`.
        NotAllowed,
        /// The file can be an app link for other programs, and no question can
        /// allow it. Its name does not end with ".desktop", its content is
        /// damaged, or it is the target of a location link.
        RefusedApp,
        /// The store of the approvals cannot be used.
        StoreUnusable,
        /// The address is not valid. Or `openAddress()` got a file.
        RefusedAddress,
        /// No installed app opens this type.
        NoApp,
        /// No installed app has this id.
        UnknownApp,
        /// The app opens no documents. Or it takes only paths, and the entry is
        /// an address or has a name that is not UTF-8.
        NotForThisApp,
        /// The app has a command that breaks the rules.
        InvalidCommand,
        /// The program of the app or its `TryExec` is not installed.
        ProgramMissing,
        /// The app runs in a terminal, and none is set up that can start it. Another terminal can be installed.
        NoTerminal,
        WorkingFolderMissing,
        /// The system did not start the program.
        StartFailed,
        /// The call would start more than 64 programs. It started none.
        TooManyStarts,
        /// The text is no MIME type.
        InvalidType,
        /// The user has a file for this desktop that names another default app,
        /// and it counts more than the one that `setDefaultApp()` changes.
        /// Nothing changed.
        DefaultIsFixed,
        /// Another program writes the file of the defaults now. Nothing changed.
        FileInUse,
        /// The `mimeapps.list` of the user is no valid list, so nothing changes it.
        FileDamaged,
        /// The folder is the home folder, is missing or cannot be read.
        /// `folderState` tells which. For `openFolder()`, the home folder is good.
        FolderUnusable,
        NoPermission,
        ReadOnlyDisk,
        /// The disk or the quota of the user is full.
        DiskFull,
        OtherError,
    };
    Q_ENUM(Error)

    explicit FileOpener(QObject* parent = nullptr);
    ~FileOpener() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);
    [[nodiscard]] QString approvalStore() const;
    void setApprovalStore(const QString& path);
    [[nodiscard]] QStringList terminalCommand() const;
    void setTerminalCommand(const QStringList& command);
    [[nodiscard]] QStringList removedVariables() const;
    void setRemovedVariables(const QStringList& names);

    /// Opens each entry with the default app of its type, or all with the app
    /// `appId` (`FileOpenApp::id`). An app gets all its files in one start when
    /// its command takes a list. An entry that fails does not stop the others.
    /// The first program gets the activation token of the compositor, because a
    /// token is good for one start.
    Q_INVOKABLE quint64 open(const QByteArrayList& fileNames, const QString& appId = {},
                             const QString& activationToken = {});
    /// Opens an address, such as a web page or "trash:///", with the default app of its scheme. When there is none, or
    /// when it takes only paths, the default app of `fallbackType` opens the address, such as the file manager for
    /// "inode/directory". It uses no folder. It refuses a path and a `file` address, because `open()` checks files. The
    /// address is the `fileName` of a failure, in UTF-8.
    Q_INVOKABLE quint64 openAddress(const QString& address, const QString& fallbackType = {},
                                    const QString& activationToken = {});
    /// Opens `folder` itself with the default app of "inode/directory", normally the file manager. It opens the home
    /// folder too, which the calls for entries refuse. A folder that is missing or cannot be read gives
    /// `FolderUnusable`. The path is the `fileName` of a failure.
    Q_INVOKABLE quint64 openFolder(const QString& activationToken = {});
    /// Shows an entry in the file manager: its folder opens, and the entry is selected there. When no file manager can
    /// do that, or none answers in time, only the folder opens, as with `openFolder()`. The entry itself is never
    /// opened. This call does not hold the later ones.
    Q_INVOKABLE quint64 showInFolder(const QByteArray& fileName, const QString& activationToken = {});
    /// The same for the file or the folder at the end of a symbolic link. It can be in any folder. `FileMissing` when
    /// the link leads to no file.
    Q_INVOKABLE quint64 showOriginal(const QByteArray& fileName, const QString& activationToken = {});
    /// How long the two calls above wait for the file manager. 10 s by default, because it can have to start first.
    /// One that answers later can still show the entry beside the folder.
    void setShowTimeout(std::chrono::milliseconds timeout);
    /// Lists the apps for the entries. With several entries, `apps` has only
    /// the apps for all of them.
    Q_INVOKABLE quint64 listApps(const QByteArrayList& fileNames);
    /// Makes the app the default one of the type (`FileOpenResult::mimeType`).
    /// It changes only `$XDG_CONFIG_HOME/mimeapps.list`, and keeps all else that
    /// is in this file.
    Q_INVOKABLE quint64 setDefaultApp(const QString& mimeType, const QString& appId);

Q_SIGNALS:
    void folderChanged();
    void approvalStoreChanged();
    void terminalCommandChanged();
    void removedVariablesChanged();
    void finished(const PhosphorServiceFiles::FileOpenResult& result);

private:
    struct Queue;
    struct Call;

    quint64 start(Call call);

    std::unique_ptr<Queue> m_queue;
    QString m_folder;
    QString m_approvalStore;
    QStringList m_terminalCommand;
    QStringList m_removedVariables;
    std::chrono::milliseconds m_showTimeout{10000};
};

/// One installed app.
struct PHOSPHORSERVICEFILES_EXPORT FileOpenApp
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString icon MEMBER icon)
    Q_PROPERTY(bool isDefault MEMBER isDefault)

public:
    /// The value for `FileOpener::open()`, such as "org.example.a.desktop".
    QString id;
    /// The name in the language of the user, or the id. Safe to show.
    QString name;
    /// The value of the file. It is not checked. Give it only to the loader of
    /// the icons.
    QString icon;
    /// `open()` with no app id takes this app for each of the entries.
    bool isDefault = false;

    [[nodiscard]] bool operator==(const FileOpenApp&) const = default;
};

/// One entry that a call did not open.
struct PHOSPHORSERVICEFILES_EXPORT FileOpenFailure
{
    Q_GADGET
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(PhosphorServiceFiles::FileOpener::Error error MEMBER error)
    Q_PROPERTY(QString reason MEMBER reason)
    Q_PROPERTY(QString appName MEMBER appName)
    Q_PROPERTY(QString mimeType MEMBER mimeType)

public:
    /// The exact bytes of the name that the call gave, or the address, or the path of the folder.
    QByteArray fileName;
    FileOpener::Error error = FileOpener::Error::NoError;
    /// In English, for a log.
    QString reason;
    /// The name of the installed app that did not start with the entry, as `FileOpenApp::name`. A missing program or
    /// terminal has it too. Empty for an app link, because the entry is the app then, and when no app got as far as a
    /// start for the entry, as with `NoApp` or `NotForThisApp`.
    QString appName = {};
    /// Only for `NoApp` of `open()`: the type that no app opens. For a location link, it is the type at the end of the
    /// link, and not that of the entry.
    QString mimeType = {};

    [[nodiscard]] bool operator==(const FileOpenFailure&) const = default;
};

/// The end of one call, as plain data.
struct PHOSPHORSERVICEFILES_EXPORT FileOpenResult
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::FileOpener::Operation operation MEMBER operation)
    Q_PROPERTY(PhosphorServiceFiles::FileOpener::Error error MEMBER error)
    Q_PROPERTY(QList<PhosphorServiceFiles::FileOpenFailure> failures MEMBER failures)
    Q_PROPERTY(int startCount MEMBER startCount)
    Q_PROPERTY(QString mimeType MEMBER mimeType)
    Q_PROPERTY(QString typeText MEMBER typeText)
    Q_PROPERTY(QList<PhosphorServiceFiles::FileOpenApp> apps MEMBER apps)
    Q_PROPERTY(QList<PhosphorServiceFiles::FileOpenApp> otherApps MEMBER otherApps)
    Q_PROPERTY(PhosphorServiceFiles::FileNameError nameError MEMBER nameError)
    Q_PROPERTY(PhosphorServiceFiles::FolderState folderState MEMBER folderState)
    Q_PROPERTY(QString reason MEMBER reason)

public:
    /// What the call returned.
    quint64 id = 0;
    FileOpener::Operation operation = FileOpener::Operation::NoOperation;
    /// When entries have failures, it is the error of the first one. The other
    /// entries are open.
    FileOpener::Error error = FileOpener::Error::NoError;
    /// The entries that were not opened, or that have no list of apps, in the
    /// order of the call.
    QList<FileOpenFailure> failures;
    /// For `Open`, `OpenAddress` and `OpenFolder`: how many programs started. For `ShowInFolder`, 1 when the file
    /// manager shows the entry or its folder.
    int startCount = 0;
    /// For `ListApps`, the type of the entries for `setDefaultApp()`. It is
    /// empty when they have more than one. For a web address, it is a type such
    /// as `x-scheme-handler/https`.
    QString mimeType;
    /// The name of the type in the language of the user, such as "plain text
    /// document". Empty when the MIME database has none.
    QString typeText;
    /// Only for `ListApps`: the apps for the entries. The default app is the
    /// first one.
    QList<FileOpenApp> apps;
    /// Only for `ListApps`: each other app that opens documents, by its name.
    QList<FileOpenApp> otherApps;
    /// Only for `InvalidName`.
    FileNameError nameError = FileNameError::Empty;
    /// Only for `FolderUnusable`: why, as in `DesktopFolderModel::state`.
    FolderState folderState = FolderState::Ready;
    /// Why the call failed, in English, for a log. With `NoError`, it can tell
    /// that a `mimeapps.list` cannot be read, and that it counted as empty.
    QString reason;
};

} // namespace PhosphorServiceFiles
