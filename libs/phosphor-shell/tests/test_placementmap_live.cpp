// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorProtocol/WindowTypes.h>
#include <PhosphorShell/PlacementMap.h>
#include <PhosphorShell/Workspaces.h>

#include "workspacebackend_p.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSignalSpy>
#include <QTest>

using namespace PhosphorProtocol::Service;
using namespace PhosphorShell;

namespace {
class FakeWorkspaceBackend : public WorkspaceBackend
{
public:
    bool isSupported() const override
    {
        return true;
    }
    QList<WorkspaceEntry> workspaces() const override
    {
        return entries;
    }
    void activate(const QString&) override
    {
    }

    QList<WorkspaceEntry> entries;
};
} // namespace

class PlacementService : public QDBusVirtualObject
{
public:
    PlacementService()
        : bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("placement-map-fixture")))
    {
    }
    ~PlacementService() override
    {
        withdraw();
        bus.unregisterObject(ObjectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("placement-map-fixture"));
    }
    bool publish()
    {
        if (!objectRegistered) {
            objectRegistered = bus.registerVirtualObject(ObjectPath, this);
        }
        published = objectRegistered && bus.registerService(Name);
        return published;
    }
    void withdraw()
    {
        if (published)
            bus.unregisterService(Name);
        published = false;
    }
    bool settingsChanged()
    {
        return bus.send(QDBusMessage::createSignal(ObjectPath, Interface::Settings, QStringLiteral("settingsChanged")));
    }
    bool emitWindowMetadataChanged(const QString& windowId, const QString& appId, const QString& title)
    {
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::WindowTracking, QStringLiteral("windowMetadataChanged"));
        sig.setArguments({windowId, appId, title});
        return bus.send(sig);
    }
    void flushDeferredMetadataReplies()
    {
        const QList<QDBusMessage> pending = std::exchange(deferredMetadataCalls, {});
        for (const QDBusMessage& msg : pending) {
            const QString id = msg.arguments().value(0).toString();
            const auto it = metadataReplies.constFind(id);
            if (it != metadataReplies.cend()) {
                bus.send(msg.createReply(*it));
            } else {
                bus.send(msg.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
        }
    }
    QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.interface() == Interface::Screen && message.member() == QLatin1String("getScreenId")) {
            connection.send(message.createReply(QVariantList{message.arguments().value(0).toString()}));
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getScreenStates")) {
            QJsonArray states;
            states.append(QJsonObject{{QStringLiteral("screenId"), QStringLiteral("DP-1")},
                                      {QStringLiteral("mode"), dp1Mode},
                                      {QStringLiteral("virtualDesktop"), virtualDesktop},
                                      {QStringLiteral("layoutsAvailable"), layoutsAvailable}});
            states.append(QJsonObject{{QStringLiteral("screenId"), QStringLiteral("DP-2")},
                                      {QStringLiteral("mode"), dp2Mode},
                                      {QStringLiteral("virtualDesktop"), virtualDesktop},
                                      {QStringLiteral("layoutsAvailable"), layoutsAvailable}});
            connection.send(message.createReply(
                QVariantList{QString::fromUtf8(QJsonDocument(states).toJson(QJsonDocument::Compact))}));
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getLayoutForScreen")) {
            connection.send(message.createReply(QVariantList{QStringLiteral("layout-1")}));
        } else if (message.interface() == Interface::LayoutRegistry && message.member() == QLatin1String("getLayout")) {
            connection.send(message.createReply(QVariantList{snappingLayoutJson}));
        } else if (message.interface() == Interface::Scrolling && message.member() == QLatin1String("stripModelJson")) {
            connection.send(message.createReply(QVariantList{stripModelJson}));
        } else if (message.interface() == Interface::WindowTracking
                   && message.member() == QLatin1String("getAllWindowStates")) {
            connection.send(message.createReply(QVariantList{QVariant::fromValue(windowStates)}));
        } else if (message.interface() == Interface::WindowTracking
                   && message.member() == QLatin1String("moveWindowToDesktop")) {
            movedWindows.append({message.arguments().value(0).toString(), message.arguments().value(1).toInt()});
            connection.send(message.createReply());
        } else if (message.interface() == Interface::WindowDrag
                   && message.member() == QLatin1String("registerDropProxy")) {
            if (failNextDropProxy) {
                failNextDropProxy = false;
                ++failedDropProxyAttempts;
                connection.send(message.createErrorReply(QDBusError::Failed, QStringLiteral("Transient failure")));
                return true;
            }
            registeredDropProxies.append(
                {message.arguments().value(0).toString(), message.arguments().value(1).toString()});
            connection.send(message.createReply());
        } else if (message.interface() == Interface::WindowDrag
                   && message.member() == QLatin1String("unregisterDropProxy")) {
            unregisteredDropProxies.append(message.arguments().value(0).toString());
            connection.send(message.createReply());
        } else if (message.interface() == Interface::Scrolling
                   && message.member() == QLatin1String("moveWindowToColumnAsTab")) {
            ++tabCallAttempts;
            if (!supportMoveWindowToColumnAsTab) {
                connection.send(message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Unsupported")));
            } else {
                tabbedWindows.append({message.arguments().value(0).toString(), message.arguments().value(1).toString(),
                                      message.arguments().value(2).toInt()});
                connection.send(message.createReply(QVariantList{true}));
            }
        } else if (message.interface() == Interface::WindowTracking
                   && message.member() == QLatin1String("getWindowMetadata")) {
            const QString id = message.arguments().value(0).toString();
            if (deferMetadataReplies) {
                deferredMetadataCalls.append(message);
                return true;
            }
            const auto it = metadataReplies.constFind(id);
            if (it != metadataReplies.cend()) {
                connection.send(message.createReply(*it));
            } else {
                connection.send(
                    message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getModeForScreenDesktop")) {
            connection.send(message.createReply(QVariantList{dp1Mode}));
        } else {
            connection.send(
                message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
        }
        return true;
    }

    struct TabCall
    {
        QString screenId;
        QString windowId;
        int targetColumn = -1;
    };

    bool layoutsAvailable = true;
    bool supportMoveWindowToColumnAsTab = true;
    bool failNextDropProxy = false;
    bool deferMetadataReplies = false;
    int dp1Mode = 1;
    int dp2Mode = 1;
    int virtualDesktop = 1;
    int tabCallAttempts = 0;
    int failedDropProxyAttempts = 0;
    QString snappingLayoutJson;
    QString stripModelJson;
    PhosphorProtocol::WindowStateList windowStates;
    QList<QPair<QString, int>> movedWindows;
    QList<QPair<QString, QString>> registeredDropProxies;
    QStringList unregisteredDropProxies;
    QList<TabCall> tabbedWindows;
    QHash<QString, QVariantList> metadataReplies;
    QList<QDBusMessage> deferredMetadataCalls;

private:
    QDBusConnection bus;
    bool objectRegistered = false;
    bool published = false;
};

class TestPlacementMapLive : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void settingsRefreshCapabilitiesOnEveryOutputAndOwnerLossClearsThem()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        QVERIFY(service.publish());
        PlacementMap map;
        auto* first = map.forScreen(QStringLiteral("DP-1"));
        auto* second = map.forScreen(QStringLiteral("DP-2"));
        QTRY_VERIFY(first->layoutsAvailable());
        QTRY_VERIFY(second->layoutsAvailable());
        QSignalSpy firstChanges(first, &PlacementMapScreen::layoutsAvailableChanged);
        QSignalSpy secondChanges(second, &PlacementMapScreen::layoutsAvailableChanged);

        service.layoutsAvailable = false;
        QVERIFY(service.settingsChanged());
        QTRY_VERIFY(!first->layoutsAvailable());
        QTRY_VERIFY(!second->layoutsAvailable());
        QCOMPARE(firstChanges.count(), 1);
        QCOMPARE(secondChanges.count(), 1);
        QCOMPARE(first->mode(), 1);
        QCOMPARE(second->mode(), 1);

        service.layoutsAvailable = true;
        QVERIFY(service.settingsChanged());
        QTRY_VERIFY(first->layoutsAvailable());
        QTRY_VERIFY(second->layoutsAvailable());
        QCOMPARE(firstChanges.count(), 2);
        QCOMPARE(secondChanges.count(), 2);

        service.withdraw();
        QTRY_VERIFY(!map.isAvailable());
        QVERIFY(!first->layoutsAvailable());
        QVERIFY(!second->layoutsAvailable());
        QCOMPARE(firstChanges.count(), 3);
        QCOMPARE(secondChanges.count(), 3);
    }

    void moveToDesktopResolvesCellsAndOffscreenWindowsAndGuardsInvalidTargets()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = 0;
        service.dp2Mode = 2;
        service.virtualDesktop = 1;
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":200,"stripExtentPx":600,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"w-vis-0","crossPx":500,"minimized":false}]},
                {"index":1,"stripPosPx":100,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"w-vis-1","crossPx":500,"minimized":false}]},
                {"index":2,"stripPosPx":400,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"w-offscreen","crossPx":500,"minimized":false}]}
            ]
        })");
        PhosphorProtocol::WindowStateEntry bottomOccupant;
        bottomOccupant.windowId = QStringLiteral("win-older");
        bottomOccupant.zoneId = QStringLiteral("zone-1");
        bottomOccupant.screenId = QStringLiteral("DP-1");
        PhosphorProtocol::WindowStateEntry topOccupant;
        topOccupant.windowId = QStringLiteral("win-topmost");
        topOccupant.zoneId = QStringLiteral("zone-1");
        topOccupant.screenId = QStringLiteral("DP-1");
        service.windowStates = {bottomOccupant, topOccupant};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QStringLiteral("Three"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);

        auto* snapScreen = map.forScreen(QStringLiteral("DP-1"));
        auto* scrollScreen = map.forScreen(QStringLiteral("DP-2"));
        QCOMPARE(snapScreen->desktopCount(), 3);
        QCOMPARE(snapScreen->currentDesktop(), 0);
        QTRY_COMPARE(snapScreen->cells().size(), 2);
        QTRY_COMPARE(snapScreen->cells().first().toMap().value(QStringLiteral("windowId")).toString(),
                     QStringLiteral("win-topmost"));
        QTRY_COMPARE(scrollScreen->cells().size(), 2);
        QTRY_COMPARE(scrollScreen->windows().size(), 3);

        // Occupied snapping zone resolves zone id to topmost occupant window id, 1-based on wire.
        snapScreen->moveToDesktop(QStringLiteral("zone-1"), 1);
        QTRY_COMPARE(service.movedWindows.size(), 1);
        QCOMPARE(service.movedWindows.constLast().first, QStringLiteral("win-topmost"));
        QCOMPARE(service.movedWindows.constLast().second, 2);

        // Offscreen scrolling window not in cells() still resolves through navigation windows.
        scrollScreen->moveToDesktop(QStringLiteral("w-offscreen"), 2);
        QTRY_COMPARE(service.movedWindows.size(), 2);
        QCOMPARE(service.movedWindows.constLast().first, QStringLiteral("w-offscreen"));
        QCOMPARE(service.movedWindows.constLast().second, 3);

        // Empty zone, empty/unknown ids, out-of-range desktop indices, and same-desktop moves do nothing.
        snapScreen->moveToDesktop(QStringLiteral("zone-2"), 1);
        snapScreen->moveToDesktop(QString(), 1);
        snapScreen->moveToDesktop(QStringLiteral("missing"), 1);
        snapScreen->moveToDesktop(QStringLiteral("zone-1"), -1);
        snapScreen->moveToDesktop(QStringLiteral("zone-1"), 3);
        snapScreen->moveToDesktop(QStringLiteral("zone-1"), 0);
        scrollScreen->moveNavigationWindowToDesktop(QStringLiteral("w-offscreen"), 0);
        scrollScreen->moveNavigationWindowToDesktop(QStringLiteral("w-offscreen"), -1);
        scrollScreen->moveNavigationWindowToDesktop(QStringLiteral("w-offscreen"), 3);
        QTest::qWait(50);
        QCOMPARE(service.movedWindows.size(), 2);
    }

    void dropProxyRegistersAcrossSnappingTilingAndScrolling()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);

        auto* live = map.forScreen(QStringLiteral("DP-1"));
        auto* pinned = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Snapping));
        QTRY_COMPARE(pinned->mode(), int(PlacementMapScreen::Snapping));

        const QRect miniRect(10, 4, 80, 32);
        const QVariantList snapCells = {
            QVariantMap{{QStringLiteral("id"), QStringLiteral("zone-1")},
                        {QStringLiteral("x"), 10},
                        {QStringLiteral("y"), 4},
                        {QStringLiteral("w"), 40},
                        {QStringLiteral("h"), 32}},
        };

        // Pinned screens never register a drop proxy.
        pinned->registerDropProxy(miniRect, snapCells);
        QTest::qWait(40);
        QVERIFY(service.registeredDropProxies.isEmpty());

        // Snapping mode registers and change-gates duplicate payloads.
        live->registerDropProxy(miniRect, snapCells);
        QTRY_COMPARE(service.registeredDropProxies.size(), 1);
        QCOMPARE(service.registeredDropProxies.constLast().first, QStringLiteral("DP-1"));
        live->registerDropProxy(miniRect, snapCells);
        QTest::qWait(40);
        QCOMPARE(service.registeredDropProxies.size(), 1);

        // Switching to Tiling keeps drop proxy support active without withdrawing.
        service.dp1Mode = PlacementMapScreen::Tiling;
        QVERIFY(service.settingsChanged());
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QVERIFY(service.unregisteredDropProxies.isEmpty());

        const QVariantList tileCells = {
            QVariantMap{{QStringLiteral("id"), QStringLiteral("tile-1")},
                        {QStringLiteral("x"), 10},
                        {QStringLiteral("y"), 4},
                        {QStringLiteral("w"), 40},
                        {QStringLiteral("h"), 32}},
        };
        live->registerDropProxy(miniRect, tileCells);
        QTRY_COMPARE(service.registeredDropProxies.size(), 2);
        QVERIFY(service.registeredDropProxies.constLast().second.contains(QStringLiteral("tile-1")));

        // Switching to Scrolling keeps drop proxy support active and registers column cells.
        service.dp1Mode = PlacementMapScreen::Scrolling;
        QVERIFY(service.settingsChanged());
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Scrolling));
        QVERIFY(service.unregisteredDropProxies.isEmpty());

        const QVariantList scrollCells = {
            QVariantMap{{QStringLiteral("id"), QStringLiteral("col-win-1")},
                        {QStringLiteral("x"), 10},
                        {QStringLiteral("y"), 4},
                        {QStringLiteral("w"), 40},
                        {QStringLiteral("h"), 32}},
        };
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_COMPARE(service.registeredDropProxies.size(), 3);
        QVERIFY(service.registeredDropProxies.constLast().second.contains(QStringLiteral("col-win-1")));

        // An empty rect withdraws the active registration.
        live->registerDropProxy(QRect(), {});
        QTRY_COMPARE(service.unregisteredDropProxies.size(), 1);
        QCOMPARE(service.unregisteredDropProxies.constLast(), QStringLiteral("DP-1"));

        // A transient D-Bus error clears the dedupe cache so the same payload retries.
        service.failNextDropProxy = true;
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_COMPARE(service.failedDropProxyAttempts, 1);
        QCOMPARE(service.registeredDropProxies.size(), 3);
        QTest::qWait(30);
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_COMPARE(service.registeredDropProxies.size(), 4);

        // Leaving placement modes withdraws automatically.
        service.dp1Mode = PlacementMapScreen::None;
        QVERIFY(service.settingsChanged());
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::None));
        QTRY_COMPARE(service.unregisteredDropProxies.size(), 2);
    }

    void tabCellCallsScrollingMoveWindowToColumnAsTabAndGuards()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.dp2Mode = PlacementMapScreen::Scrolling;
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":200,"stripExtentPx":600,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":100,"display":1,"activeTile":0,"maximized":false,
                 "tiles":[
                     {"windowId":"w-vis-0a","crossPx":500,"minimized":false},
                     {"windowId":"w-vis-0b","crossPx":500,"minimized":false}
                 ]},
                {"index":1,"stripPosPx":100,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"w-vis-1","crossPx":500,"minimized":false}]},
                {"index":2,"stripPosPx":400,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"w-offscreen","crossPx":500,"minimized":false}]}
            ]
        })");
        QVERIFY(service.publish());

        PlacementMap map;
        auto* snapScreen = map.forScreen(QStringLiteral("DP-1"));
        auto* scrollScreen = map.forScreen(QStringLiteral("DP-2"));
        QTRY_COMPARE(snapScreen->cells().size(), 2);
        QTRY_COMPARE(scrollScreen->cells().size(), 2);
        QTRY_COMPARE(scrollScreen->windows().size(), 4);

        // Visible scrolling cell onto another column dispatches moveWindowToColumnAsTab.
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-1"));
        QTRY_COMPARE(service.tabbedWindows.size(), 1);
        QCOMPARE(service.tabbedWindows.constLast().screenId, QStringLiteral("DP-2"));
        QCOMPARE(service.tabbedWindows.constLast().windowId, QStringLiteral("w-vis-0a"));
        QCOMPARE(service.tabbedWindows.constLast().targetColumn, 1);

        // Offscreen scrolling window resolves through navigation windows.
        scrollScreen->tabCell(QStringLiteral("w-offscreen"), QStringLiteral("w-vis-0a"));
        QTRY_COMPARE(service.tabbedWindows.size(), 2);
        QCOMPARE(service.tabbedWindows.constLast().windowId, QStringLiteral("w-offscreen"));
        QCOMPARE(service.tabbedWindows.constLast().targetColumn, 0);

        // Guards: non-scrolling screen, same cell, same column, empty or unknown ids do nothing.
        snapScreen->tabCell(QStringLiteral("zone-1"), QStringLiteral("zone-2"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0a"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0b"));
        scrollScreen->tabCell(QString(), QStringLiteral("w-vis-1"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QString());
        scrollScreen->tabCell(QStringLiteral("missing"), QStringLiteral("w-vis-1"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("missing"));
        QTest::qWait(50);
        QCOMPARE(service.tabbedWindows.size(), 2);

        // UnknownMethod latches capability off until service restart.
        service.supportMoveWindowToColumnAsTab = false;
        const int beforeLatch = service.tabCallAttempts;
        scrollScreen->tabCell(QStringLiteral("w-vis-1"), QStringLiteral("w-vis-0a"));
        QTRY_COMPARE(service.tabCallAttempts, beforeLatch + 1);
        QTest::qWait(40);
        scrollScreen->tabCell(QStringLiteral("w-vis-1"), QStringLiteral("w-vis-0a"));
        QTest::qWait(40);
        QCOMPARE(service.tabCallAttempts, beforeLatch + 1);
    }

    void windowIconNameOverridesMergeWithDaemonMetadataAndSurviveTitleUpdates()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        service.dp1Mode = 2;
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":400,"stripExtentPx":400,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":400,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"org.example.editor|view-1","crossPx":400,"minimized":false}]}
            ]
        })");
        service.metadataReplies.insert(QStringLiteral("org.example.editor|view-1"),
                                       {QStringLiteral("org.example.editor"), QStringLiteral("Initial Title")});
        QVERIFY(service.publish());

        PlacementMap map;
        map.setWindowIconName(QStringLiteral("org.example.editor|view-1"), QStringLiteral("accessories-text-editor"));
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Initial Title"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("appId")).toString(),
                 QStringLiteral("org.example.editor"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                 QStringLiteral("accessories-text-editor"));

        // A D-Bus title change updates title while preserving shell-supplied iconName.
        QVERIFY(service.emitWindowMetadataChanged(QStringLiteral("org.example.editor|view-1"),
                                                  QStringLiteral("org.example.editor"),
                                                  QStringLiteral("Updated Title")));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Updated Title"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                 QStringLiteral("accessories-text-editor"));
    }

    void threeArgSetWindowMetadataPreservesDaemonIconAndEmptyClearsOverride()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        service.dp1Mode = 2;
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":400,"stripExtentPx":400,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":400,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"org.example.editor|view-2","crossPx":400,"minimized":false}]}
            ]
        })");
        service.metadataReplies.insert(
            QStringLiteral("org.example.editor|view-2"),
            {QStringLiteral("org.example.editor"), QStringLiteral("Daemon Title"), QStringLiteral("daemon-icon")});
        QVERIFY(service.publish());

        PlacementMap map;
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                     QStringLiteral("daemon-icon"));

        // 3-arg setWindowMetadata() omits iconName and must preserve daemon-provided iconName.
        map.setWindowMetadata(QStringLiteral("org.example.editor|view-2"), QStringLiteral("org.example.editor"),
                              QStringLiteral("Shell Title"));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Shell Title"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                 QStringLiteral("daemon-icon"));

        // Explicit icon override then empty string clears override back to daemon icon.
        map.setWindowIconName(QStringLiteral("org.example.editor|view-2"), QStringLiteral("override-icon"));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                     QStringLiteral("override-icon"));
        map.setWindowIconName(QStringLiteral("org.example.editor|view-2"), QString());
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                     QStringLiteral("daemon-icon"));
    }

    void lateGetWindowMetadataReplyIgnoredAfterSignalOrServiceLoss()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        service.dp1Mode = 2;
        service.deferMetadataReplies = true;
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":400,"stripExtentPx":400,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":400,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"org.example.editor|view-3","crossPx":400,"minimized":false}]}
            ]
        })");
        service.metadataReplies.insert(QStringLiteral("org.example.editor|view-3"),
                                       {QStringLiteral("org.example.editor"), QStringLiteral("Stale Reply")});
        QVERIFY(service.publish());

        PlacementMap map;
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);
        QTRY_COMPARE(service.deferredMetadataCalls.size(), 1);

        // Live signal supersedes the in-flight getWindowMetadata request.
        QVERIFY(service.emitWindowMetadataChanged(QStringLiteral("org.example.editor|view-3"),
                                                  QStringLiteral("org.example.editor"),
                                                  QStringLiteral("Fresh Signal")));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Fresh Signal"));

        // Flushing the late reply must not overwrite the newer signal title.
        service.flushDeferredMetadataReplies();
        QTest::qWait(40);
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Fresh Signal"));

        // Re-seed with a deferred reply, then drop the service before the reply arrives.
        service.withdraw();
        QTRY_VERIFY(!map.isAvailable());
        service.metadataReplies.insert(QStringLiteral("org.example.editor|view-3"),
                                       {QStringLiteral("org.example.editor"), QStringLiteral("Zombie")});
        QVERIFY(service.publish());
        QTRY_VERIFY(map.isAvailable());
        QTRY_COMPARE(service.deferredMetadataCalls.size(), 1);
        service.withdraw();
        QTRY_VERIFY(!map.isAvailable());
        service.flushDeferredMetadataReplies();
        QTest::qWait(40);
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("org.example.editor|view-3")));
    }
};

QTEST_MAIN(TestPlacementMapLive)
#include "test_placementmap_live.moc"
