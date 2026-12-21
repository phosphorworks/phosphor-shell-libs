// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/WindowsProvider.h>

#include "fuzzyinternal_p.h"

#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMetaMethod>
#include <QMetaObject>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory_resource>

namespace {
Q_LOGGING_CATEGORY(lcWindows, "phosphor.launcher.windows")

// Window titles come from the client and have no length bound. The matcher's
// cost is proportional to the candidate, and this runs per window per
// keystroke, so truncate to far more than a title needs to be identifiable.
constexpr int kMaxCandidateChars = 512;

// Match the cap the sibling providers apply, so one launcher does not present
// three different result-count policies. Applied AFTER ranking, so the best
// matches survive rather than the first ones found.
constexpr int kMaximumResults = 24;

QString safeIconName(const QString& appId)
{
    return (appId.contains(u'/') || QDir::isAbsolutePath(appId)) ? QString() : appId;
}

QString stripDesktopSuffix(const QString& value)
{
    static const QString kSuffix = QStringLiteral(".desktop");
    if (value.endsWith(kSuffix, Qt::CaseInsensitive)) {
        return value.left(value.size() - kSuffix.size());
    }
    return value;
}

QString lastSegment(const QString& value)
{
    const QString bare = stripDesktopSuffix(value.trimmed());
    const qsizetype dot = bare.lastIndexOf(u'.');
    return dot >= 0 ? bare.mid(dot + 1) : bare;
}

QString safeDesktopEntryIcon(const QString& icon)
{
    if (icon.isEmpty()) {
        return {};
    }
    if (QDir::isAbsolutePath(icon)) {
        const QFileInfo info(icon);
        return info.exists() && info.isFile() ? icon : QString();
    }
    return icon.contains(u'/') ? QString() : icon;
}
} // namespace

namespace PhosphorShellLauncher {

using PhosphorRegistry::LauncherResult;

WindowsProvider::WindowsProvider(QAbstractItemModel* toplevels, QObject* parent)
    : ILauncherProvider(parent)
    , m_toplevels(toplevels)
{
    if (!m_toplevels) {
        qCWarning(lcWindows) << "no toplevel model; provider is inert";
        return;
    }
    const QHash<int, QByteArray> roles = m_toplevels->roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        if (it.value() == "toplevel") {
            m_toplevelRole = it.key();
            break;
        }
    }
    if (m_toplevelRole < 0) {
        qCWarning(lcWindows) << "toplevel model has no 'toplevel' role; provider is inert";
        m_toplevels = nullptr;
        return;
    }
    watchToplevels();
    const auto refresh = [this] {
        onModelChanged();
    };
    connect(m_toplevels, &QAbstractItemModel::rowsInserted, this, refresh);
    connect(m_toplevels, &QAbstractItemModel::rowsRemoved, this, refresh);
    connect(m_toplevels, &QAbstractItemModel::modelReset, this, refresh);
    connect(m_toplevels, &QAbstractItemModel::dataChanged, this, refresh);
    // A model that reorders through moveRows or layoutChanged rather than
    // insert/remove would otherwise leave the cached rows stale.
    connect(m_toplevels, &QAbstractItemModel::rowsMoved, this, refresh);
    connect(m_toplevels, &QAbstractItemModel::layoutChanged, this, refresh);
}

WindowsProvider::~WindowsProvider() = default;

QString WindowsProvider::id() const
{
    return QStringLiteral("windows");
}

QString WindowsProvider::displayName() const
{
    return QCoreApplication::translate("PhosphorShellLauncher", "Windows");
}

QString WindowsProvider::iconName() const
{
    return QStringLiteral("preferences-system-windows");
}

bool WindowsProvider::listsOnEmptyQuery() const
{
    return true;
}

QObject* WindowsProvider::toplevelAt(int row) const
{
    if (!m_toplevels) {
        return nullptr;
    }
    return m_toplevels->data(m_toplevels->index(row, 0), m_toplevelRole).value<QObject*>();
}

QObject* WindowsProvider::toplevelFor(const QString& resultId) const
{
    if (!m_toplevels) {
        return nullptr;
    }
    const int rows = m_toplevels->rowCount();
    for (int row = 0; row < rows; ++row) {
        QObject* obj = toplevelAt(row);
        if (obj && QString::number(reinterpret_cast<quintptr>(obj)) == resultId) {
            return obj;
        }
    }
    return nullptr;
}

void WindowsProvider::setNativeWindows(const QVariantList& windows)
{
    std::vector<NativeWindowEntry> parsed;
    parsed.reserve(static_cast<std::size_t>(windows.size()));
    for (const QVariant& item : windows) {
        const QVariantMap window = item.toMap();
        QString id = window.value(QStringLiteral("windowId")).toString();
        if (id.isEmpty()) {
            continue;
        }
        QString title = window.value(QStringLiteral("title")).toString().left(kMaxCandidateChars);
        QString appId = window.value(QStringLiteral("appId")).toString().left(kMaxCandidateChars);
        QString subtitle = window.value(QStringLiteral("subtitle"), appId).toString();
        QString iconName = safeDesktopEntryIcon(window.value(QStringLiteral("iconName")).toString());
        parsed.push_back(NativeWindowEntry{std::move(id), std::move(title), std::move(appId), std::move(subtitle),
                                           std::move(iconName)});
    }
    if (m_native && parsed == m_nativeEntries) {
        return;
    }
    m_native = true;
    m_nativeEntries = std::move(parsed);
    recompute();
}

void WindowsProvider::setAppsProvider(AppsProvider* provider)
{
    if (m_appsProvider == provider && (provider != nullptr || m_desktopEntries.isEmpty())) {
        return;
    }
    if (m_appsProvider) {
        disconnect(m_appsProvider, nullptr, this, nullptr);
    }
    m_appsProvider = provider;
    if (m_appsProvider) {
        connect(m_appsProvider, &AppsProvider::entriesChanged, this, &WindowsProvider::onAppsChanged);
        connect(m_appsProvider, &QObject::destroyed, this, [this] {
            m_appsProvider.clear();
            m_desktopEntries.clear();
            recompute();
        });
        m_desktopEntries = m_appsProvider->entries();
    } else {
        m_desktopEntries.clear();
    }
    recompute();
}

void WindowsProvider::onAppsChanged()
{
    if (m_appsProvider) {
        m_desktopEntries = m_appsProvider->entries();
    } else {
        m_desktopEntries.clear();
    }
    recompute();
}

QString WindowsProvider::resolveIconName(const QString& appId) const
{
    const QString safe = safeIconName(appId);
    if (safe.isEmpty()) {
        return {};
    }
    const QString cleaned = stripDesktopSuffix(safe.trimmed());
    if (!cleaned.isEmpty() && !m_desktopEntries.isEmpty()) {
        const DesktopEntry* matched = nullptr;
        for (const DesktopEntry& entry : m_desktopEntries) {
            if (entry.id.compare(cleaned, Qt::CaseInsensitive) == 0) {
                matched = &entry;
                break;
            }
        }
        if (!matched) {
            for (const DesktopEntry& entry : m_desktopEntries) {
                if (!entry.startupWMClass.isEmpty()
                    && entry.startupWMClass.compare(cleaned, Qt::CaseInsensitive) == 0) {
                    matched = &entry;
                    break;
                }
            }
        }
        if (!matched) {
            const QString tail = lastSegment(cleaned);
            if (!tail.isEmpty()) {
                for (const DesktopEntry& entry : m_desktopEntries) {
                    if (lastSegment(entry.id).compare(tail, Qt::CaseInsensitive) == 0) {
                        matched = &entry;
                        break;
                    }
                }
            }
        }
        if (matched) {
            const QString entryIcon = safeDesktopEntryIcon(matched->icon);
            if (!entryIcon.isEmpty()) {
                return entryIcon;
            }
        }
    }
    return safe;
}

void WindowsProvider::setQuery(const QString& query)
{
    m_query = query;
    recompute();
}

void WindowsProvider::onModelChanged()
{
    watchToplevels();
    recompute();
}

void WindowsProvider::watchToplevels()
{
    if (!m_toplevels) {
        return;
    }
    const int rows = m_toplevels->rowCount();
    const QMetaMethod recomputeSlot = metaObject()->method(metaObject()->indexOfSlot("recompute()"));
    for (int row = 0; row < rows; ++row) {
        QObject* obj = toplevelAt(row);
        if (!obj || m_watched.contains(obj)) {
            continue;
        }
        // Connected by NAME rather than to a typed signal, for the same
        // reason the role lookup is by name: this library does not link the
        // Wayland toplevel type, and a host can pass any model whose rows
        // carry these notifications.
        const QMetaObject* meta = obj->metaObject();
        for (const char* signalName : {"titleChanged()", "appIdChanged()", "iconNameChanged()"}) {
            const int index = meta->indexOfSignal(signalName);
            if (index < 0) {
                continue;
            }
            connect(obj, meta->method(index), this, recomputeSlot);
        }
        connect(obj, &QObject::destroyed, this, [this](QObject* dead) {
            m_watched.remove(dead);
        });
        m_watched.insert(obj);
    }
}

void WindowsProvider::recompute()
{
    // See AppsProvider::recompute: this runs on every window open and close
    // for the whole session, including while the launcher is closed.
    const QList<LauncherResult> previous = std::move(m_results);
    m_results.clear();

    const bool emptyQuery = m_query.isEmpty();
    const bool smartCase = !emptyQuery && FuzzyMatcher::patternIsCaseSensitive(m_query);
    const Detail::PreparedPattern prepared(m_query, smartCase);

    struct ScoredIdx
    {
        int index = 0;
        int score = 0;
    };

    std::array<std::byte, 4096> scratchBuf;
    std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
    std::pmr::vector<ScoredIdx> scored(&arena);

    const auto rankTopK = [&scored]() {
        const auto cmp = [](const ScoredIdx& a, const ScoredIdx& b) {
            if (a.score != b.score) {
                return a.score > b.score;
            }
            return a.index < b.index;
        };
        const std::size_t limit = static_cast<std::size_t>(kMaximumResults);
        if (scored.size() > limit) {
            std::partial_sort(scored.begin(), scored.begin() + static_cast<std::ptrdiff_t>(limit), scored.end(), cmp);
            scored.resize(limit);
        } else {
            std::sort(scored.begin(), scored.end(), cmp);
        }
    };

    if (m_native) {
        const int count = static_cast<int>(m_nativeEntries.size());
        if (emptyQuery) {
            const int take = std::min(count, kMaximumResults);
            scored.reserve(static_cast<std::size_t>(take));
            for (int i = 0; i < take; ++i) {
                scored.push_back({i, 0});
            }
        } else {
            scored.reserve(static_cast<std::size_t>(count));
            for (int i = 0; i < count; ++i) {
                const NativeWindowEntry& w = m_nativeEntries[static_cast<std::size_t>(i)];
                int best = -1;
                if (const auto s = Detail::matchScorePrepared(prepared, w.title)) {
                    best = *s;
                }
                if (const auto s = Detail::matchScorePrepared(prepared, w.appId)) {
                    best = std::max(best, *s);
                }
                if (best >= 0) {
                    scored.push_back({i, best});
                }
            }
            rankTopK();
        }

        if (!scored.empty()) {
            const QString actionLabel = QCoreApplication::translate("PhosphorShellLauncher", "Switch to");
            m_results.reserve(static_cast<qsizetype>(scored.size()));
            for (const ScoredIdx& hit : scored) {
                const NativeWindowEntry& w = m_nativeEntries[static_cast<std::size_t>(hit.index)];
                LauncherResult r;
                r.id = w.id;
                r.title = w.title.isEmpty() ? w.appId : w.title;
                r.subtitle = w.subtitle;
                r.iconName = !w.iconName.isEmpty() ? w.iconName : resolveIconName(w.appId);
                r.score = hit.score;
                r.primaryActionLabel = actionLabel;
                m_results.append(std::move(r));
            }
        }
    } else if (m_toplevels) {
        const int rows = m_toplevels->rowCount();
        if (emptyQuery) {
            for (int row = 0; row < rows && static_cast<int>(scored.size()) < kMaximumResults; ++row) {
                if (toplevelAt(row) != nullptr) {
                    scored.push_back({row, 0});
                }
            }
        } else {
            scored.reserve(static_cast<std::size_t>(std::max(0, rows)));
            for (int row = 0; row < rows; ++row) {
                QObject* obj = toplevelAt(row);
                if (!obj) {
                    continue;
                }
                const QString title = obj->property("title").toString().left(kMaxCandidateChars);
                const QString appId = obj->property("appId").toString().left(kMaxCandidateChars);
                int best = -1;
                if (const auto s = Detail::matchScorePrepared(prepared, title)) {
                    best = *s;
                }
                if (const auto s = Detail::matchScorePrepared(prepared, appId)) {
                    best = std::max(best, *s);
                }
                if (best >= 0) {
                    scored.push_back({row, best});
                }
            }
            rankTopK();
        }

        if (!scored.empty()) {
            const QString actionLabel = QCoreApplication::translate("PhosphorShellLauncher", "Switch to");
            m_results.reserve(static_cast<qsizetype>(scored.size()));
            for (const ScoredIdx& hit : scored) {
                QObject* obj = toplevelAt(hit.index);
                if (!obj) {
                    continue;
                }
                const QString title = obj->property("title").toString().left(kMaxCandidateChars);
                const QString appId = obj->property("appId").toString().left(kMaxCandidateChars);
                const QString explicitIcon = safeDesktopEntryIcon(obj->property("iconName").toString());
                LauncherResult r;
                r.id = QString::number(reinterpret_cast<quintptr>(obj));
                r.title = title.isEmpty() ? appId : title;
                r.subtitle = appId;
                r.iconName = !explicitIcon.isEmpty() ? explicitIcon : resolveIconName(appId);
                r.score = hit.score;
                r.primaryActionLabel = actionLabel;
                m_results.append(std::move(r));
            }
        }
    }

    if (m_results == previous) {
        return;
    }
    Q_EMIT resultsChanged();
}

QList<LauncherResult> WindowsProvider::results() const
{
    return m_results;
}

bool WindowsProvider::activate(const QString& resultId, Activation activation)
{
    if (activation != Activation::Primary) {
        return false;
    }
    if (m_native) {
        for (const NativeWindowEntry& w : m_nativeEntries) {
            if (w.id == resultId) {
                Q_EMIT nativeWindowActivated(resultId);
                return true;
            }
        }
        return false;
    }
    QObject* toplevel = toplevelFor(resultId);
    if (!toplevel) {
        qCWarning(lcWindows) << "activate: window is gone" << resultId;
        return false;
    }
    // invokeMethod reports whether the method was CALLED, not whether it did
    // anything: activate() returns void.
    if (!QMetaObject::invokeMethod(toplevel, "activate")) {
        qCWarning(lcWindows) << "activate: toplevel object has no activate()";
        return false;
    }
    return true;
}

} // namespace PhosphorShellLauncher
