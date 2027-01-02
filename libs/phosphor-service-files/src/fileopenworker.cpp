// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fileopenworker.h"

#include "appchoice.h"
#include "approvalkey.h"
#include "filetype.h"
#include "launchplan.h"
#include "nametext.h"
#include "opentarget.h"

#include <PhosphorServiceFiles/FileName.h>

#include <PhosphorDesktopLaunch/BusStart.h>
#include <PhosphorDesktopLaunch/ExecLine.h>
#include <PhosphorNameOrder/NameCollator.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QHash>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <optional>
#include <variant>
#include <utility>
#include <vector>

namespace {
Q_LOGGING_CATEGORY(lcFileOpen, "phosphor.service.files.opener")
} // namespace

namespace PhosphorServiceFiles {

namespace {

using Error = FileOpener::Error;
using Operation = FileOpener::Operation;
using Kind = OpenTarget::Kind;

/// The most programs that one call starts. A long selection could else fill
/// the memory with windows.
constexpr qsizetype kMaxStarts = 64;

std::unexpected<OpenProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(OpenProblem{.error = error, .reason = reason});
}

Error errorOf(AppLinks::Error error)
{
    using Link = AppLinks::Error;
    switch (error) {
    case Link::NoError:
        return Error::NoError;
    case Link::InvalidName:
        return Error::InvalidName;
    case Link::FileMissing:
        return Error::FileMissing;
    case Link::NotAnApp:
        return Error::RefusedApp;
    case Link::NotAllowed:
        return Error::NotAllowed;
    case Link::StoreUnusable:
        return Error::StoreUnusable;
    case Link::InvalidCommand:
        return Error::InvalidCommand;
    case Link::ProgramMissing:
        return Error::ProgramMissing;
    case Link::NoTerminal:
        return Error::NoTerminal;
    case Link::WorkingFolderMissing:
        return Error::WorkingFolderMissing;
    case Link::StartFailed:
        return Error::StartFailed;
    case Link::RefusedAddress:
        return Error::RefusedAddress;
    case Link::FolderUnusable:
        return Error::FolderUnusable;
    case Link::NoPermission:
        return Error::NoPermission;
    case Link::ReadOnlyDisk:
        return Error::ReadOnlyDisk;
    case Link::DiskFull:
        return Error::DiskFull;
    case Link::ChangedSince:
    case Link::SystemApp:
    case Link::UnknownAction:
    case Link::OtherError:
        break;
    }
    return Error::OtherError;
}

AppLinkResult runLink(const FileOpenRequest& request, AppLinks::Operation operation, const QByteArray& fileName,
                      const QString& activationToken = {})
{
    AppLinkRequest link = request.link;
    link.operation = operation;
    link.fileName = fileName;
    link.activationToken = activationToken;
    return runAppLinkRequest(link);
}

/// Another program can start an app link that it gets, so only an allowed one
/// may go to it.
std::expected<void, OpenProblem> checkLinkIsAllowed(const FileOpenRequest& request, const QByteArray& fileName)
{
    AppLinkRequest link = request.link;
    link.fileName = fileName;
    const auto allowed = checkAppLinkIsAllowed(link);
    return allowed ? std::expected<void, OpenProblem>()
                   : problem(errorOf(allowed.error().error), allowed.error().reason);
}

/// The word of the command for the target, or nothing when the app cannot get
/// it.
std::optional<QString> documentOf(const OpenTarget& target, DocumentForm form)
{
    if (target.kind == Kind::Address) {
        return form == DocumentForm::Address ? std::optional(target.address) : std::nullopt;
    }
    if (form == DocumentForm::Address) {
        return QString::fromLatin1("file://" + target.path.toPercentEncoding("/"));
    }
    const QString path = decodeUtf8(target.path);
    return form == DocumentForm::Path && path.toUtf8() == target.path ? std::optional(path) : std::nullopt;
}

/// The files for one app.
struct Group
{
    const InstalledApp* app = nullptr;
    QStringList documents;
    QByteArrayList fileNames;
};

/// An app link, which AppLinks starts.
struct LinkStart
{
};

/// An app that has only a D-Bus name.
struct BusStart
{
    QString name;
    QStringList documents;
};

/// The name for the user.
QString shownName(const InstalledApp& app)
{
    return displayText(app.file->name.isEmpty() ? QString::fromUtf8(app.id) : app.file->name);
}

/// One app to start.
struct Start
{
    /// Null for an app link.
    const InstalledApp* installed = nullptr;
    std::variant<LinkStart, BusStart, LaunchPlan> app;
    QByteArrayList fileNames;
};

/// Tells why the app that the user chose cannot open documents.
std::expected<void, OpenProblem> checkChosenApp(const AppChoice& choice, const InstalledApp* app, const QString& appId)
{
    if (!choice.isInstalled(app)) {
        return problem(Error::UnknownApp,
                       QStringLiteral("There is no installed app \"%1\", and nothing changed").arg(shortText(appId)));
    }
    if (choice.isUsable(app)) {
        return {};
    }
    const auto documents = PhosphorDesktopLaunch::execDocuments(app->file->exec);
    return problem(Error::NotForThisApp,
                   QStringLiteral("The app \"%1\" opens no documents, and nothing changed. %2")
                       .arg(shortText(appId),
                            documents || app->file->exec.isEmpty() ? QStringLiteral("Its command has no place for one")
                                                                   : documents.error()));
}

/// Does the calls that choose an app.
class Call
{
public:
    Call(const FileOpenRequest& request, const AppCatalog& catalog, const std::atomic<bool>& canceled, QObject* worker,
         FileOpenResult& result)
        : m_request(request)
        , m_files(readMimeAppsFiles(request.mimeApps, request.link.appFolders))
        , m_choice{.catalog = catalog,
                   .files = m_files,
                   .desktops = request.mimeApps.desktops,
                   .variables = request.link.context.variables}
        , m_canceled(canceled)
        , m_worker(worker)
        , m_result(result)
    {
        m_result.reason = m_files.faults.join(QLatin1String(". "));
    }

    [[nodiscard]] std::expected<void, OpenProblem> open()
    {
        const auto folder = openRequestFolder(m_request.link.context.home);
        if (!folder) {
            return std::unexpected(folder.error());
        }
        const InstalledApp* chosen = nullptr;
        if (!m_request.appId.isEmpty()) {
            chosen = m_choice.catalog.find(m_request.appId.toUtf8());
            if (auto known = checkChosenApp(m_choice, chosen, m_request.appId); !known) {
                return known;
            }
        }
        std::vector<Group> groups;
        QByteArrayList links;
        for (const QByteArray& name : uniqueNames()) {
            if (m_canceled) {
                return {};
            }
            if (auto done = addEntry(*folder, name, chosen, groups, links); !done) {
                fail({name}, done.error());
            }
        }
        std::vector<Start> starts = plan(groups);
        for (const QByteArray& name : std::as_const(links)) {
            starts.push_back({.installed = nullptr, .app = LinkStart(), .fileNames = {name}});
        }
        if (qsizetype(starts.size()) > kMaxStarts) {
            m_result.failures.clear();
            return problem(Error::TooManyStarts,
                           QStringLiteral("The call needs %1 programs and nothing started. The most are %2")
                               .arg(starts.size())
                               .arg(kMaxStarts));
        }
        runAll(starts);
        return {};
    }

    /// The address takes the place of the name in a failure.
    void openAddress()
    {
        const QByteArray name = m_request.address.toUtf8();
        const auto target = findAddressTarget(m_request.address);
        if (!target) {
            fail({name}, target.error());
            return;
        }
        const InstalledApp* app = defaultFor(target->mimeType);
        // An app can name the scheme and still take only paths.
        if ((!app || app->form != DocumentForm::Address) && !m_request.mimeType.isEmpty()) {
            if (const InstalledApp* const other = defaultFor(m_request.mimeType)) {
                app = other;
            }
        }
        // An address can be very long, and the texts are for a log.
        const QByteArray shown = shortText(m_request.address).toUtf8();
        if (!app) {
            fail({name},
                 {.error = Error::NoApp,
                  .reason = QStringLiteral("No installed app opens %1 of the type %2")
                                .arg(quotedName(shown), shortText(target->mimeType))});
            return;
        }
        openOne(*app, *target, name, shown);
    }

    /// The folder of the request itself. The path takes the place of the name in a failure.
    [[nodiscard]] std::expected<void, OpenProblem> openWholeFolder()
    {
        // With no home, because the home folder can open too.
        if (const auto folder = openRequestFolder({}); !folder) {
            return std::unexpected(folder.error());
        }
        openFolderAt(QFile::encodeName(m_request.link.folder));
        return {};
    }

    /// The path has the exact bytes, and it takes the place of the name in a failure.
    void openFolderAt(const QByteArray& path)
    {
        const OpenTarget target{.kind = Kind::Document,
                                .mimeType = QStringLiteral("inode/directory"),
                                .path = path,
                                .address = {}};
        const InstalledApp* const app = defaultFor(target.mimeType);
        if (!app) {
            fail({target.path},
                 {.error = Error::NoApp,
                  .reason = QStringLiteral("No installed app opens the folder %1").arg(quotedName(target.path))});
            return;
        }
        openOne(*app, target, target.path, target.path);
    }

    /// The entry to show. A problem of the entry itself is a failure with its name.
    [[nodiscard]] std::expected<ShownEntry, OpenProblem> findShown()
    {
        const auto folder = openRequestFolder(m_request.link.context.home);
        if (!folder) {
            return std::unexpected(folder.error());
        }
        const QByteArray& name = m_request.fileNames.constFirst();
        auto entry = findShownEntry(*folder, m_request.link.folder, name, m_request.isForOriginal);
        if (!entry) {
            fail({name}, entry.error());
        }
        return entry;
    }

    [[nodiscard]] std::expected<void, OpenProblem> listApps()
    {
        const auto folder = openRequestFolder(m_request.link.context.home);
        if (!folder) {
            return std::unexpected(folder.error());
        }
        std::vector<OpenTarget> targets;
        for (const QByteArray& name : uniqueNames()) {
            if (m_canceled) {
                return {};
            }
            auto target = findOpenTarget(*folder, m_request.link.folder, name, m_request.link.languages);
            if (target && target->kind == Kind::AppLink) {
                if (auto allowed = checkLinkIsAllowed(m_request, name); !allowed) {
                    target = std::unexpected(allowed.error());
                }
            }
            if (!target) {
                fail({name}, target.error());
                continue;
            }
            targets.push_back(std::move(*target));
        }
        if (targets.empty()) {
            return {};
        }
        setType(targets);
        fillApps(targets);
        return {};
    }

private:
    /// `shown` is the name for the log.
    void openOne(const InstalledApp& app, const OpenTarget& target, const QByteArray& name, const QByteArray& shown)
    {
        const auto document = documentFor(app, target, shown);
        if (!document) {
            fail({name}, document.error());
            return;
        }
        runAll(plan({Group{.app = &app, .documents = {*document}, .fileNames = {name}}}));
    }

    /// The folder `home` is a problem. An empty one is none.
    [[nodiscard]] std::expected<Descriptor, OpenProblem> openRequestFolder(const QString& home) const
    {
        auto folder = openFolder(m_request.link.folder, home);
        if (!folder) {
            return std::unexpected(OpenProblem{.error = Error::FolderUnusable,
                                               .reason = folder.error().reason,
                                               .folderState = folder.error().state});
        }
        return std::move(*folder);
    }

    [[nodiscard]] QByteArrayList uniqueNames() const
    {
        QSet<QByteArray> seen;
        QByteArrayList names;
        for (const QByteArray& name : m_request.fileNames) {
            if (!seen.contains(name)) {
                seen.insert(name);
                names.append(name);
            }
        }
        return names;
    }

    /// `app` is the one that did not start.
    void fail(const QByteArrayList& names, const OpenProblem& error, const InstalledApp* app = nullptr)
    {
        for (const QByteArray& name : names) {
            if (m_result.failures.isEmpty()) {
                m_result.nameError = error.nameError;
            }
            m_result.failures.append({.fileName = name,
                                      .error = error.error,
                                      .reason = displayText(error.reason),
                                      .appName = app ? shownName(*app) : QString(),
                                      .mimeType = error.mimeType});
        }
    }

    [[nodiscard]] const InstalledApp* defaultFor(const QString& mimeType)
    {
        const auto known = m_defaults.constFind(mimeType);
        return known != m_defaults.cend() ? *known
                                          : *m_defaults.insert(mimeType, m_choice.defaultApp(typesToAsk(mimeType)));
    }

    /// The word of the command for the target, or why the app cannot get it.
    [[nodiscard]] static std::expected<QString, OpenProblem>
    documentFor(const InstalledApp& app, const OpenTarget& target, const QByteArray& name)
    {
        if (const auto document = documentOf(target, app.form)) {
            return *document;
        }
        return problem(Error::NotForThisApp,
                       (target.kind == Kind::Address
                            ? QStringLiteral("The app \"%1\" takes no address, and %2 leads to one")
                            : QStringLiteral("The app \"%1\" takes only paths that are UTF-8, and %2 has none"))
                           .arg(QString::fromUtf8(app.id), quotedName(name)));
    }

    [[nodiscard]] std::expected<void, OpenProblem> addEntry(const Descriptor& folder, const QByteArray& name,
                                                            const InstalledApp* chosen, std::vector<Group>& groups,
                                                            QByteArrayList& links)
    {
        const auto target = findOpenTarget(folder, m_request.link.folder, name, m_request.link.languages);
        if (!target) {
            return std::unexpected(target.error());
        }
        if (target->kind == Kind::AppLink) {
            if (!chosen) {
                links.append(name); // AppLinks checks it
                return {};
            }
            if (auto allowed = checkLinkIsAllowed(m_request, name); !allowed) {
                return allowed;
            }
        }
        const InstalledApp* const app = chosen ? chosen : defaultFor(target->mimeType);
        if (!app) {
            return std::unexpected(OpenProblem{.error = Error::NoApp,
                                               .reason = QStringLiteral("No installed app opens %1 of the type %2")
                                                             .arg(quotedName(name), shortText(target->mimeType)),
                                               .mimeType = target->mimeType});
        }
        const auto document = documentFor(*app, *target, name);
        if (!document) {
            return std::unexpected(document.error());
        }
        auto group = std::ranges::find(groups, app, &Group::app);
        if (group == groups.end()) {
            group = groups.insert(group, Group{.app = app, .documents = {}, .fileNames = {}});
        }
        group->documents.append(*document);
        group->fileNames.append(name);
        return {};
    }

    /// Looks up all programs before the first one starts.
    [[nodiscard]] std::vector<Start> plan(const std::vector<Group>& groups)
    {
        std::vector<Start> starts;
        for (const Group& group : groups) {
            if (group.app->file->exec.isEmpty()) {
                const QString name = PhosphorDesktopLaunch::busNameOf(decodeUtf8(group.app->path));
                if (PhosphorDesktopLaunch::isOnTheBus(name)) {
                    starts.push_back({.installed = group.app,
                                      .app = BusStart{.name = name, .documents = group.documents},
                                      .fileNames = group.fileNames});
                } else {
                    fail(group.fileNames,
                         {.error = Error::ProgramMissing,
                          .reason = QStringLiteral("The app has only a D-Bus name, and the session bus cannot start %1")
                                        .arg(name)},
                         group.app);
                }
                continue;
            }
            const auto plans =
                makeOpenPlans(*group.app->file, locationOf(group.app->path), group.documents, m_request.link.context);
            if (!plans) {
                fail(group.fileNames, {.error = errorOf(plans.error().error), .reason = plans.error().reason},
                     group.app);
                continue;
            }
            const bool startsOneForEach = plans->size() == group.fileNames.size();
            for (qsizetype i = 0; i < plans->size(); ++i) {
                starts.push_back(
                    {.installed = group.app,
                     .app = plans->at(i),
                     .fileNames = startsOneForEach ? QByteArrayList{group.fileNames[i]} : group.fileNames});
            }
        }
        return starts;
    }

    void runAll(const std::vector<Start>& starts)
    {
        for (const Start& start : starts) {
            if (m_canceled) {
                return;
            }
            if (auto started = run(start); !started) {
                fail(start.fileNames, started.error(), start.installed);
            } else {
                ++m_result.startCount;
            }
        }
    }

    [[nodiscard]] std::expected<void, OpenProblem> run(const Start& start) const
    {
        const QString token = m_result.startCount == 0 ? m_request.link.activationToken : QString();
        if (std::holds_alternative<LinkStart>(start.app)) {
            const AppLinkResult launched =
                runLink(m_request, AppLinks::Operation::Launch, start.fileNames.constFirst(), token);
            if (launched.error != AppLinks::Error::NoError) {
                return problem(errorOf(launched.error), launched.reason);
            }
            return {};
        }
        if (const auto* const app = std::get_if<BusStart>(&start.app)) {
            const auto started = PhosphorDesktopLaunch::openOverBus(app->name, app->documents, token, m_worker);
            return started ? std::expected<void, OpenProblem>() : problem(Error::StartFailed, started.error());
        }
        if (const auto started = startApp(std::get<LaunchPlan>(start.app), token, m_request.link.context); !started) {
            return problem(errorOf(started.error().error), started.error().reason);
        }
        return {};
    }

    void setType(const std::vector<OpenTarget>& targets)
    {
        const QString& type = targets.front().mimeType;
        if (std::ranges::all_of(targets, [&type](const OpenTarget& target) {
                return target.mimeType == type;
            })) {
            m_result.mimeType = type;
            m_result.typeText = typeText(QMimeDatabase().mimeTypeForName(type));
        }
    }

    void fillApps(const std::vector<OpenTarget>& targets)
    {
        const auto takesAll = [&targets](const InstalledApp& app) {
            return std::ranges::all_of(targets, [&app](const OpenTarget& target) {
                return documentOf(target, app.form).has_value();
            });
        };
        QStringList types;
        for (const OpenTarget& target : targets) {
            if (!types.contains(target.mimeType)) {
                types.append(target.mimeType);
            }
        }
        const InstalledApp* best = defaultFor(types.constFirst());
        QList<const InstalledApp*> apps = m_choice.appsOf(typesToAsk(types.constFirst()));
        for (const QString& type : std::as_const(types).sliced(1)) {
            const QList<const InstalledApp*> others = m_choice.appsOf(typesToAsk(type));
            apps.removeIf([&others](const InstalledApp* app) {
                return !others.contains(app);
            });
            if (defaultFor(type) != best) {
                best = nullptr;
            }
        }
        apps.removeIf([&](const InstalledApp* app) {
            return !takesAll(*app) || (app != best && !m_choice.isShown(*app));
        });
        if (const qsizetype place = apps.indexOf(best); place > 0) {
            apps.move(place, 0);
        }
        for (const InstalledApp* app : std::as_const(apps)) {
            m_result.apps.append(shown(*app, app == best));
        }
        for (const std::vector<InstalledApp>& folder : m_choice.catalog.folders()) {
            for (const InstalledApp& app : folder) {
                if (m_choice.isUsable(&app) && m_choice.isShown(app) && takesAll(app) && !apps.contains(&app)) {
                    m_result.otherApps.append(shown(app, false));
                }
            }
        }
        const QCollator collator = PhosphorNameOrder::nameCollator();
        std::ranges::stable_sort(m_result.otherApps, [&collator](const FileOpenApp& a, const FileOpenApp& b) {
            return PhosphorNameOrder::compareNames(collator, a.name, b.name) < 0;
        });
    }

    static FileOpenApp shown(const InstalledApp& app, bool isDefault)
    {
        const QString id = QString::fromUtf8(app.id);
        return {.id = id, .name = shownName(app), .icon = app.file->icon, .isDefault = isDefault};
    }

    const FileOpenRequest& m_request;
    const MimeAppsFiles m_files;
    const AppChoice m_choice;
    const std::atomic<bool>& m_canceled;
    QObject* const m_worker;
    FileOpenResult& m_result;
    QHash<QString, const InstalledApp*> m_defaults;
};

/// True for a type with only the characters of RFC 6838. It becomes a key of a
/// file, so it must have no "=" and no line break.
bool isMimeType(QStringView type)
{
    const qsizetype slash = type.indexOf(u'/');
    const auto isPart = [](QStringView part) {
        return !part.isEmpty() && std::ranges::all_of(part, [](QChar c) {
            return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9')
                || QStringView(u"!#$&-^_.+").contains(c);
        });
    };
    return type.size() <= 255 && slash > 0 && !type.startsWith(u'#') && isPart(type.first(slash))
        && isPart(type.sliced(slash + 1));
}

Error errorOf(const SaveProblem& save)
{
    switch (save.kind) {
    case SaveProblem::Kind::Busy:
        return Error::FileInUse;
    case SaveProblem::Kind::Refused:
        return Error::DefaultIsFixed;
    case SaveProblem::Kind::Damaged:
        return Error::FileDamaged;
    case SaveProblem::Kind::System:
        break;
    }
    switch (save.error) {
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
}

std::expected<void, OpenProblem> setDefaultApp(const FileOpenRequest& request, const AppCatalog& catalog)
{
    if (!isMimeType(request.mimeType)) {
        return problem(Error::InvalidType,
                       QStringLiteral("\"%1\" is no MIME type, and nothing changed").arg(shortText(request.mimeType)));
    }
    MimeAppsFiles files = readMimeAppsFiles(request.mimeApps, request.link.appFolders);
    const AppChoice choice{.catalog = catalog,
                           .files = files,
                           .desktops = request.mimeApps.desktops,
                           .variables = request.link.context.variables};
    const InstalledApp* const app = catalog.find(request.appId.toUtf8());
    if (auto known = checkChosenApp(choice, app, request.appId); !known) {
        return known;
    }
    if (request.mimeType.startsWith(QLatin1String("x-scheme-handler/")) && app->form != DocumentForm::Address) {
        return problem(
            Error::NotForThisApp,
            QStringLiteral("The app \"%1\" takes no address, and nothing changed").arg(shortText(request.appId)));
    }
    const QList<TypeNames> types = typesToAsk(request.mimeType);
    const QByteArray& type = types.constFirst().constFirst();
    const auto saved =
        changeUserMimeApps(request.mimeApps, [&](const QByteArray& before) -> std::expected<QByteArray, QString> {
            QByteArray content = withoutRemovedApp(before, types.constFirst(), app->id);
            content = withDefaultApp(content, type, app->id);
            files.levels.first().main = parseMimeApps(content);
            // Some programs take a default only when the app is associated with
            // the type. A parent of the type is not enough: its apps can change.
            if (!choice.associatedApps(types.constFirst()).contains(app)) {
                content = withAddedApp(content, type, app->id);
                files.levels.first().main = parseMimeApps(content);
            }
            if (choice.defaultApp(types) != app) {
                return std::unexpected(QStringLiteral("A mimeapps.list for only this desktop names another default "
                                                      "app for %1, and nothing changed")
                                           .arg(request.mimeType));
            }
            return content;
        });
    if (!saved) {
        return problem(errorOf(saved.error()), saved.error().reason);
    }
    return {};
}

} // namespace

FileOpenWorker::FileOpenWorker(std::shared_ptr<const std::atomic<bool>> canceled)
    : m_canceled(std::move(canceled))
{
}

void FileOpenWorker::run(const FileOpenRequest& request)
{
    if (*m_canceled) {
        return;
    }
    FileOpenResult result;
    result.id = request.id;
    result.operation = request.operation;
    m_catalog.refresh(appFolderList(request.link.appFolders), request.link.languages, *m_canceled);
    if (*m_canceled) {
        return;
    }
    std::expected<void, OpenProblem> done;
    switch (request.operation) {
    case Operation::Open:
        done = Call(request, m_catalog, *m_canceled, this, result).open();
        break;
    case Operation::ListApps:
        done = Call(request, m_catalog, *m_canceled, this, result).listApps();
        break;
    case Operation::SetDefaultApp:
        result.mimeType = request.mimeType;
        done = setDefaultApp(request, m_catalog);
        break;
    case Operation::OpenAddress:
        Call(request, m_catalog, *m_canceled, this, result).openAddress();
        break;
    case Operation::OpenFolder:
        done = Call(request, m_catalog, *m_canceled, this, result).openWholeFolder();
        break;
    case Operation::ShowInFolder:
        showInFolder(request, std::move(result));
        return;
    case Operation::NoOperation:
        Q_UNREACHABLE();
    }
    finish(request, std::move(result), done);
}

void FileOpenWorker::showInFolder(const FileOpenRequest& request, FileOpenResult result)
{
    auto entry = Call(request, m_catalog, *m_canceled, this, result).findShown();
    if (!entry) {
        finish(request, std::move(result), std::unexpected(entry.error()));
        return;
    }
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        // A call on it never ends.
        openItsFolder(request, std::move(result), entry->folder, QStringLiteral("there is no session bus"));
        return;
    }
    const QString name = QStringLiteral("org.freedesktop.FileManager1");
    QDBusMessage message = QDBusMessage::createMethodCall(name, QStringLiteral("/org/freedesktop/FileManager1"), name,
                                                          QStringLiteral("ShowItems"));
    const QString address = QLatin1String("file://") + QString::fromLatin1(entry->path.toPercentEncoding("/"));
    message.setArguments({QStringList{address}, request.link.activationToken});
    auto* const answer = new QDBusPendingCallWatcher(bus.asyncCall(message, int(request.showTimeout.count())), this);
    connect(answer, &QDBusPendingCallWatcher::finished, this,
            [this, answer, request, result = std::move(result), folder = entry->folder]() mutable {
                answer->deleteLater();
                if (*m_canceled) {
                    return;
                }
                const QDBusPendingReply<> reply = *answer;
                if (!reply.isError()) {
                    result.startCount = 1;
                    finish(request, std::move(result), {});
                    return;
                }
                openItsFolder(request, std::move(result), folder, reply.error().message());
            });
}

void FileOpenWorker::openItsFolder(const FileOpenRequest& request, FileOpenResult result, const QByteArray& folder,
                                   const QString& reason)
{
    qCInfo(lcFileOpen) << "no file manager shows the entry, so its folder opens:" << reason;
    Call(request, m_catalog, *m_canceled, this, result).openFolderAt(folder);
    finish(request, std::move(result), {});
}

void FileOpenWorker::finish(const FileOpenRequest& request, FileOpenResult result,
                            const std::expected<void, OpenProblem>& done)
{
    if (*m_canceled) {
        return;
    }
    if (!done) {
        result.error = done.error().error;
        result.nameError = done.error().nameError;
        result.folderState = done.error().folderState;
        result.reason = done.error().reason;
    } else if (!result.failures.isEmpty()) {
        // The entries that are missing first were judged first, and a start
        // fails later. The order of the call is easier to read.
        std::ranges::stable_sort(result.failures, {}, [&request](const FileOpenFailure& failure) {
            return request.fileNames.indexOf(failure.fileName);
        });
        result.error = result.failures.constFirst().error;
        result.reason = result.failures.constFirst().reason;
    }
    result.reason = displayText(result.reason);
    Q_EMIT finished(result);
}

} // namespace PhosphorServiceFiles
