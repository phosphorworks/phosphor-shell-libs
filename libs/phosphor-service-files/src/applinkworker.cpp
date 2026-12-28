// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "applinkworker.h"

#include "approvalkey.h"
#include "approvalstore.h"
#include "desktopfile.h"
#include "entrymove.h"
#include "filecontent.h"
#include "folderscan.h"
#include "nametext.h"

#include <PhosphorDesktopLaunch/ExecLine.h>
#include <PhosphorServiceFiles/FileName.h>

#include <QFile>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Error = AppLinks::Error;
using Operation = AppLinks::Operation;
using PhosphorDesktopLaunch::commandText;
using PhosphorDesktopLaunch::readExecValue;

constexpr QByteArrayView kExtension = ".desktop";
/// How many numbers a new name tries.
constexpr int kMaxNumber = 10000;

std::unexpected<AppLinkProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(AppLinkProblem{.error = error, .reason = reason});
}

std::unexpected<AppLinkProblem> nameProblem(FileNameError error, const QByteArray& name)
{
    return std::unexpected(AppLinkProblem{.error = Error::InvalidName,
                                          .reason = quotedName(name) + QLatin1String(" cannot be the name of a file"),
                                          .nameError = error});
}

/// `what` is a sentence with no end, such as `Cannot read "a"`.
std::unexpected<AppLinkProblem> systemProblem(int error, const QString& what)
{
    const auto errorOf = [error] {
        switch (error) {
        case ENOENT:
        case ENOTDIR:
        case ELOOP:
            return Error::FileMissing;
        case EACCES:
        case EPERM:
            return Error::NoPermission;
        case EROFS:
            return Error::ReadOnlyDisk;
        case ENOSPC:
        case EDQUOT:
            return Error::DiskFull;
        default:
            return Error::OtherError;
        }
    };
    return problem(errorOf(), what + QLatin1String(": ") + errorText(error));
}

/// The name of an entry can have bytes that are not UTF-8, but a path would
/// lead out of the folder.
std::expected<void, AppLinkProblem> checkEntryName(const QByteArray& name)
{
    if (name.isEmpty()) {
        return nameProblem(FileNameError::Empty, name);
    }
    if (name.contains('/')) {
        return nameProblem(FileNameError::HasSlash, name);
    }
    if (name.contains('\0')) {
        return nameProblem(FileNameError::HasNul, name);
    }
    if (name == "." || name == "..") {
        return nameProblem(FileNameError::IsDotOrDotDot, name);
    }
    if (name.size() > kMaxFileNameBytes) {
        return nameProblem(FileNameError::TooLong, name);
    }
    return {};
}

std::expected<Descriptor, AppLinkProblem> openLinkFolder(const AppLinkRequest& request)
{
    auto folder = openFolder(request.folder, request.context.home);
    if (!folder) {
        return std::unexpected(AppLinkProblem{.error = Error::FolderUnusable,
                                              .reason = folder.error().reason,
                                              .folderState = folder.error().state});
    }
    return std::move(*folder);
}

/// One reading of an app link. All that follows comes from these bytes.
struct OpenedApp
{
    Descriptor file;
    QByteArray content;
    AppFile app;
    /// The entry of the folder is a symbolic link to an app of the system, so
    /// it starts with no approval.
    bool isSystemLink = false;
    /// The text for `%k`.
    QString location;
    /// What an approval is for.
    QByteArray approvalKey;
};

/// Reads the open `.desktop` file `name` one time.
std::expected<OpenedApp, AppLinkProblem> readApp(std::expected<Descriptor, int> file, const QByteArray& name,
                                                 const QList<QByteArray>& languages)
{
    const QString what = QLatin1String("Cannot read ") + quotedName(name);
    if (!file) {
        return systemProblem(file.error(), what);
    }
    auto content = readContent(*file, kMaxDesktopFileBytes, Limit::Refuse);
    if (!content) {
        if (content.error() == EINVAL || content.error() == EISDIR || content.error() == EFBIG) {
            return problem(Error::NotAnApp,
                           what
                               + (content.error() == EFBIG ? QLatin1String(": it is too large")
                                                           : QLatin1String(": it is no regular file")));
        }
        return systemProblem(content.error(), what);
    }
    auto app = parseAppFile(*content, languages);
    if (!app) {
        return problem(Error::NotAnApp, what + QLatin1String(": it is no .desktop file of an app"));
    }
    OpenedApp opened;
    opened.file = std::move(*file);
    opened.content = std::move(*content);
    opened.app = std::move(*app);
    return opened;
}

/// Opens the app link of the request, through a link too.
std::expected<OpenedApp, AppLinkProblem> openApp(const AppLinkRequest& request)
{
    if (const auto valid = checkEntryName(request.fileName); !valid) {
        return std::unexpected(valid.error());
    }
    // The model shows another file as a document, also when it has the content
    // of an app.
    if (!request.fileName.endsWith(kExtension)) {
        return problem(Error::NotAnApp, quotedName(request.fileName) + QLatin1String(" has not the name of an app"));
    }
    const auto folder = openLinkFolder(request);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    auto opened = readApp(openToRead(folder->get(), request.fileName), request.fileName, request.languages);
    if (!opened) {
        return opened;
    }
    struct stat entry{};
    opened->isSystemLink = ::fstatat(folder->get(), request.fileName.constData(), &entry, AT_SYMLINK_NOFOLLOW) == 0
        && S_ISLNK(entry.st_mode) && SystemApps(request.appFolders).has(opened->file);
    // Nobody allowed the name of a link to an app of the system, so the command
    // gets the path that root gave.
    opened->location =
        locationOf(opened->isSystemLink ? realPath(opened->file) : pathOfEntry(request.folder, request.fileName));
    opened->approvalKey = approvalKey(opened->content, opened->app, opened->location);
    return opened;
}

std::expected<void, AppLinkProblem> checkAllowed(const AppLinkRequest& request, const OpenedApp& opened)
{
    if (opened.isSystemLink) {
        return {};
    }
    const auto approvals = readApprovals(request.approvalStore);
    if (!approvals) {
        return problem(Error::StoreUnusable, approvals.error());
    }
    if (!approvals->contains(opened.approvalKey)) {
        return problem(Error::NotAllowed,
                       QLatin1String("The user has not allowed the present content of ")
                           + quotedName(request.fileName));
    }
    return {};
}

using Done = std::expected<void, AppLinkProblem>;

Done inspect(const AppLinkRequest& request, AppLinkResult& result)
{
    const auto opened = openApp(request);
    if (!opened) {
        return std::unexpected(opened.error());
    }
    const AppFile& app = opened->app;
    const auto plan = makePlan(app, {}, opened->location, request.context);
    if (!plan) {
        return std::unexpected(plan.error());
    }
    const auto allowed = checkAllowed(request, *opened);
    result.isAllowed = allowed.has_value();
    if (!allowed && allowed.error().error == Error::StoreUnusable) {
        result.reason = allowed.error().reason;
    }
    AppLinkInfo& info = result.info;
    info.displayName = displayText(app.name.isEmpty() ? decodeUtf8(request.fileName) : app.name);
    info.icon = app.icon;
    info.command = plan->start.command;
    info.commandText = commandText(plan->start.command);
    info.hasFaultyLine = plan->hasFaultyLine;
    info.workingFolder = commandText({plan->start.workingFolder});
    info.isInTerminal = app.isInTerminal;
    info.token = opened->approvalKey;
    for (const AppAction& action : app.actions) {
        // The user allows the action too. So its command shows also when it
        // cannot start now, because the cause can go away.
        AppLinkAction shown;
        shown.id = action.id;
        shown.name = displayText(action.name);
        shown.icon = action.icon;
        if (const auto start = makePlan(app, action.id, opened->location, request.context)) {
            shown.commandText = commandText(start->start.command);
            shown.hasFaultyLine = start->hasFaultyLine;
        } else if (const auto command = readExecValue(
                       action.exec,
                       {.name = app.name, .icon = app.icon, .location = opened->location, .documents = {}})) {
            shown.error = start.error().error;
            shown.commandText = commandText(command->arguments);
            shown.hasFaultyLine = !command->fault.isEmpty();
        } else {
            shown.error = Error::InvalidCommand;
            shown.commandText = commandText({shortText(QString::fromUtf8(action.exec))});
        }
        info.actions.append(std::move(shown));
    }
    return {};
}

Done allow(const AppLinkRequest& request, AppLinkResult& result)
{
    const auto opened = openApp(request);
    if (!opened) {
        return std::unexpected(opened.error());
    }
    if (opened->approvalKey != request.token) {
        return problem(Error::ChangedSince,
                       quotedName(request.fileName) + QLatin1String(" changed after the question to the user"));
    }
    if (const auto done = changeApproval(request.approvalStore, opened->approvalKey, Approval::Give); !done) {
        return problem(Error::StoreUnusable, done.error());
    }
    result.isAllowed = true;
    return {};
}

Done disallow(const AppLinkRequest& request)
{
    const auto opened = openApp(request);
    if (!opened) {
        return std::unexpected(opened.error());
    }
    if (const auto done = changeApproval(request.approvalStore, opened->approvalKey, Approval::Take); !done) {
        return problem(Error::StoreUnusable, done.error());
    }
    if (opened->isSystemLink) {
        return problem(Error::SystemApp,
                       quotedName(request.fileName) + QLatin1String(" leads to an app of the system, which may start"));
    }
    return {};
}

Done launch(const AppLinkRequest& request, AppLinkResult& result)
{
    const auto opened = openApp(request);
    if (!opened) {
        return std::unexpected(opened.error());
    }
    if (auto allowed = checkAllowed(request, *opened); !allowed) {
        return allowed;
    }
    const auto plan = makePlan(opened->app, request.action, opened->location, request.context);
    if (!plan) {
        return std::unexpected(plan.error());
    }
    if (auto started = startApp(plan->start, request.activationToken, request.context); !started) {
        return started;
    }
    result.isAllowed = true;
    return {};
}

int writeAll(const Descriptor& file, const QByteArray& content)
{
    for (qsizetype written = 0; written < content.size();) {
        const ssize_t count = ::write(file.get(), content.constData() + written, size_t(content.size() - written));
        if (count < 0 && errno != EINTR) {
            return errno;
        }
        written += qMax(ssize_t(0), count);
    }
    // Some disks tell only here that they are full. EINVAL is the answer of one
    // that cannot do it.
    if (::fsync(file.get()) != 0 && errno != EINVAL) {
        return errno;
    }
    return 0;
}

/// Makes "<baseName>.desktop", or the next free number of it. It never
/// replaces a file, and gives the name of the new one.
std::expected<QByteArray, AppLinkProblem> makeFile(const AppLinkRequest& request, const QByteArray& content)
{
    // A name that is too long gets shorter.
    if (const auto valid = checkFileName(request.baseName); !valid && valid.error() != FileNameError::TooLong) {
        return nameProblem(valid.error(), request.baseName.toUtf8());
    }
    const auto folder = openLinkFolder(request);
    if (!folder) {
        return std::unexpected(folder.error());
    }
    const NumberedName numbered{request.baseName.toUtf8(), kExtension.toByteArray()};
    QByteArray name;
    Descriptor file;
    int error = EEXIST;
    for (int number = 1; number <= kMaxNumber && error == EEXIST; ++number) {
        name = numbered.withNumber(number);
        file = Descriptor(
            ::openat(folder->get(), name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666));
        error = file.isValid() ? 0 : errno;
    }
    const QString what = QLatin1String("Cannot make ") + quotedName(name);
    if (error == EINVAL) { // the disk refuses a character, such as ":" on FAT
        return nameProblem(FileNameError::RefusedByDisk, name);
    }
    if (error == ENAMETOOLONG) {
        return nameProblem(FileNameError::TooLong, name);
    }
    if (error != 0) {
        return systemProblem(error, what);
    }
    error = writeAll(file, content);
    if (error != 0) {
        // Half a file helps nobody. A file that another program put there in
        // the meantime stays.
        const auto made = nodeOf(file.get());
        const auto now = nodeAt(folder->get(), name);
        if (made && now && made->id == now->id) {
            ::unlinkat(folder->get(), name.constData(), 0);
        }
        return systemProblem(error, what);
    }
    return name;
}

Done makeAppLink(const AppLinkRequest& request, AppLinkResult& result)
{
    const QByteArray path = QFile::encodeName(request.target);
    const qsizetype slash = path.lastIndexOf('/');
    if (!path.startsWith('/') || path.contains('\0') || !path.endsWith(kExtension)) {
        return problem(
            Error::NotAnApp,
            QStringLiteral("The source is no absolute path of a .desktop file: %1").arg(shortText(request.target)));
    }
    // The file comes from the folder that the check looks at, also when
    // another program changes the path.
    const Descriptor parent(::open(path.first(slash + 1).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (!parent.isValid()) {
        return systemProblem(errno, QStringLiteral("Cannot open the folder of %1").arg(shortText(request.target)));
    }
    const QByteArray sourceName = path.sliced(slash + 1);
    const auto source = readApp(openToRead(parent.get(), sourceName), sourceName, request.languages);
    if (!source) {
        return std::unexpected(source.error());
    }
    const bool isApp = isInAppFolder(parent, request.appFolders);

    auto name = makeFile(request, source->content);
    if (!name) {
        return std::unexpected(std::move(name.error()));
    }
    result.fileName = std::move(*name);
    if (!isApp) {
        result.reason = QStringLiteral("The new app link needs an approval: %1 is in no application folder")
                            .arg(shortText(request.target));
        return {};
    }
    // The bytes that were written, and no second reading.
    const QByteArray key =
        approvalKey(source->content, source->app, locationOf(pathOfEntry(request.folder, result.fileName)));
    if (const auto done = changeApproval(request.approvalStore, key, Approval::Give); !done) {
        result.reason = QLatin1String("The new app link needs an approval: ") + done.error();
        return {};
    }
    result.isAllowed = true;
    return {};
}

/// The address in the form of a URL with only ASCII characters.
std::expected<QByteArray, AppLinkProblem> urlOf(const QString& address)
{
    const auto refused = [&address](const char* why) {
        return problem(Error::RefusedAddress,
                       QStringLiteral("The address \"%1\" is refused: %2").arg(shortText(address), QLatin1String(why)));
    };
    if (std::ranges::any_of(address, [](QChar c) {
            return c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line
                || c.category() == QChar::Separator_Paragraph;
        })) {
        return refused("it has a line break or a control character");
    }
    const auto encoded = [&refused](const QUrl& url) -> std::expected<QByteArray, AppLinkProblem> {
        const QByteArray text = url.toEncoded();
        // The library itself does not read a longer one.
        if (QByteArray(text).replace('\\', "\\\\").size() > kMaxValueBytes) {
            return refused("it is too long");
        }
        return text;
    };
    if (address.startsWith(u'/')) {
        // Qt reads "//name" as a server, and this is a path.
        const auto start = std::ranges::find_if(address, [](QChar c) {
            return c != u'/';
        });
        return encoded(QUrl::fromLocalFile(u'/' + address.sliced(start - address.cbegin())));
    }
    const QUrl url(address, QUrl::TolerantMode);
    if (!url.isValid()) {
        return refused("it is not valid");
    }
    if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) {
        if (url.host().isEmpty()) {
            return refused("it has no host");
        }
        return encoded(url);
    }
    if (url.scheme() == QLatin1String("file")) {
        if (!url.host().isEmpty() || !url.path().startsWith(u'/')) {
            return refused("it is no absolute path of this computer");
        }
        return encoded(url);
    }
    return refused("only http, https and file are possible");
}

Done makeLocationLink(const AppLinkRequest& request, AppLinkResult& result)
{
    const auto url = urlOf(request.target);
    if (!url) {
        return std::unexpected(url.error());
    }
    // It gets as short as the name of a file. No control character is left in
    // it, so only these need an escape. A space at the start would not be a part
    // of the value.
    QByteArray name = NumberedName{displayText(request.baseName).toUtf8(), {}}.withNumber(1).replace('\\', "\\\\");
    if (name.startsWith(' ')) {
        name.replace(0, 1, "\\s");
    }
    if (name.endsWith(' ')) {
        name.replace(name.size() - 1, 1, "\\s");
    }
    auto file = makeFile(
        request, "[Desktop Entry]\nType=Link\nName=" + name + "\nURL=" + QByteArray(*url).replace('\\', "\\\\") + '\n');
    if (!file) {
        return std::unexpected(std::move(file.error()));
    }
    result.fileName = std::move(*file);
    return {};
}

} // namespace

AppLinkResult runAppLinkRequest(const AppLinkRequest& request)
{
    AppLinkResult result;
    result.id = request.id;
    result.operation = request.operation;
    result.fileName = request.fileName;
    Done done;
    switch (request.operation) {
    case Operation::Inspect:
        done = inspect(request, result);
        break;
    case Operation::Allow:
        done = allow(request, result);
        break;
    case Operation::Disallow:
        done = disallow(request);
        break;
    case Operation::Launch:
        done = launch(request, result);
        break;
    case Operation::MakeAppLink:
        done = makeAppLink(request, result);
        break;
    case Operation::MakeLocationLink:
        done = makeLocationLink(request, result);
        break;
    case Operation::NoOperation:
        Q_UNREACHABLE();
    }
    if (!done) {
        const AppLinkProblem& error = done.error();
        result.error = error.error;
        result.nameError = error.nameError;
        result.folderState = error.folderState;
        result.reason = error.reason;
    }
    result.reason = displayText(result.reason);
    return result;
}

AppLinkWorker::AppLinkWorker(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

void AppLinkWorker::run(const AppLinkRequest& request)
{
    if (!*m_canceled) {
        Q_EMIT finished(runAppLinkRequest(request));
    }
}

} // namespace PhosphorServiceFiles
