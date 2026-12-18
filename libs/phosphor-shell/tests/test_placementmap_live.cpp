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
        published = bus.registerVirtualObject(ObjectPath, this) && bus.registerService(Name);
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
        } else {
            connection.send(
                message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
        }
        return true;
    }

    bool layoutsAvailable = true;
    int dp1Mode = 1;
    int dp2Mode = 1;
    int virtualDesktop = 1;
    QString snappingLayoutJson;
    QString stripModelJson;
    PhosphorProtocol::WindowStateList windowStates;
    QList<QPair<QString, int>> movedWindows;

private:
    QDBusConnection bus;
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
};

QTEST_MAIN(TestPlacementMapLive)
#include "test_placementmap_live.moc"
