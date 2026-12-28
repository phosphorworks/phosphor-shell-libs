// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppStripModel.h>
#include <PhosphorShellLauncher/AppsProvider.h>

#include <QAbstractItemModel>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QMetaMethod>
#include <QMetaObject>

#include <algorithm>
#include <utility>

namespace PhosphorShellLauncher {

namespace {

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

QString displayNameFromAppId(const QString& appId)
{
    QString seg = lastSegment(appId);
    if (seg.isEmpty()) {
        return QStringLiteral("Application");
    }
    seg[0] = seg[0].toUpper();
    return seg;
}

QString fallbackLineIcon(const QString& appId, const DesktopEntry* entry)
{
    if (entry) {
        for (const QString& category : entry->categories) {
            if (category.compare(QLatin1StringView("TerminalEmulator"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("terminal");
            }
            if (category.compare(QLatin1StringView("WebBrowser"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("globe");
            }
            if (category.compare(QLatin1StringView("FileManager"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("folder");
            }
            if (category.compare(QLatin1StringView("Audio"), Qt::CaseInsensitive) == 0
                || category.compare(QLatin1StringView("Music"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("music");
            }
            if (category.compare(QLatin1StringView("Chat"), Qt::CaseInsensitive) == 0
                || category.compare(QLatin1StringView("InstantMessaging"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("chat");
            }
            if (category.compare(QLatin1StringView("TextEditor"), Qt::CaseInsensitive) == 0
                || category.compare(QLatin1StringView("Development"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("edit");
            }
            if (category.compare(QLatin1StringView("Settings"), Qt::CaseInsensitive) == 0) {
                return QStringLiteral("settings");
            }
        }
    }
    const QString lower = appId.toLower();
    if (lower.contains(QLatin1StringView("term")) || lower.contains(QLatin1StringView("kitty"))
        || lower.contains(QLatin1StringView("foot")) || lower.contains(QLatin1StringView("konsole"))
        || lower.contains(QLatin1StringView("alacritty"))) {
        return QStringLiteral("terminal");
    }
    if (lower.contains(QLatin1StringView("fox")) || lower.contains(QLatin1StringView("chrom"))
        || lower.contains(QLatin1StringView("browser"))) {
        return QStringLiteral("globe");
    }
    if (lower.contains(QLatin1StringView("file")) || lower.contains(QLatin1StringView("dolphin"))
        || lower.contains(QLatin1StringView("nautilus"))) {
        return QStringLiteral("folder");
    }
    if (lower.contains(QLatin1StringView("code")) || lower.contains(QLatin1StringView("edit"))
        || lower.contains(QLatin1StringView("kate")) || lower.contains(QLatin1StringView("vim"))) {
        return QStringLiteral("edit");
    }
    if (lower.contains(QLatin1StringView("chat")) || lower.contains(QLatin1StringView("mail"))
        || lower.contains(QLatin1StringView("message"))) {
        return QStringLiteral("chat");
    }
    if (lower.contains(QLatin1StringView("music")) || lower.contains(QLatin1StringView("audio"))) {
        return QStringLiteral("music");
    }
    return QStringLiteral("window");
}

QString safeDesktopIcon(const QString& icon)
{
    if (icon.isEmpty()) {
        return {};
    }
    if (QDir::isAbsolutePath(icon)) {
        return QFileInfo::exists(icon) && QFileInfo(icon).isFile() ? icon : QString();
    }
    if (icon.contains(u'/')) {
        return {};
    }
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr) {
        return QIcon::hasThemeIcon(icon) ? icon : QString();
    }
    return icon;
}

} // namespace

AppStripModel::AppStripModel(QObject* parent)
    : QObject(parent)
{
}

AppStripModel::~AppStripModel() = default;

void AppStripModel::setAppsProvider(AppsProvider* provider)
{
    if (m_appsProvider == provider) {
        return;
    }
    if (m_appsProvider) {
        disconnect(m_appsProvider, nullptr, this, nullptr);
    }
    m_appsProvider = provider;
    if (m_appsProvider) {
        connect(m_appsProvider, &AppsProvider::entriesChanged, this, &AppStripModel::onAppsChanged);
        m_entries = m_appsProvider->entries();
    } else {
        m_entries.clear();
    }
    rebuild();
}

void AppStripModel::setDesktopEntries(QList<DesktopEntry> entries)
{
    m_entries = std::move(entries);
    rebuild();
}

void AppStripModel::setToplevelModel(QAbstractItemModel* model)
{
    if (m_toplevelModel == model) {
        return;
    }
    if (m_toplevelModel) {
        disconnect(m_toplevelModel, nullptr, this, nullptr);
    }
    for (QObject* watched : std::as_const(m_watchedToplevels)) {
        disconnect(watched, nullptr, this, nullptr);
    }
    m_watchedToplevels.clear();
    m_toplevelModel = model;
    m_toplevelRole = -1;

    if (m_toplevelModel) {
        const QHash<int, QByteArray> roles = m_toplevelModel->roleNames();
        for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
            if (it.value() == "toplevel") {
                m_toplevelRole = it.key();
                break;
            }
        }
        if (m_toplevelRole >= 0) {
            connect(m_toplevelModel, &QAbstractItemModel::rowsInserted, this, &AppStripModel::onToplevelModelChanged);
            connect(m_toplevelModel, &QAbstractItemModel::rowsRemoved, this, &AppStripModel::onToplevelModelChanged);
            connect(m_toplevelModel, &QAbstractItemModel::modelReset, this, &AppStripModel::onToplevelModelChanged);
            connect(m_toplevelModel, &QAbstractItemModel::dataChanged, this, &AppStripModel::onToplevelModelChanged);
            connect(m_toplevelModel, &QAbstractItemModel::rowsMoved, this, &AppStripModel::onToplevelModelChanged);
            connect(m_toplevelModel, &QAbstractItemModel::layoutChanged, this, &AppStripModel::onToplevelModelChanged);
            watchToplevels();
        }
    }
    rebuild();
}

void AppStripModel::setNativeWindows(const QVariantList& windows)
{
    if (m_nativeWindows == windows) {
        return;
    }
    m_nativeWindows = windows;
    rebuild();
}

void AppStripModel::setNotificationCounts(const QHash<QString, int>& counts)
{
    QHash<QString, int> normalized;
    normalized.reserve(counts.size());
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const QString key = it.key().trimmed().toLower();
        if (key.isEmpty() || it.value() <= 0) {
            continue;
        }
        normalized[key] += it.value();
    }
    if (m_notificationCounts == normalized) {
        return;
    }
    m_notificationCounts = std::move(normalized);
    rebuild();
}

void AppStripModel::setLaunchCallback(LaunchCallback callback)
{
    m_launchCallback = std::move(callback);
}

QVariantList AppStripModel::items() const
{
    return m_items;
}

QStringList AppStripModel::pinnedIds() const
{
    return m_pinnedIds;
}

void AppStripModel::setPinnedIds(const QStringList& ids)
{
    QStringList deduped;
    deduped.reserve(ids.size());
    for (const QString& raw : ids) {
        const QString id = raw.trimmed();
        if (!id.isEmpty() && !deduped.contains(id)) {
            deduped.append(id);
        }
    }
    if (m_pinnedIds == deduped) {
        return;
    }
    m_pinnedIds = std::move(deduped);
    rebuild();
    Q_EMIT pinnedIdsChanged();
}

QString AppStripModel::scope() const
{
    return m_scope;
}

void AppStripModel::setScope(const QString& scope)
{
    const QString normalized =
        scope == QLatin1StringView("workspace") ? QStringLiteral("workspace") : QStringLiteral("all");
    if (m_scope == normalized) {
        return;
    }
    m_scope = normalized;
    rebuild();
    Q_EMIT scopeChanged();
}

QString AppStripModel::grouping() const
{
    return m_grouping;
}

void AppStripModel::setGrouping(const QString& grouping)
{
    const QString normalized =
        grouping == QLatin1StringView("window") ? QStringLiteral("window") : QStringLiteral("app");
    if (m_grouping == normalized) {
        return;
    }
    m_grouping = normalized;
    rebuild();
    Q_EMIT groupingChanged();
}

int AppStripModel::activeWorkspace() const
{
    return m_activeWorkspace;
}

void AppStripModel::setActiveWorkspace(int workspace)
{
    if (m_activeWorkspace == workspace) {
        return;
    }
    m_activeWorkspace = workspace;
    if (m_scope == QLatin1StringView("workspace")) {
        rebuild();
    }
    Q_EMIT activeWorkspaceChanged();
}

bool AppStripModel::includeSeparators() const
{
    return m_includeSeparators;
}

void AppStripModel::setIncludeSeparators(bool include)
{
    if (m_includeSeparators == include) {
        return;
    }
    m_includeSeparators = include;
    rebuild();
    Q_EMIT includeSeparatorsChanged();
}

bool AppStripModel::hasActiveWindow() const
{
    return m_hasActiveWindow;
}

void AppStripModel::onAppsChanged()
{
    if (m_appsProvider) {
        m_entries = m_appsProvider->entries();
    }
    rebuild();
}

void AppStripModel::onToplevelModelChanged()
{
    watchToplevels();
    rebuild();
}

void AppStripModel::watchToplevels()
{
    if (!m_toplevelModel || m_toplevelRole < 0) {
        return;
    }
    const int rows = m_toplevelModel->rowCount();
    for (int row = 0; row < rows; ++row) {
        QObject* obj = m_toplevelModel->data(m_toplevelModel->index(row, 0), m_toplevelRole).value<QObject*>();
        if (!obj || m_watchedToplevels.contains(obj)) {
            continue;
        }
        m_watchedToplevels.insert(obj);
        connect(obj, &QObject::destroyed, this, [this, obj] {
            m_watchedToplevels.remove(obj);
        });
        const QMetaObject* meta = obj->metaObject();
        const QMetaMethod refreshSlot = metaObject()->method(metaObject()->indexOfSlot("onToplevelModelChanged()"));
        const auto connectIfPresent = [this, obj, meta, &refreshSlot](const char* signal) {
            const int sigIdx = meta->indexOfSignal(signal);
            if (sigIdx >= 0) {
                connect(obj, meta->method(sigIdx), this, refreshSlot);
            }
        };
        connectIfPresent("titleChanged()");
        connectIfPresent("appIdChanged()");
        connectIfPresent("stateChanged()");
        connectIfPresent("closedChanged()");
        connectIfPresent("workspaceChanged()");
    }
}

const DesktopEntry* AppStripModel::matchDesktopEntry(const QString& appId) const
{
    const QString cleaned = stripDesktopSuffix(appId.trimmed());
    if (cleaned.isEmpty()) {
        return nullptr;
    }
    for (const DesktopEntry& entry : m_entries) {
        if (entry.id.compare(cleaned, Qt::CaseInsensitive) == 0) {
            return &entry;
        }
    }
    for (const DesktopEntry& entry : m_entries) {
        if (!entry.startupWMClass.isEmpty() && entry.startupWMClass.compare(cleaned, Qt::CaseInsensitive) == 0) {
            return &entry;
        }
    }
    const QString tail = lastSegment(cleaned);
    for (const DesktopEntry& entry : m_entries) {
        if (lastSegment(entry.id).compare(tail, Qt::CaseInsensitive) == 0) {
            return &entry;
        }
    }
    return nullptr;
}

QString AppStripModel::canonicalId(const QString& appId) const
{
    if (const DesktopEntry* entry = matchDesktopEntry(appId)) {
        return entry->id;
    }
    return stripDesktopSuffix(appId.trimmed());
}

QString AppStripModel::windowKey(const WindowRecord& win) const
{
    QString key = canonicalId(win.appId);
    if (key.isEmpty()) {
        key = QStringLiteral("window:") + win.id;
    }
    return key;
}

int AppStripModel::notificationCountFor(const QString& appId, const DesktopEntry* entry) const
{
    if (m_notificationCounts.isEmpty()) {
        return 0;
    }
    auto lookup = [this](const QString& key) -> int {
        if (key.isEmpty()) {
            return 0;
        }
        const auto it = m_notificationCounts.constFind(key.toLower());
        return it != m_notificationCounts.constEnd() ? std::max(0, it.value()) : 0;
    };
    if (const int c = lookup(appId); c > 0) {
        return c;
    }
    if (entry) {
        if (const int c = lookup(entry->id); c > 0) {
            return c;
        }
        if (const int c = lookup(entry->name); c > 0) {
            return c;
        }
        if (const int c = lookup(lastSegment(entry->id)); c > 0) {
            return c;
        }
    }
    return lookup(lastSegment(appId));
}

QList<AppStripModel::WindowRecord> AppStripModel::collectWindows() const
{
    QList<WindowRecord> out;
    if (m_toplevelModel && m_toplevelRole >= 0) {
        const int rows = m_toplevelModel->rowCount();
        out.reserve(rows);
        for (int row = 0; row < rows; ++row) {
            QObject* obj = m_toplevelModel->data(m_toplevelModel->index(row, 0), m_toplevelRole).value<QObject*>();
            if (!obj || obj->property("closed").toBool()) {
                continue;
            }
            WindowRecord rec;
            rec.id = QString::number(reinterpret_cast<quintptr>(obj));
            rec.appId = obj->property("appId").toString().trimmed();
            rec.title = obj->property("title").toString().trimmed();
            rec.focused = obj->property("activated").toBool();
            rec.minimized = obj->property("minimized").toBool();
            rec.attention = obj->property("urgent").toBool() || obj->property("attention").toBool();
            const QVariant wsVar = obj->property("workspace");
            if (wsVar.isValid() && !wsVar.isNull()) {
                bool ok = false;
                const int ws = wsVar.toInt(&ok);
                if (ok) {
                    rec.workspace = ws;
                }
            }
            rec.toplevel = obj;
            out.append(std::move(rec));
        }
        return out;
    }

    out.reserve(m_nativeWindows.size());
    for (const QVariant& value : m_nativeWindows) {
        const QVariantMap map = value.toMap();
        const QString winId = map.value(QStringLiteral("windowId")).toString();
        if (winId.isEmpty()) {
            continue;
        }
        WindowRecord rec;
        rec.id = winId;
        rec.appId = map.value(QStringLiteral("appId")).toString().trimmed();
        rec.title = map.value(QStringLiteral("title")).toString().trimmed();
        rec.focused = map.value(QStringLiteral("focused")).toBool();
        rec.attention = map.value(QStringLiteral("attention")).toBool() || map.value(QStringLiteral("urgent")).toBool();
        rec.minimized = map.value(QStringLiteral("minimized")).toBool();
        const QVariant wsVar = map.value(QStringLiteral("workspace"));
        if (wsVar.isValid() && !wsVar.isNull()) {
            bool ok = false;
            const int ws = wsVar.toInt(&ok);
            if (ok) {
                rec.workspace = ws;
            }
        }
        rec.native = true;
        out.append(std::move(rec));
    }
    return out;
}

void AppStripModel::rebuild()
{
    const QList<WindowRecord> allWindows = collectWindows();
    m_lastWindows = allWindows;

    const bool filterByWorkspace = (m_scope == QLatin1StringView("workspace")) && (m_activeWorkspace >= 0);
    QList<WindowRecord> visibleWindows;
    visibleWindows.reserve(allWindows.size());
    bool anyActive = false;
    for (const WindowRecord& win : allWindows) {
        if (filterByWorkspace && win.workspace >= 0 && win.workspace != m_activeWorkspace) {
            continue;
        }
        if (win.focused && !win.minimized) {
            anyActive = true;
        }
        visibleWindows.append(win);
    }

    // Group visible windows by canonical app id.
    QHash<QString, QList<WindowRecord>> windowsByApp;
    QStringList runningOrder;
    for (const WindowRecord& win : visibleWindows) {
        const QString key = windowKey(win);
        if (!windowsByApp.contains(key)) {
            runningOrder.append(key);
        }
        windowsByApp[key].append(win);
    }

    auto makeAppMap = [this](const QString& key, bool pinned, const QList<WindowRecord>& wins,
                             const QString& singleWindowId = {}) -> QVariantMap {
        const DesktopEntry* entry = matchDesktopEntry(key);
        const QString name = entry ? entry->name : displayNameFromAppId(key);
        const QString desktopIcon = entry ? safeDesktopIcon(entry->icon) : safeDesktopIcon(key);
        const QString lineIcon = fallbackLineIcon(key, entry);
        bool focused = false;
        bool attention = false;
        QStringList titles;
        QVariantList winList;
        titles.reserve(wins.size());
        winList.reserve(wins.size());
        for (const WindowRecord& win : wins) {
            focused = focused || win.focused;
            attention = attention || win.attention;
            const QString label = win.title.isEmpty() ? name : win.title;
            titles.append(label);
            winList.append(QVariantMap{
                {QStringLiteral("id"), win.id},
                {QStringLiteral("title"), label},
                {QStringLiteral("focused"), win.focused},
                {QStringLiteral("attention"), win.attention},
                {QStringLiteral("minimized"), win.minimized},
            });
        }
        const int count = notificationCountFor(key, entry);
        QVariantMap map{
            {QStringLiteral("id"), key},
            {QStringLiteral("appId"), key},
            {QStringLiteral("name"), name},
            {QStringLiteral("desktopIcon"), desktopIcon},
            {QStringLiteral("iconName"), lineIcon},
            {QStringLiteral("pinned"), pinned},
            {QStringLiteral("running"), !wins.isEmpty()},
            {QStringLiteral("windows"), static_cast<int>(wins.size())},
            {QStringLiteral("focused"), focused},
            {QStringLiteral("attention"), attention},
            {QStringLiteral("count"), count},
            {QStringLiteral("titles"), titles},
            {QStringLiteral("windowList"), winList},
        };
        if (!singleWindowId.isEmpty()) {
            map.insert(QStringLiteral("windowId"), singleWindowId);
        }
        return map;
    };

    QVariantList pinnedItems;
    QSet<QString> pinnedCanonical;
    QHash<QString, QVariantMap> aggregated;
    for (const QString& rawPin : m_pinnedIds) {
        const QString key = canonicalId(rawPin);
        if (key.isEmpty() || pinnedCanonical.contains(key)) {
            continue;
        }
        pinnedCanonical.insert(key);
        const QList<WindowRecord> wins = windowsByApp.value(key);
        const QVariantMap fullMap = makeAppMap(key, true, wins);
        aggregated.insert(key, fullMap);
        if (m_grouping == QLatin1StringView("window") && wins.size() > 1) {
            for (const WindowRecord& win : wins) {
                pinnedItems.append(makeAppMap(key, true, {win}, win.id));
            }
        } else {
            pinnedItems.append(fullMap);
        }
    }

    QVariantList runningItems;
    for (const QString& key : runningOrder) {
        if (pinnedCanonical.contains(key)) {
            continue;
        }
        const QList<WindowRecord> wins = windowsByApp.value(key);
        const QVariantMap fullMap = makeAppMap(key, false, wins);
        aggregated.insert(key, fullMap);
        if (m_grouping == QLatin1StringView("window")) {
            for (const WindowRecord& win : wins) {
                runningItems.append(makeAppMap(key, false, {win}, win.id));
            }
        } else {
            runningItems.append(fullMap);
        }
    }

    QVariantList next;
    next.reserve(pinnedItems.size() + runningItems.size() + 1);
    next.append(pinnedItems);
    if (m_includeSeparators && !pinnedItems.isEmpty() && !runningItems.isEmpty()) {
        next.append(QVariantMap{{QStringLiteral("separator"), true}});
    }
    next.append(runningItems);

    const bool activeChanged = (m_hasActiveWindow != anyActive);
    const bool listChanged = (m_items != next);
    m_hasActiveWindow = anyActive;
    m_aggregatedApps = std::move(aggregated);
    if (listChanged) {
        m_items = std::move(next);
    }
    if (activeChanged) {
        Q_EMIT hasActiveWindowChanged();
    }
    if (listChanged) {
        Q_EMIT itemsChanged();
    }
}

QVariantMap AppStripModel::appById(const QString& appId) const
{
    const QString key = canonicalId(appId);
    if (const auto it = m_aggregatedApps.constFind(key); it != m_aggregatedApps.constEnd()) {
        return it.value();
    }
    if (const auto it = m_aggregatedApps.constFind(appId); it != m_aggregatedApps.constEnd()) {
        return it.value();
    }
    const QString tail = lastSegment(appId);
    QVariantMap tailMatch;
    for (auto it = m_aggregatedApps.cbegin(); it != m_aggregatedApps.cend(); ++it) {
        if (it.key().compare(appId, Qt::CaseInsensitive) == 0) {
            return it.value();
        }
        if (tailMatch.isEmpty() && !tail.isEmpty() && lastSegment(it.key()).compare(tail, Qt::CaseInsensitive) == 0) {
            tailMatch = it.value();
        }
    }
    return tailMatch;
}

int AppStripModel::indexOfApp(const QString& appId) const
{
    const QString key = canonicalId(appId);
    const QString tail = lastSegment(appId);
    int tailMatch = -1;
    for (int i = 0; i < m_items.size(); ++i) {
        const QVariantMap map = m_items.at(i).toMap();
        if (map.value(QStringLiteral("separator")).toBool()) {
            continue;
        }
        const QString itemId = map.value(QStringLiteral("id")).toString();
        if (itemId == key || itemId == appId || itemId.compare(appId, Qt::CaseInsensitive) == 0) {
            return i;
        }
        if (tailMatch < 0 && !tail.isEmpty() && lastSegment(itemId).compare(tail, Qt::CaseInsensitive) == 0) {
            tailMatch = i;
        }
    }
    return tailMatch;
}

bool AppStripModel::isPinned(const QString& appId) const
{
    const QString key = canonicalId(appId);
    for (const QString& pin : m_pinnedIds) {
        if (pin == appId || canonicalId(pin) == key) {
            return true;
        }
    }
    return false;
}

void AppStripModel::pinApp(const QString& appId)
{
    const QString key = canonicalId(appId);
    if (key.isEmpty() || isPinned(key)) {
        return;
    }
    m_pinnedIds.append(key);
    rebuild();
    Q_EMIT pinnedIdsChanged();
}

void AppStripModel::unpinApp(const QString& appId)
{
    const QString key = canonicalId(appId);
    const qsizetype before = m_pinnedIds.size();
    m_pinnedIds.erase(std::remove_if(m_pinnedIds.begin(), m_pinnedIds.end(),
                                     [this, &appId, &key](const QString& pin) {
                                         return pin == appId || canonicalId(pin) == key;
                                     }),
                      m_pinnedIds.end());
    if (m_pinnedIds.size() != before) {
        rebuild();
        Q_EMIT pinnedIdsChanged();
    }
}

void AppStripModel::togglePinned(const QString& appId)
{
    if (isPinned(appId)) {
        unpinApp(appId);
    } else {
        pinApp(appId);
    }
}

bool AppStripModel::launchApp(const QString& appId)
{
    const DesktopEntry* entry = matchDesktopEntry(appId);
    if (!entry) {
        return false;
    }
    // Copies, because the host can set other entries or another callback in the
    // call.
    const DesktopEntry started = *entry;
    const LaunchCallback callback = m_launchCallback;
    return callback ? callback(started) : AppsProvider::launch(started);
}

QObject* AppStripModel::liveToplevelFor(const QString& windowId) const
{
    for (const WindowRecord& win : m_lastWindows) {
        if (win.id == windowId && win.toplevel) {
            return win.toplevel.data();
        }
    }
    return nullptr;
}

bool AppStripModel::focusApp(const QString& appId)
{
    const QString key = canonicalId(appId);
    const bool filterByWorkspace = (m_scope == QLatin1StringView("workspace")) && (m_activeWorkspace >= 0);
    QString fallbackId;
    for (const WindowRecord& win : m_lastWindows) {
        if (windowKey(win) != key) {
            continue;
        }
        if (filterByWorkspace && win.workspace >= 0 && win.workspace != m_activeWorkspace) {
            continue;
        }
        if (!win.minimized) {
            return focusWindow(win.id);
        }
        if (fallbackId.isEmpty()) {
            fallbackId = win.id;
        }
    }
    return !fallbackId.isEmpty() && focusWindow(fallbackId);
}

bool AppStripModel::focusWindow(const QString& windowId)
{
    if (QObject* obj = liveToplevelFor(windowId)) {
        return QMetaObject::invokeMethod(obj, "activate");
    }
    for (const WindowRecord& win : m_lastWindows) {
        if (win.id == windowId && win.native) {
            Q_EMIT nativeWindowActivateRequested(windowId);
            return true;
        }
    }
    return false;
}

bool AppStripModel::closeWindow(const QString& windowId)
{
    if (QObject* obj = liveToplevelFor(windowId)) {
        return QMetaObject::invokeMethod(obj, "close");
    }
    for (const WindowRecord& win : m_lastWindows) {
        if (win.id == windowId && win.native) {
            Q_EMIT nativeWindowCloseRequested(windowId);
            return true;
        }
    }
    return false;
}

bool AppStripModel::quitApp(const QString& appId)
{
    const QString key = canonicalId(appId);
    bool any = false;
    // Copy window ids first so closing a window cannot mutate the loop vector.
    QStringList ids;
    for (const WindowRecord& win : m_lastWindows) {
        if (windowKey(win) == key) {
            ids.append(win.id);
        }
    }
    for (const QString& winId : ids) {
        any = closeWindow(winId) || any;
    }
    return any;
}

} // namespace PhosphorShellLauncher
