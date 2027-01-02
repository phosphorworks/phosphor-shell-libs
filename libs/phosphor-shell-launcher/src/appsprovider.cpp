// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppsProvider.h>

#include "launchhelpers_p.h"
#include "lookupthread_p.h"
#include "preparedstart_p.h"

#include <PhosphorDesktopLaunch/BusStart.h>
#include <PhosphorDesktopLaunch/LaunchPlan.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QCoreApplication>
#include <QDirIterator>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLocale>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <utility>

namespace {
Q_LOGGING_CATEGORY(lcApps, "phosphor.launcher.apps")

// Coalescing window for watcher-driven rescans. One package install emits
// several directoryChanged events, and each rescan re-parses every file in
// every applications directory.
constexpr int kRescanDebounceMs = 250;

QStringList currentDesktopFromEnvironment()
{
    const QString raw = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    return raw.split(u':', Qt::SkipEmptyParts);
}
} // namespace

namespace PhosphorShellLauncher {

using PhosphorRegistry::LauncherResult;

namespace {
// The locale name to scan with, honoring $LANGUAGE.
//
// $LANGUAGE is gettext's ordered preference list ("de:fr" means German, then
// French), and a user who reads more than one language sets it to say which
// they want first. Only its FIRST entry is used here, because the parser
// resolves one locale name into the spec's own fallback chain and cannot
// express a second, independent chain after it. That is still the difference
// between showing such a user their first choice and their system default.
QString preferredLocaleName()
{
    const QString language = qEnvironmentVariable("LANGUAGE");
    const QStringList preferred = language.split(u':', Qt::SkipEmptyParts);
    return preferred.isEmpty() ? QLocale::system().name() : preferred.first();
}

/// True for an app that has no command, and that the session bus starts.
bool isOnlyOnTheBus(const DesktopEntry& entry)
{
    return entry.exec.isEmpty() && entry.dbusActivatable;
}
} // namespace

AppsProvider::AppsProvider(QObject* parent)
    : AppsProvider(DesktopEntryScanner::defaultDirectories(), preferredLocaleName(), currentDesktopFromEnvironment(),
                   true, parent)
{
}

AppsProvider::AppsProvider(QStringList directories, QString locale, QStringList currentDesktop, QObject* parent)
    : AppsProvider(std::move(directories), std::move(locale), std::move(currentDesktop), false, parent)
{
}

// NOTE ON TRANSLATION. Every user-facing string in this library goes through
// QCoreApplication::translate with the "PhosphorShellLauncher" context, which
// reads as translatable, but the build's extraction step does not cover
// libs/phosphor-shell-launcher: there is no catalog for this context, so
// these strings ship in English whatever the locale. Adding the path to
// extraction is what makes them translatable; the calls are already in the
// right shape for that day.
AppsProvider::AppsProvider(QStringList directories, QString locale, QStringList currentDesktop, bool deferFirstScan,
                           QObject* parent)
    : ILauncherProvider(parent)
    , m_directories(std::move(directories))
    , m_locale(std::move(locale))
    , m_currentDesktop(std::move(currentDesktop))
    , m_watcher(new QFileSystemWatcher(this))
{
    armWatches();
    // Coalesce. A package install or an `update-desktop-database` run emits
    // several directoryChanged events in quick succession, and each one would
    // otherwise drive a full recursive scan-and-parse of every applications
    // directory.
    m_rescanTimer = new QTimer(this);
    m_rescanTimer->setSingleShot(true);
    m_rescanTimer->setInterval(kRescanDebounceMs);
    connect(m_rescanTimer, &QTimer::timeout, this, &AppsProvider::rescan);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        m_rescanTimer->start();
    });

    // On the production path the scan is posted rather than run here. It
    // walks every XDG applications directory and parses every file it finds,
    // and the shell constructs this provider before its first frame, so doing
    // it inline put roughly a thousand file opens on the startup critical
    // path for a surface nobody has opened yet. The queued call lands once
    // the event loop starts; recompute() then emits resultsChanged as usual
    // and the model picks it up with no other change.
    if (deferFirstScan) {
        QMetaObject::invokeMethod(this, &AppsProvider::rescan, Qt::QueuedConnection);
    } else {
        rescan();
    }
}

void AppsProvider::armWatches()
{
    // Re-armed on every rescan, not just at construction. A directory that
    // did not exist yet (a fresh account with no ~/.local/share/applications)
    // would otherwise never be watched, and QFileSystemWatcher drops a path
    // permanently when its directory is deleted, which a package manager that
    // replaces a directory rather than writing into it does routinely.
    const QStringList watched = m_watcher->directories();
    const auto watch = [this, &watched](const QString& dir) {
        if (QFileInfo::exists(dir) && !watched.contains(dir)) {
            m_watcher->addPath(dir);
        }
    };
    for (const QString& dir : std::as_const(m_directories)) {
        watch(dir);
        // Subdirectories too, because the SCAN is recursive: the spec's
        // vendor-prefix layout puts entries in `applications/kde4/` and
        // friends, and a distribution that installs there would have had its
        // apps found at startup and then never refreshed, since the only
        // watched directory never changed.
        QDirIterator it(dir, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            watch(it.next());
        }
    }
}

AppsProvider::~AppsProvider() = default;

QString AppsProvider::id() const
{
    return QStringLiteral("apps");
}

QString AppsProvider::displayName() const
{
    return QCoreApplication::translate("PhosphorShellLauncher", "Applications");
}

QString AppsProvider::iconName() const
{
    return QStringLiteral("applications-all");
}

void AppsProvider::setMaximumResults(int count)
{
    m_maximumResults = std::max(1, count);
}

int AppsProvider::maximumResults() const
{
    return m_maximumResults;
}

QList<DesktopEntry> AppsProvider::entries() const
{
    return m_catalog.entries();
}

QList<DesktopEntry> AppsProvider::entriesOf(const QString& category) const
{
    QList<DesktopEntry> found = entries();
    found.removeIf([&category](const DesktopEntry& entry) {
        return !entry.categories.contains(category);
    });
    std::ranges::sort(found, {}, &DesktopEntry::id);
    return found;
}

void AppsProvider::rescan()
{
    armWatches();
    QList<DesktopEntry> scanned = DesktopEntryScanner::scan(m_directories, m_locale, m_currentDesktop);
    const bool changed = !m_catalog.matchesSummary(scanned);
    m_catalog.replaceAll(std::move(scanned));
    qCDebug(lcApps) << "scanned" << m_catalog.size() << "application(s) from" << m_directories;
    recompute();
    if (changed) {
        Q_EMIT entriesChanged();
    }
}

void AppsProvider::setListOnEmptyQuery(bool enabled)
{
    if (m_listOnEmptyQuery == enabled) {
        return;
    }
    m_listOnEmptyQuery = enabled;
    recompute();
}

void AppsProvider::setPinnedIds(const QStringList& ids)
{
    if (m_pinnedIds == ids) {
        return;
    }
    m_pinnedIds = ids;
    recompute();
}

void AppsProvider::setQuery(const QString& query)
{
    m_query = query;
    recompute();
}

void AppsProvider::recompute()
{
    // Keep the previous answer so the emission below can be conditional.
    // Every resultsChanged costs the model a full reset, which destroys every
    // delegate and drops the surface's selected row, and a watcher-driven
    // rescan that finds nothing new would otherwise do exactly that.
    const QList<LauncherResult> previous = std::move(m_results);
    m_results.clear();
    if (!m_query.isEmpty() || m_listOnEmptyQuery) {
        std::array<std::byte, 16384> scratchBuf;
        std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
        std::pmr::vector<ScoredApp> scored(&arena);
        scored.reserve(std::min<std::size_t>(m_catalog.size(), scratchBuf.size() / sizeof(ScoredApp)));
        m_catalog.query(m_query, m_listOnEmptyQuery, m_maximumResults, SecondaryFieldPenalty, scored);

        if (!scored.empty()) {
            const QString openLabel = QCoreApplication::translate("PhosphorShellLauncher", "Open");
            const bool emptyQuery = m_query.isEmpty();
            m_results.reserve(static_cast<qsizetype>(scored.size()));
            const auto append = [this, &openLabel](const DesktopEntry& entry, int score) {
                LauncherResult r;
                r.id = entry.id;
                r.title = entry.name;
                r.subtitle = entry.genericName.isEmpty() ? entry.comment : entry.genericName;
                r.iconName = entry.icon;
                r.score = score;
                r.primaryActionLabel = openLabel;
                m_results.append(std::move(r));
            };
            for (const ScoredApp& s : scored) {
                if (const DesktopEntry* entry = m_catalog.entryAtDense(s.denseIndex)) {
                    append(*entry, emptyQuery ? -100 : s.score);
                }
            }
            if (emptyQuery && !m_pinnedIds.isEmpty()) {
                const auto listed = [this](const QString& id) {
                    return std::any_of(m_results.cbegin(), m_results.cend(), [&id](const LauncherResult& r) {
                        return r.id == id;
                    });
                };
                const QList<DesktopEntry> entries = m_catalog.entries();
                for (const DesktopEntry& entry : entries) {
                    if (m_pinnedIds.contains(entry.id, Qt::CaseInsensitive) && !listed(entry.id)) {
                        append(entry, -100);
                    }
                }
            }
        }
    }
    if (m_results == previous) {
        return;
    }
    Q_EMIT resultsChanged();
}

QList<LauncherResult> AppsProvider::results() const
{
    return m_results;
}

bool AppsProvider::activate(const QString& resultId, Activation activation)
{
    if (activation != Activation::Primary) {
        return false;
    }
    // Resolved against the OFFERED rows, not against every scanned entry.
    // The contract says an id the provider did not hand out is unknown, and
    // searching the whole catalog meant a stale id for an application that
    // was filtered out, or never listed under this query at all, still
    // launched it.
    const bool offered = std::any_of(m_results.cbegin(), m_results.cend(), [&resultId](const LauncherResult& r) {
        return r.id == resultId;
    });
    if (!offered) {
        qCWarning(lcApps) << "activate: unknown result" << resultId;
        return false;
    }
    const AppHandle handle = m_catalog.findById(resultId);
    if (const DesktopEntry* entry = m_catalog.entry(handle)) {
        // Copies, because the host can scan again or set another callback in the
        // call.
        const DesktopEntry started = *entry;
        const LaunchCallback callback = m_launchCallback;
        return callback ? callback(started) : launch(started);
    }
    qCWarning(lcApps) << "activate: offered result" << resultId << "no longer in the catalog";
    return false;
}

void AppsProvider::setLaunchCallback(LaunchCallback callback)
{
    m_launchCallback = std::move(callback);
}

std::function<std::expected<PreparedStart, StartFailure>()> AppsProvider::lookUpOf(const DesktopEntry& entry,
                                                                                   const LaunchOptions& options)
{
    return [entry, context = Private::launchContext(options)]() -> std::expected<PreparedStart, StartFailure> {
        PreparedStart::Data data{.context = context, .plan = {}, .busName = {}};
        if (isOnlyOnTheBus(entry)) {
            data.busName = PhosphorDesktopLaunch::busNameOf(entry.filePath);
            if (data.busName.isEmpty()) {
                return std::unexpected(
                    StartFailure{.reason = QStringLiteral("The app has no command and no D-Bus name")});
            }
        } else {
            auto plan = Private::planFor(entry, context);
            if (!plan) {
                return std::unexpected(std::move(plan.error()));
            }
            data.plan = *std::move(plan);
        }
        return PreparedStart(std::make_shared<const PreparedStart::Data>(std::move(data)));
    };
}

QFuture<std::expected<PreparedStart, StartFailure>> AppsProvider::prepare(const DesktopEntry& entry,
                                                                          const LaunchOptions& options)
{
    auto lookUp = lookUpOf(entry, options);
    // The name on the bus needs no file.
    return isOnlyOnTheBus(entry) ? QtFuture::makeReadyValueFuture(lookUp()) : Private::runInAThread(std::move(lookUp));
}

std::expected<void, QString> AppsProvider::start(const DesktopEntry& entry, const LaunchOptions& options)
{
    const auto prepared = lookUpOf(entry, options)();
    return prepared ? prepared->start(options.activationToken) : std::unexpected(prepared.error().reason);
}

bool AppsProvider::launch(const DesktopEntry& entry)
{
    const auto started = start(entry);
    if (!started) {
        qCWarning(lcApps) << "launch:" << entry.id << started.error();
    }
    return started.has_value();
}

} // namespace PhosphorShellLauncher
