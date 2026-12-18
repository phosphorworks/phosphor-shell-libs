// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppStripModel.h>
#include <PhosphorShellLauncher/DesktopEntry.h>

#include <QAbstractListModel>
#include <QSignalSpy>
#include <QTest>

using namespace PhosphorShellLauncher;

namespace {

class FakeToplevel final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString appId READ appId NOTIFY appIdChanged)
    Q_PROPERTY(bool activated READ activated NOTIFY stateChanged)
    Q_PROPERTY(bool minimized READ minimized NOTIFY stateChanged)
    Q_PROPERTY(bool urgent READ urgent NOTIFY stateChanged)
    Q_PROPERTY(bool closed READ closed NOTIFY closedChanged)
    Q_PROPERTY(int workspace READ workspace NOTIFY workspaceChanged)

public:
    FakeToplevel(QString appId, QString title, int workspace = -1, QObject* parent = nullptr)
        : QObject(parent)
        , m_appId(std::move(appId))
        , m_title(std::move(title))
        , m_workspace(workspace)
    {
    }

    [[nodiscard]] QString title() const
    {
        return m_title;
    }
    [[nodiscard]] QString appId() const
    {
        return m_appId;
    }
    [[nodiscard]] bool activated() const
    {
        return m_activated;
    }
    [[nodiscard]] bool minimized() const
    {
        return m_minimized;
    }
    [[nodiscard]] bool urgent() const
    {
        return m_urgent;
    }
    [[nodiscard]] bool closed() const
    {
        return m_closed;
    }
    [[nodiscard]] int workspace() const
    {
        return m_workspace;
    }

    void setActivated(bool v)
    {
        if (m_activated == v)
            return;
        m_activated = v;
        Q_EMIT stateChanged();
    }
    void setUrgent(bool v)
    {
        if (m_urgent == v)
            return;
        m_urgent = v;
        Q_EMIT stateChanged();
    }
    void setClosed(bool v)
    {
        if (m_closed == v)
            return;
        m_closed = v;
        Q_EMIT closedChanged();
    }

    Q_INVOKABLE void activate()
    {
        ++activateCalls;
    }
    Q_INVOKABLE void close()
    {
        ++closeCalls;
    }

    int activateCalls = 0;
    int closeCalls = 0;

Q_SIGNALS:
    void titleChanged();
    void appIdChanged();
    void stateChanged();
    void closedChanged();
    void workspaceChanged();

private:
    QString m_appId;
    QString m_title;
    bool m_activated = false;
    bool m_minimized = false;
    bool m_urgent = false;
    bool m_closed = false;
    int m_workspace = -1;
};

class FakeToplevelModel final : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role {
        ToplevelRole = Qt::UserRole + 1
    };

    explicit FakeToplevelModel(QObject* parent = nullptr)
        : QAbstractListModel(parent)
    {
    }

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_items.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
            return {};
        if (role == ToplevelRole)
            return QVariant::fromValue<QObject*>(m_items.at(index.row()));
        return {};
    }

    QHash<int, QByteArray> roleNames() const override
    {
        return {{ToplevelRole, "toplevel"}};
    }

    void add(FakeToplevel* item)
    {
        const int row = static_cast<int>(m_items.size());
        beginInsertRows({}, row, row);
        m_items.append(item);
        endInsertRows();
    }

private:
    QList<FakeToplevel*> m_items;
};

DesktopEntry makeEntry(const QString& id, const QString& name, const QString& icon, const QString& wmClass = {})
{
    DesktopEntry e;
    e.id = id;
    e.name = name;
    e.icon = icon;
    e.startupWMClass = wmClass;
    e.exec = QStringLiteral("/usr/bin/true");
    return e;
}

} // namespace

class TestAppStripModel final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void groupsRunningWindowsUnderPinnedAndUnpinnedApps()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.term"), QStringLiteral("Terminal"),
                      QStringLiteral("utilities-terminal"), QStringLiteral("TermClass")),
            makeEntry(QStringLiteral("org.example.files"), QStringLiteral("Files"),
                      QStringLiteral("system-file-manager")),
            makeEntry(QStringLiteral("org.example.editor"), QStringLiteral("Editor"),
                      QStringLiteral("accessories-text-editor")),
        });
        model.setPinnedIds({QStringLiteral("org.example.term"), QStringLiteral("org.example.files")});

        FakeToplevelModel toplevels;
        FakeToplevel t1(QStringLiteral("TermClass"), QStringLiteral("shell-1"), 0);
        FakeToplevel t2(QStringLiteral("org.example.term"), QStringLiteral("shell-2"), 0);
        FakeToplevel e1(QStringLiteral("editor"), QStringLiteral("notes.txt"), 1);
        t1.setActivated(true);
        e1.setUrgent(true);
        toplevels.add(&t1);
        toplevels.add(&t2);
        toplevels.add(&e1);
        model.setToplevelModel(&toplevels);

        const QVariantList items = model.items();
        // Pinned: term (2 windows, focused), files (unlaunched) + separator + unpinned: editor (1 window, urgent)
        QCOMPARE(items.size(), 4);

        const QVariantMap term = items.at(0).toMap();
        QCOMPARE(term.value(QStringLiteral("id")).toString(), QStringLiteral("org.example.term"));
        QCOMPARE(term.value(QStringLiteral("name")).toString(), QStringLiteral("Terminal"));
        QCOMPARE(term.value(QStringLiteral("desktopIcon")).toString(), QStringLiteral("utilities-terminal"));
        QCOMPARE(term.value(QStringLiteral("pinned")).toBool(), true);
        QCOMPARE(term.value(QStringLiteral("running")).toBool(), true);
        QCOMPARE(term.value(QStringLiteral("focused")).toBool(), true);
        QCOMPARE(term.value(QStringLiteral("windows")).toInt(), 2);
        QCOMPARE(term.value(QStringLiteral("titles")).toStringList(),
                 QStringList({QStringLiteral("shell-1"), QStringLiteral("shell-2")}));

        const QVariantMap files = items.at(1).toMap();
        QCOMPARE(files.value(QStringLiteral("id")).toString(), QStringLiteral("org.example.files"));
        QCOMPARE(files.value(QStringLiteral("pinned")).toBool(), true);
        QCOMPARE(files.value(QStringLiteral("running")).toBool(), false);
        QCOMPARE(files.value(QStringLiteral("windows")).toInt(), 0);

        QCOMPARE(items.at(2).toMap().value(QStringLiteral("separator")).toBool(), true);

        const QVariantMap editor = items.at(3).toMap();
        QCOMPARE(editor.value(QStringLiteral("id")).toString(), QStringLiteral("org.example.editor"));
        QCOMPARE(editor.value(QStringLiteral("pinned")).toBool(), false);
        QCOMPARE(editor.value(QStringLiteral("running")).toBool(), true);
        QCOMPARE(editor.value(QStringLiteral("attention")).toBool(), true);
        QVERIFY(model.hasActiveWindow());
    }

    void workspaceScopeFiltersUnpinnedAppsAndWindowCounts()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.term"), QStringLiteral("Terminal"),
                      QStringLiteral("utilities-terminal")),
            makeEntry(QStringLiteral("org.example.editor"), QStringLiteral("Editor"),
                      QStringLiteral("accessories-text-editor")),
        });
        model.setPinnedIds({QStringLiteral("org.example.term")});

        FakeToplevelModel toplevels;
        FakeToplevel t0(QStringLiteral("org.example.term"), QStringLiteral("ws-0"), 0);
        FakeToplevel e1(QStringLiteral("org.example.editor"), QStringLiteral("ws-1"), 1);
        toplevels.add(&t0);
        toplevels.add(&e1);
        model.setToplevelModel(&toplevels);

        model.setActiveWorkspace(0);
        model.setScope(QStringLiteral("workspace"));
        // Only pinned term runs on ws 0. Editor on ws 1 is filtered out.
        QCOMPARE(model.items().size(), 1);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("running")).toBool(), true);

        model.setActiveWorkspace(1);
        // Pinned term stays (running: false on ws 1), separator, editor (running on ws 1).
        QCOMPARE(model.items().size(), 3);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("running")).toBool(), false);
        QCOMPARE(model.items().at(2).toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("org.example.editor"));
    }

    void pinUnpinLaunchFocusCloseAndQuitActionsWork()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.editor"), QStringLiteral("Editor"),
                      QStringLiteral("accessories-text-editor")),
        });
        QString launchedId;
        model.setLaunchCallback([&launchedId](const DesktopEntry& entry) {
            launchedId = entry.id;
            return true;
        });

        FakeToplevelModel toplevels;
        FakeToplevel e1(QStringLiteral("org.example.editor"), QStringLiteral("doc-1"));
        FakeToplevel e2(QStringLiteral("org.example.editor"), QStringLiteral("doc-2"));
        toplevels.add(&e1);
        toplevels.add(&e2);
        model.setToplevelModel(&toplevels);

        QVERIFY(!model.isPinned(QStringLiteral("org.example.editor")));
        model.togglePinned(QStringLiteral("org.example.editor"));
        QVERIFY(model.isPinned(QStringLiteral("org.example.editor")));
        QCOMPARE(model.pinnedIds(), QStringList({QStringLiteral("org.example.editor")}));

        QVERIFY(model.launchApp(QStringLiteral("org.example.editor")));
        QCOMPARE(launchedId, QStringLiteral("org.example.editor"));

        QVERIFY(model.focusApp(QStringLiteral("org.example.editor")));
        QCOMPARE(e1.activateCalls, 1);

        const QVariantList winList =
            model.appById(QStringLiteral("org.example.editor")).value(QStringLiteral("windowList")).toList();
        QCOMPARE(winList.size(), 2);
        QVERIFY(model.focusWindow(winList.at(1).toMap().value(QStringLiteral("id")).toString()));
        QCOMPARE(e2.activateCalls, 1);

        QVERIFY(model.quitApp(QStringLiteral("org.example.editor")));
        QCOMPARE(e1.closeCalls, 1);
        QCOMPARE(e2.closeCalls, 1);

        model.togglePinned(QStringLiteral("org.example.editor"));
        QVERIFY(!model.isPinned(QStringLiteral("org.example.editor")));
    }

    void windowGroupingModeAndNotificationCounts()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.chat"), QStringLiteral("Chat"), QStringLiteral("mail-message")),
        });
        model.setNotificationCounts({{QStringLiteral("org.example.chat"), 3}});

        FakeToplevelModel toplevels;
        FakeToplevel c1(QStringLiteral("org.example.chat"), QStringLiteral("room-a"));
        FakeToplevel c2(QStringLiteral("org.example.chat"), QStringLiteral("room-b"));
        toplevels.add(&c1);
        toplevels.add(&c2);
        model.setToplevelModel(&toplevels);

        QCOMPARE(model.items().size(), 1);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("count")).toInt(), 3);

        model.setGrouping(QStringLiteral("window"));
        QCOMPARE(model.items().size(), 2);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("windows")).toInt(), 1);
        QCOMPARE(model.items().at(1).toMap().value(QStringLiteral("windows")).toInt(), 1);

        // appById() returns the full aggregated app entry even in window grouping mode.
        const QVariantMap aggregated = model.appById(QStringLiteral("org.example.chat"));
        QCOMPARE(aggregated.value(QStringLiteral("windows")).toInt(), 2);
        QCOMPARE(aggregated.value(QStringLiteral("windowList")).toList().size(), 2);
    }

    void nativeWindowsWorkspaceScopeAndSignals()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.term"), QStringLiteral("Terminal"),
                      QStringLiteral("utilities-terminal")),
        });
        model.setNativeWindows({
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("n1")},
                        {QStringLiteral("appId"), QStringLiteral("org.example.term")},
                        {QStringLiteral("title"), QStringLiteral("ws0-term")},
                        {QStringLiteral("workspace"), 0},
                        {QStringLiteral("focused"), false}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("n2")},
                        {QStringLiteral("appId"), QStringLiteral("org.example.term")},
                        {QStringLiteral("title"), QStringLiteral("ws1-term")},
                        {QStringLiteral("workspace"), 1},
                        {QStringLiteral("focused"), true}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("n3")},
                        {QStringLiteral("appId"), QString()},
                        {QStringLiteral("title"), QStringLiteral("Untagged")},
                        {QStringLiteral("workspace"), 1},
                        {QStringLiteral("focused"), false}},
        });

        QCOMPARE(model.items().size(), 2);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("windows")).toInt(), 2);
        QCOMPARE(model.items().at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("window:n3"));

        QSignalSpy activateSpy(&model, &AppStripModel::nativeWindowActivateRequested);
        QSignalSpy closeSpy(&model, &AppStripModel::nativeWindowCloseRequested);

        // Workspace-scoped focusApp() targets the active workspace window.
        model.setActiveWorkspace(1);
        model.setScope(QStringLiteral("workspace"));
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("windows")).toInt(), 1);
        QVERIFY(model.focusApp(QStringLiteral("org.example.term")));
        QCOMPARE(activateSpy.count(), 1);
        QCOMPARE(activateSpy.at(0).at(0).toString(), QStringLiteral("n2"));

        // Empty-appId windows work via their synthetic window:<id> key.
        QVERIFY(model.focusApp(QStringLiteral("window:n3")));
        QCOMPARE(activateSpy.count(), 2);
        QCOMPARE(activateSpy.at(1).at(0).toString(), QStringLiteral("n3"));

        QVERIFY(model.quitApp(QStringLiteral("window:n3")));
        QCOMPARE(closeSpy.count(), 1);
        QCOMPARE(closeSpy.at(0).at(0).toString(), QStringLiteral("n3"));
    }

    void notificationCountsNormalizeMixedCaseAndFoldDuplicates()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.chat"), QStringLiteral("Chat"), QStringLiteral("mail-message")),
        });
        model.setPinnedIds({QStringLiteral("org.example.chat")});
        model.setNotificationCounts({
            {QStringLiteral("Org.Example.Chat"), 2},
            {QStringLiteral(" org.example.chat "), 3},
            {QStringLiteral("ignored-zero"), 0},
            {QStringLiteral("   "), 9},
        });

        QCOMPARE(model.items().size(), 1);
        QCOMPARE(model.items().at(0).toMap().value(QStringLiteral("count")).toInt(), 5);
    }

    void setterSignalsObserveUpdatedItems()
    {
        AppStripModel model;
        model.setDesktopEntries({
            makeEntry(QStringLiteral("org.example.term"), QStringLiteral("Terminal"),
                      QStringLiteral("utilities-terminal")),
        });
        int itemsCountDuringSignal = -1;
        connect(&model, &AppStripModel::pinnedIdsChanged, &model, [&model, &itemsCountDuringSignal] {
            itemsCountDuringSignal = static_cast<int>(model.items().size());
        });
        model.pinApp(QStringLiteral("org.example.term"));
        QCOMPARE(itemsCountDuringSignal, 1);
    }
};

QTEST_GUILESS_MAIN(TestAppStripModel)
#include "test_appstripmodel.moc"
