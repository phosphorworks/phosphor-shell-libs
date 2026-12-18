// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorShellLauncher/DesktopEntry.h>
#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

QT_BEGIN_NAMESPACE
class QAbstractItemModel;
QT_END_NAMESPACE

namespace PhosphorShellLauncher {

class AppsProvider;

// Combines pinned desktop applications and live toplevel windows into one
// QML-ready model for bar app strips and standalone docks.
//
// Reads live toplevels through the same QAbstractItemModel "toplevel" role
// contract as WindowsProvider so the library stays decoupled from Wayland
// handles and tests run headless over fake models.
class PHOSPHORSHELLLAUNCHER_EXPORT AppStripModel : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QStringList pinnedIds READ pinnedIds WRITE setPinnedIds NOTIFY pinnedIdsChanged)
    Q_PROPERTY(QString scope READ scope WRITE setScope NOTIFY scopeChanged)
    Q_PROPERTY(QString grouping READ grouping WRITE setGrouping NOTIFY groupingChanged)
    Q_PROPERTY(int activeWorkspace READ activeWorkspace WRITE setActiveWorkspace NOTIFY activeWorkspaceChanged)
    Q_PROPERTY(bool includeSeparators READ includeSeparators WRITE setIncludeSeparators NOTIFY includeSeparatorsChanged)
    Q_PROPERTY(bool hasActiveWindow READ hasActiveWindow NOTIFY hasActiveWindowChanged)

public:
    using LaunchCallback = std::function<bool(const DesktopEntry&)>;

    explicit AppStripModel(QObject* parent = nullptr);
    ~AppStripModel() override;

    void setAppsProvider(AppsProvider* provider);
    void setDesktopEntries(QList<DesktopEntry> entries);
    void setToplevelModel(QAbstractItemModel* model);
    void setNativeWindows(const QVariantList& windows);
    void setNotificationCounts(const QHash<QString, int>& counts);
    void setLaunchCallback(LaunchCallback callback);

    [[nodiscard]] QVariantList items() const;
    [[nodiscard]] QStringList pinnedIds() const;
    void setPinnedIds(const QStringList& ids);

    [[nodiscard]] QString scope() const;
    void setScope(const QString& scope);

    [[nodiscard]] QString grouping() const;
    void setGrouping(const QString& grouping);

    [[nodiscard]] int activeWorkspace() const;
    void setActiveWorkspace(int workspace);

    [[nodiscard]] bool includeSeparators() const;
    void setIncludeSeparators(bool include);

    [[nodiscard]] bool hasActiveWindow() const;

    Q_INVOKABLE [[nodiscard]] QVariantMap appById(const QString& appId) const;
    Q_INVOKABLE [[nodiscard]] int indexOfApp(const QString& appId) const;
    Q_INVOKABLE [[nodiscard]] bool isPinned(const QString& appId) const;
    Q_INVOKABLE void pinApp(const QString& appId);
    Q_INVOKABLE void unpinApp(const QString& appId);
    Q_INVOKABLE void togglePinned(const QString& appId);
    Q_INVOKABLE bool launchApp(const QString& appId);
    Q_INVOKABLE bool focusApp(const QString& appId);
    Q_INVOKABLE bool focusWindow(const QString& windowId);
    Q_INVOKABLE bool closeWindow(const QString& windowId);
    Q_INVOKABLE bool quitApp(const QString& appId);

Q_SIGNALS:
    void itemsChanged();
    void pinnedIdsChanged();
    void scopeChanged();
    void groupingChanged();
    void activeWorkspaceChanged();
    void includeSeparatorsChanged();
    void hasActiveWindowChanged();
    void nativeWindowActivateRequested(const QString& windowId);
    void nativeWindowCloseRequested(const QString& windowId);

private Q_SLOTS:
    void onToplevelModelChanged();
    void onAppsChanged();

private:
    struct WindowRecord
    {
        QString id;
        QString appId;
        QString title;
        bool focused = false;
        bool attention = false;
        bool minimized = false;
        int workspace = -1;
        bool native = false;
        QPointer<QObject> toplevel;
    };

    void watchToplevels();
    void rebuild();
    [[nodiscard]] QList<WindowRecord> collectWindows() const;
    [[nodiscard]] const DesktopEntry* matchDesktopEntry(const QString& appId) const;
    [[nodiscard]] QString canonicalId(const QString& appId) const;
    [[nodiscard]] QString windowKey(const WindowRecord& win) const;
    [[nodiscard]] int notificationCountFor(const QString& appId, const DesktopEntry* entry) const;
    [[nodiscard]] QObject* liveToplevelFor(const QString& windowId) const;

    QPointer<AppsProvider> m_appsProvider;
    QList<DesktopEntry> m_entries;
    QPointer<QAbstractItemModel> m_toplevelModel;
    int m_toplevelRole = -1;
    QSet<QObject*> m_watchedToplevels;
    QVariantList m_nativeWindows;
    QHash<QString, int> m_notificationCounts;
    LaunchCallback m_launchCallback;

    QStringList m_pinnedIds;
    QString m_scope = QStringLiteral("all");
    QString m_grouping = QStringLiteral("app");
    int m_activeWorkspace = -1;
    bool m_includeSeparators = true;
    bool m_hasActiveWindow = false;
    QVariantList m_items;
    QHash<QString, QVariantMap> m_aggregatedApps;
    QList<WindowRecord> m_lastWindows;
};

} // namespace PhosphorShellLauncher
