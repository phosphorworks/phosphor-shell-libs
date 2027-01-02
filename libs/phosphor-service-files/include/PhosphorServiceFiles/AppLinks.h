// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

namespace PhosphorServiceFiles {

struct AppLinkResult;

/// Starts the app links (`.desktop` files) of one folder, normally
/// `DesktopFolderModel::folder`, and makes new links.
///
/// An app link starts only when the user allowed its exact content. The store
/// has a SHA-256 for each approval, so a file that changed needs a new one, and
/// the executable bit does not count. When a command uses `%k` or `%c`, the
/// approval is also for the path of the file and the name of the app, because
/// they are parts of the command. One case needs no approval: a symbolic link
/// to an app of the system that only root can change.
///
/// The view asks the user with the data of `inspect()`, and gives the token of
/// the answer to `allow()`. Call `allow()` only after a click of the user on
/// this question.
///
/// Each call returns at once with an id. The calls run in a thread of their
/// own, one after the other, and each one gives `finished()` with its id. The
/// destructor and the exit of the program wait 500 ms at most for the call
/// that runs. A call that has not started does not run.
class PHOSPHORSERVICEFILES_EXPORT AppLinks : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AppLinks)
    /// The absolute path of the folder. A change counts for later calls. The
    /// home folder is refused.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    /// The absolute path of the file with the approvals, such as one in the
    /// XDG state folder of the program. Give `DesktopFolderModel` the same one.
    /// Without it, no approval can be given.
    Q_PROPERTY(QString approvalStore READ approvalStore WRITE setApprovalStore NOTIFY approvalStoreChanged)
    /// The program of a terminal and its options, such as "term" and "-e". By
    /// setting it, the shell states that this program starts exactly the words
    /// that follow. It then comes before `xdg-terminal-exec` and `$TERMINAL`. The
    /// first word is a name in `PATH` or an absolute path. Empty by default.
    /// Never take it from a file that the user did not write.
    Q_PROPERTY(QStringList terminalCommand READ terminalCommand WRITE setTerminalCommand NOTIFY terminalCommandChanged)
    /// The variables that the shell set only for itself, such as
    /// `QT_WAYLAND_SHELL_INTEGRATION`. An app does not get them. The library
    /// always removes the sockets and the watchdog of the service manager and
    /// `WAYLAND_SOCKET`.
    Q_PROPERTY(
        QStringList removedVariables READ removedVariables WRITE setRemovedVariables NOTIFY removedVariablesChanged)

public:
    enum class Operation : quint8 {
        NoOperation,
        Inspect,
        Allow,
        Disallow,
        Launch,
        MakeAppLink,
        MakeLocationLink,
    };
    Q_ENUM(Operation)

    /// Why a call failed. `AppLinkResult::reason` has the details for the log.
    enum class Error : quint8 {
        NoError,
        /// The name cannot be the name of a file. `nameError` tells why.
        InvalidName,
        /// The file is not there, or it is a link that leads to no file.
        FileMissing,
        /// The file is no app link, or it is larger than 1 MiB.
        NotAnApp,
        /// The user has not allowed the present content of the file.
        NotAllowed,
        /// The file changed after `inspect()` gave the token.
        ChangedSince,
        /// `disallow()` for a link to an app of the system, which needs no
        /// approval.
        SystemApp,
        /// The store of the approvals cannot be used, is damaged, comes from a
        /// newer version, belongs to another user, or others can write it.
        StoreUnusable,
        /// The app has no command, or a line that names no program or that no
        /// reading of the library accepts.
        InvalidCommand,
        UnknownAction,
        /// The program of the app or its `TryExec` is not installed.
        ProgramMissing,
        /// The app runs in a terminal, and none is set up that can start it. Another terminal can be installed.
        NoTerminal,
        WorkingFolderMissing,
        /// The system did not start the program.
        StartFailed,
        /// `makeLocationLink()` does not take this kind of address.
        RefusedAddress,
        /// The folder is the home folder, is missing or cannot be read.
        /// `folderState` tells which.
        FolderUnusable,
        NoPermission,
        ReadOnlyDisk,
        /// The disk or the quota of the user is full.
        DiskFull,
        OtherError,
    };
    Q_ENUM(Error)

    explicit AppLinks(QObject* parent = nullptr);
    ~AppLinks() override;

    [[nodiscard]] QString folder() const;
    void setFolder(const QString& folder);
    [[nodiscard]] QString approvalStore() const;
    void setApprovalStore(const QString& path);
    [[nodiscard]] QStringList terminalCommand() const;
    void setTerminalCommand(const QStringList& command);
    [[nodiscard]] QStringList removedVariables() const;
    void setRemovedVariables(const QStringList& names);

    /// Reads an app link for the question to the user and for its menu
    /// (`AppLinkResult::info`). It fails with the error that `launch()` would
    /// give, except for the approval.
    Q_INVOKABLE quint64 inspect(const QByteArray& fileName);
    /// Allows the content that `inspect()` read, for the app and all its
    /// actions. Each file with the same content is then allowed, but not when a
    /// command uses `%k` or `%c`.
    Q_INVOKABLE quint64 allow(const QByteArray& fileName, const QByteArray& token);
    /// Takes back the approval of the present content.
    Q_INVOKABLE quint64 disallow(const QByteArray& fileName);
    /// Starts the app, or one of its actions (`AppLinkAction::id`). The program
    /// gets the activation token of the compositor, when there is one, in its
    /// environment.
    Q_INVOKABLE quint64 launch(const QByteArray& fileName, const QString& action = {},
                               const QString& activationToken = {});
    /// Copies a `.desktop` file of an app into the folder. Call it for an app
    /// that the user selected in the list of the apps, and never for a path that
    /// came in another way, because it asks no question. The new file is "<baseName>.desktop", with a
    /// number when the name is taken. Dots at the start of `baseName` are not in
    /// the name of the file, because they would hide the link. When the source is in an application
    /// folder (`$XDG_DATA_HOME/applications` or `applications` in
    /// `$XDG_DATA_DIRS`), the copy is allowed. `AppLinkResult::isAllowed` tells
    /// it.
    Q_INVOKABLE quint64 makeAppLink(const QString& source, const QString& baseName);
    /// Makes a link to an `http` or `https` address, an absolute path or a
    /// `file` address. The name is as for `makeAppLink()`.
    Q_INVOKABLE quint64 makeLocationLink(const QString& address, const QString& baseName);

Q_SIGNALS:
    void folderChanged();
    void approvalStoreChanged();
    void terminalCommandChanged();
    void removedVariablesChanged();
    void finished(const PhosphorServiceFiles::AppLinkResult& result);

private:
    struct Queue;
    struct Call;

    quint64 start(Call call);

    std::unique_ptr<Queue> m_queue;
    QString m_folder;
    QString m_approvalStore;
    QStringList m_terminalCommand;
    QStringList m_removedVariables;
};

/// One entry of the menu of an app, such as "New private window".
struct PHOSPHORSERVICEFILES_EXPORT AppLinkAction
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString icon MEMBER icon)
    Q_PROPERTY(QString commandText MEMBER commandText)
    Q_PROPERTY(bool hasFaultyLine MEMBER hasFaultyLine)
    Q_PROPERTY(PhosphorServiceFiles::AppLinks::Error error MEMBER error)

public:
    /// The value for `AppLinks::launch()`.
    QString id;
    /// The name in the language of the user, or `id` when the file has none in
    /// this language. Safe to show.
    QString name;
    /// The value of the file. It is not checked.
    QString icon;
    /// As `AppLinkInfo::commandText`, and never empty. After an error, it has
    /// no path of the program and no terminal. With `InvalidCommand`, it is the
    /// start of the line of the file, and nothing can start it.
    QString commandText;
    /// As `AppLinkInfo::hasFaultyLine`. False after `InvalidCommand`.
    bool hasFaultyLine = false;
    /// The error that `launch()` of this action gives now. `InvalidCommand`
    /// stays. Another one, such as `ProgramMissing`, can go away later, and then
    /// the action starts. So show the command also then.
    AppLinks::Error error = AppLinks::Error::NoError;

    [[nodiscard]] bool operator==(const AppLinkAction&) const = default;
};

/// What the user must know before the approval of an app link.
struct PHOSPHORSERVICEFILES_EXPORT AppLinkInfo
{
    Q_GADGET
    Q_PROPERTY(QString displayName MEMBER displayName)
    Q_PROPERTY(QString icon MEMBER icon)
    Q_PROPERTY(QStringList command MEMBER command)
    Q_PROPERTY(QString commandText MEMBER commandText)
    Q_PROPERTY(bool hasFaultyLine MEMBER hasFaultyLine)
    Q_PROPERTY(QString workingFolder MEMBER workingFolder)
    Q_PROPERTY(bool isInTerminal MEMBER isInTerminal)
    Q_PROPERTY(QByteArray token MEMBER token)
    Q_PROPERTY(QList<PhosphorServiceFiles::AppLinkAction> actions MEMBER actions)

public:
    /// The name in the language of the user, or the name of the file. Safe to
    /// show. The file selects it, so it proves nothing.
    QString displayName;
    /// The value of the file. It is not checked, and it can be an address. Give
    /// it only to the loader of the icons, and never to `Image.source`.
    QString icon;
    /// The program with its path and each argument, as it would start now. The
    /// texts are exact, and so they are not safe to show.
    QStringList command;
    /// `command` as one line, safe to show. An argument with another character
    /// than a plain one is in quotes. A character that shows nothing is an
    /// escape such as `\u{200B}`. Show all of it, with line breaks where it does
    /// not fit, and as plain text.
    QString commandText;
    /// The line of the file breaks the Desktop Entry Specification, as the lines
    /// of Wine do. Another program can read other words in it. `command` has the
    /// words that start here. Tell the user about it in the question.
    bool hasFaultyLine = false;
    /// Where the program starts: `Path` of the file, or the home folder. In
    /// the form of `commandText`.
    QString workingFolder;
    /// The command has the program of the terminal in front.
    bool isInTerminal = false;
    /// The content that this data comes from, for `AppLinks::allow()`.
    QByteArray token;
    /// The user allows these too.
    QList<PhosphorServiceFiles::AppLinkAction> actions;

    [[nodiscard]] bool operator==(const AppLinkInfo&) const = default;
};

/// The end of one call, as plain data.
struct PHOSPHORSERVICEFILES_EXPORT AppLinkResult
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::AppLinks::Operation operation MEMBER operation)
    Q_PROPERTY(PhosphorServiceFiles::AppLinks::Error error MEMBER error)
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(bool isAllowed MEMBER isAllowed)
    Q_PROPERTY(PhosphorServiceFiles::AppLinkInfo info MEMBER info)
    Q_PROPERTY(PhosphorServiceFiles::FileNameError nameError MEMBER nameError)
    Q_PROPERTY(PhosphorServiceFiles::FolderState folderState MEMBER folderState)
    Q_PROPERTY(PhosphorServiceFiles::AppLinks::Error storeError MEMBER storeError)
    Q_PROPERTY(QString reason MEMBER reason)

public:
    /// What the call returned.
    quint64 id = 0;
    AppLinks::Operation operation = AppLinks::Operation::NoOperation;
    AppLinks::Error error = AppLinks::Error::NoError;
    /// The exact bytes of the name of the file. For a new link, it is the name
    /// that the link got, and it is empty when none was made.
    QByteArray fileName;
    /// The app link may launch after this call. After an error, it is false
    /// and tells nothing.
    bool isAllowed = false;
    /// Only for `Inspect`.
    AppLinkInfo info;
    /// Only for `InvalidName`.
    FileNameError nameError = FileNameError::Empty;
    /// Only for `FolderUnusable`: why, as in `DesktopFolderModel::state`.
    FolderState folderState = FolderState::Ready;
    /// Only for `StoreUnusable`: why, for a text for the user. It is `NoPermission`, `ReadOnlyDisk`,
    /// `DiskFull` or `OtherError`.
    AppLinks::Error storeError = AppLinks::Error::NoError;
    /// Why the call failed, or why a new app link is not allowed. `inspect()`
    /// also tells a fault of the store here, with `NoError`. It is English, for
    /// a log, and not a text for the user.
    QString reason;
};

} // namespace PhosphorServiceFiles
