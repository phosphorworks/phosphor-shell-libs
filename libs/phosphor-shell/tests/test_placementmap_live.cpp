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
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSignalSpy>
#include <QTest>

#include <array>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>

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
    bool emitWindowStateChanged(const PhosphorProtocol::WindowStateEntry& entry)
    {
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::WindowTracking, QStringLiteral("windowStateChanged"));
        sig.setArguments({entry.windowId, QVariant::fromValue(entry)});
        return bus.send(sig);
    }
    bool emitFocusWindowRequested(const QString& windowId)
    {
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::Tiling, QStringLiteral("focusWindowRequested"));
        sig.setArguments({windowId});
        return bus.send(sig);
    }
    bool emitFocusedWindowChanged(const QString& screenId, const QString& windowId)
    {
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::Tiling, QStringLiteral("focusedWindowChanged"));
        sig.setArguments({screenId, windowId});
        return bus.send(sig);
    }
    bool emitScreenStatesChanged()
    {
        return bus.send(
            QDBusMessage::createSignal(ObjectPath, Interface::LayoutRegistry, QStringLiteral("screenStatesChanged")));
    }
    bool switchActivity(const QString& id)
    {
        activity = id;
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::LayoutRegistry, QStringLiteral("currentActivityChanged"));
        sig.setArguments({id});
        return bus.send(sig);
    }
    void flushDeferredModeChoices()
    {
        for (const QDBusMessage& reply : std::exchange(deferredModeReplies, {})) {
            bus.send(reply);
        }
    }
    /// Sends the answers that `deferDesktopReads` held, with the windows that the desktops had then.
    void flushDeferredDesktopReads()
    {
        for (const QDBusMessage& reply : std::exchange(deferredDesktopReplies, {})) {
            bus.send(reply);
        }
    }
    bool emitWindowUrgencyChanged(const QString& windowId, bool urgent)
    {
        QDBusMessage sig =
            QDBusMessage::createSignal(ObjectPath, Interface::WindowTracking, QStringLiteral("windowUrgencyChanged"));
        sig.setArguments({windowId, urgent});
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
        } else if (message.interface() == Interface::Screen && message.member() == QLatin1String("getScreenGeometry")) {
            const QString id = message.arguments().value(0).toString();
            const auto it = screenGeometries.constFind(id);
            if (it != screenGeometries.cend()) {
                connection.send(message.createReply(QVariantList{*it}));
            } else {
                connection.send(
                    message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
        } else if (message.interface() == Interface::Screen
                   && message.member() == QLatin1String("getAvailableGeometry")) {
            const QString id = message.arguments().value(0).toString();
            const auto it = availableGeometries.constFind(id);
            if (it != availableGeometries.cend()) {
                connection.send(message.createReply(QVariantList{*it}));
            } else {
                connection.send(
                    message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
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
                   && message.member() == QLatin1String("chooseMode")) {
            modeChoices.append(message.arguments());
            const QDBusMessage reply = modeFault
                ? message.createReply(QVariantList{*modeFault})
                : message.createErrorReply(QDBusError::Failed, QStringLiteral("Refused"));
            if (deferModeChoices) {
                // The last choice first.
                deferredModeReplies.prepend(reply);
            } else {
                connection.send(reply);
            }
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getCurrentActivity")) {
            connection.send(message.createReply(QVariantList{activity}));
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getLayoutForScreen")) {
            connection.send(message.createReply(QVariantList{QStringLiteral("layout-1")}));
        } else if (message.interface() == Interface::LayoutRegistry
                   && message.member() == QLatin1String("getLayoutForScreenDesktop")) {
            connection.send(message.createReply(QVariantList{QStringLiteral("layout-1")}));
        } else if (message.interface() == Interface::LayoutRegistry && message.member() == QLatin1String("getLayout")) {
            connection.send(message.createReply(QVariantList{snappingLayoutJson}));
        } else if (message.interface() == Interface::Tiling && message.member() == QLatin1String("currentTilesJson")) {
            const QString id = message.arguments().value(0).toString();
            const auto it = currentTilesByScreen.constFind(id);
            if (it != currentTilesByScreen.cend()) {
                connection.send(message.createReply(QVariantList{*it}));
            } else {
                connection.send(
                    message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
        } else if (message.interface() == Interface::Tiling && message.member() == QLatin1String("managedFocusedWindow")
                   && managedFocus.has_value()) {
            ++managedFocusReads;
            connection.send(message.createReply(QVariantList{*managedFocus}));
        } else if (message.interface() == Interface::Scrolling && message.member() == QLatin1String("stripModelJson")) {
            connection.send(message.createReply(QVariantList{stripModelJson}));
        } else if (message.interface() == Interface::WindowTracking
                   && message.member() == QLatin1String("getAllWindowStates")) {
            connection.send(message.createReply(QVariantList{QVariant::fromValue(windowStates)}));
        } else if (message.interface() == Interface::WindowTracking
                   && message.member() == QLatin1String("getWindowStatesForDesktop")) {
            const QString id = message.arguments().value(0).toString();
            const int desktop = message.arguments().value(1).toInt();
            ++desktopWindowReads;
            const auto it = desktopWindowStates.constFind({id, desktop});
            if (failNextDesktopRead) {
                failNextDesktopRead = false;
                connection.send(message.createErrorReply(QDBusError::NoReply, QStringLiteral("Transient failure")));
                return true;
            }
            if (it != desktopWindowStates.cend()) {
                const QDBusMessage reply = message.createReply(QVariantList{QVariant::fromValue(*it)});
                if (deferDesktopReads) {
                    deferredDesktopReplies.append(reply);
                } else {
                    connection.send(reply);
                }
            } else {
                connection.send(
                    message.createErrorReply(QDBusError::UnknownMethod, QStringLiteral("Not used by this fixture")));
            }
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
        } else if (message.interface() == Interface::Scrolling && message.member() == QLatin1String("moveColumnTo")) {
            movedColumns.append({message.arguments().value(1).toInt(), message.arguments().value(2).toInt()});
            connection.send(message.createReply());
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
            const QString id = message.arguments().value(0).toString();
            const int desktop = message.arguments().value(1).toInt();
            const auto it = desktopModes.constFind({id, desktop});
            const int mode = it != desktopModes.cend() ? *it : (id == QLatin1String("DP-2") ? dp2Mode : dp1Mode);
            connection.send(message.createReply(QVariantList{mode}));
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
    QString activity;
    QList<QVariantList> modeChoices;
    bool deferModeChoices = false;
    QList<QDBusMessage> deferredModeReplies;
    /// The answer of chooseMode, or an error.
    std::optional<QString> modeFault = QString();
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
    // The answer of Tiling.managedFocusedWindow, or a daemon that does not know the method.
    std::optional<QString> managedFocus;
    int managedFocusReads = 0;
    PhosphorProtocol::WindowStateList windowStates;
    QList<QPair<QString, int>> movedWindows;
    QList<QPair<QString, QString>> registeredDropProxies;
    QStringList unregisteredDropProxies;
    QList<TabCall> tabbedWindows;
    /// The columns of each moveColumnTo call: from, to.
    QList<std::pair<int, int>> movedColumns;
    QHash<QString, QVariantList> metadataReplies;
    QList<QDBusMessage> deferredMetadataCalls;
    QHash<QString, QRect> screenGeometries;
    QHash<QString, QRect> availableGeometries;
    QHash<QString, QString> currentTilesByScreen;
    QHash<QPair<QString, int>, int> desktopModes;
    QHash<QPair<QString, int>, PhosphorProtocol::WindowStateList> desktopWindowStates;
    bool deferDesktopReads = false;
    int desktopWindowReads = 0;
    bool failNextDesktopRead = false;
    QList<QDBusMessage> deferredDesktopReplies;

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

    /// The service decides about each choice, also with the placement off and with the mode that the map shows.
    void aChoiceOfAModeTellsWhyItIsRefused()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        service.dp2Mode = -1;
        QVERIFY(service.publish());
        PlacementMap map;
        auto* const screen = map.forScreen(QStringLiteral("DP-1"));
        auto* const off = map.forScreen(QStringLiteral("DP-2"));
        QTRY_COMPARE(screen->mode(), 1);
        QTRY_VERIFY(off->layoutsAvailable());
        QCOMPARE(off->mode(), -1);
        const QSignalSpy changes(screen, &PlacementMapScreen::modeFaultChanged);

        off->setPlacementMode(1);
        QTRY_COMPARE(service.modeChoices.size(), 1);
        QCOMPARE(service.modeChoices.constLast(), (QVariantList{QStringLiteral("DP-2"), 1, QString(), 1, QString()}));
        screen->setPlacementMode(1);
        QTRY_COMPARE(service.modeChoices.size(), 2);

        service.modeFault = QStringLiteral("screen_off");
        screen->setPlacementMode(2);
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("screen_off"));
        QCOMPARE(screen->refusedMode(), 2);
        QCOMPARE(changes.count(), 1);
        // The same refusal again goes and comes, so that the shell tells it again.
        screen->setPlacementMode(2);
        QTRY_COMPARE(changes.count(), 3);
        QCOMPARE(screen->modeFault(), QStringLiteral("screen_off"));

        // A layout, an algorithm and a template belong to a mode.
        service.modeFault = QString();
        screen->applyMenuChoice(QStringLiteral("algorithm"), QStringLiteral("bsp"));
        QTRY_COMPARE(screen->modeFault(), QString());
        QCOMPARE(screen->refusedMode(), -1);
        QCOMPARE(service.modeChoices.constLast(),
                 (QVariantList{QStringLiteral("DP-1"), 1, QString(), 1, QStringLiteral("bsp")}));

        service.modeFault.reset();
        screen->setPlacementMode(0);
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("not_saved"));
        screen->clearModeFault();
        QCOMPARE(screen->modeFault(), QString());
        QCOMPARE(changes.count(), 6);
    }

    /// A refusal is about one desktop in one activity, and about the last choice.
    void aRefusalGoesWithItsDesktop()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        const QString work = QStringLiteral("work");
        PlacementService service;
        service.activity = work;
        QVERIFY(service.publish());
        PlacementMap map;
        auto* const screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->mode(), 1);
        QTRY_COMPARE(map.currentActivity(), work);
        const auto choose = [&](const QString& fault) {
            service.modeFault = fault;
            const qsizetype before = service.modeChoices.size();
            screen->setPlacementMode(2);
            return QTest::qWaitFor([&] {
                return service.modeChoices.size() > before
                    && (service.deferModeChoices || screen->modeFault() == fault);
            });
        };

        // Another desktop.
        QVERIFY(choose(QStringLiteral("screen_off")));
        service.virtualDesktop = 2;
        QVERIFY(service.emitScreenStatesChanged());
        QTRY_COMPARE(screen->modeFault(), QString());
        // Another activity.
        QVERIFY(choose(QStringLiteral("activity_off")));
        QCOMPARE(service.modeChoices.constLast(), (QVariantList{QStringLiteral("DP-1"), 2, work, 2, QString()}));
        QVERIFY(service.switchActivity(QStringLiteral("home")));
        QTRY_COMPARE(screen->modeFault(), QString());
        // The mode came on in another way.
        QVERIFY(choose(QStringLiteral("mode_off")));
        service.dp1Mode = 2;
        QVERIFY(service.emitScreenStatesChanged());
        QTRY_COMPARE(screen->modeFault(), QString());
        service.dp1Mode = 1;
        QVERIFY(service.emitScreenStatesChanged());
        QTRY_COMPARE(screen->mode(), 1);

        // Late answers: to the first of two choices, to one before a switch, and to one before clearModeFault().
        service.deferModeChoices = true;
        const auto isQuietAfterLateAnswer = [&] {
            service.flushDeferredModeChoices();
            QTest::qWait(50);
            return screen->modeFault().isEmpty();
        };
        QVERIFY(choose(QStringLiteral("screen_off")));
        QVERIFY(choose(QString()));
        QVERIFY(isQuietAfterLateAnswer());
        QVERIFY(choose(QStringLiteral("screen_off")));
        QVERIFY(service.switchActivity(work));
        QTRY_COMPARE(map.currentActivity(), work);
        QVERIFY(isQuietAfterLateAnswer());
        QVERIFY(choose(QStringLiteral("screen_off")));
        screen->clearModeFault();
        QVERIFY(isQuietAfterLateAnswer());
        service.deferModeChoices = false;

        // Each kind of the menu has its mode. A layout is for all activities, as the zones are.
        service.modeFault = QString();
        const std::array kinds{std::tuple(QStringLiteral("layout"), 0, QString()),
                               std::tuple(QStringLiteral("algorithm"), 1, work),
                               std::tuple(QStringLiteral("template"), 2, work)};
        for (const auto& [kind, mode, activity] : kinds) {
            const qsizetype before = service.modeChoices.size();
            screen->applyMenuChoice(kind, QStringLiteral("id"));
            QTRY_COMPARE(service.modeChoices.size(), before + 1);
            QCOMPARE(service.modeChoices.constLast(),
                     (QVariantList{QStringLiteral("DP-1"), 2, activity, mode, QStringLiteral("id")}));
        }
        // A map of one desktop sends its own.
        auto* const pinned = map.forScreenDesktop(QStringLiteral("DP-1"), 3);
        QTRY_COMPARE(pinned->screenId(), QStringLiteral("DP-1"));
        const qsizetype before = service.modeChoices.size();
        pinned->setPlacementMode(0);
        QTRY_COMPARE(service.modeChoices.size(), before + 1);
        QCOMPARE(service.modeChoices.constLast().at(1).toInt(), 4);

        // The desktop of this map stays, and so does the activity, which is not known.
        QVERIFY(service.switchActivity(QString()));
        QTRY_COMPARE(map.currentActivity(), QString());
        service.modeFault = QStringLiteral("screen_off");
        pinned->setPlacementMode(0);
        QTRY_COMPARE(pinned->modeFault(), service.modeFault);
        service.withdraw();
        QTRY_COMPARE(pinned->modeFault(), QString());
    }

    /// A window fills two zones, and another window is in front of it in each.
    void aSnappedWindowTellsAllOfItsZones()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        const auto entry = [](const QString& windowId, const QStringList& zones) {
            PhosphorProtocol::WindowStateEntry state;
            state.windowId = windowId;
            state.zoneId = zones.first();
            state.zoneIds = zones;
            state.screenId = QStringLiteral("DP-1");
            return state;
        };
        const QString first = QStringLiteral("zone-1");
        const QString second = QStringLiteral("zone-2");
        service.windowStates = {entry(QStringLiteral("wide"), {second, first}), entry(QStringLiteral("left"), {first}),
                                entry(QStringLiteral("right"), {second})};
        QVERIFY(service.publish());
        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->windows().size(), 3);
        const auto valueOf = [screen](const QString& windowId, const QString& key) {
            const QVariantList windows = screen->windows();
            for (const QVariant& window : windows) {
                const QVariantMap values = window.toMap();
                if (values.value(QStringLiteral("windowId")).toString() == windowId)
                    return values.value(key);
            }
            return QVariant();
        };
        const QString wide = QStringLiteral("wide");
        const QString right = QStringLiteral("right");
        const QString zoneIds = QStringLiteral("zoneIds");
        QCOMPARE(valueOf(wide, zoneIds).toStringList(), QStringList({second, first}));
        QCOMPARE(valueOf(right, zoneIds).toStringList(), QStringList{second});
        QTRY_COMPARE(screen->cells().size(), 2);
        const QVariantList cells = screen->cells();
        for (const QVariant& cell : cells) {
            QVERIFY(cell.toMap().value(QStringLiteral("windowId")).toString() != QLatin1String("wide"));
        }
        // The number and the rect are those of the first zone of the layout.
        QTRY_COMPARE(valueOf(wide, QStringLiteral("zoneNumber")).toInt(), 1);
        QCOMPARE(valueOf(wide, QStringLiteral("x")).toDouble(), 0.0);

        // The window leaves one of its zones.
        QVERIFY(service.emitWindowStateChanged(entry(wide, {second})));
        QTRY_COMPARE(valueOf(wide, zoneIds).toStringList(), QStringList{second});
        QCOMPARE(valueOf(wide, QStringLiteral("zoneNumber")).toInt(), 2);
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

        // A column moves to the place of another one, also from a place off the screen.
        scrollScreen->moveCell(QStringLiteral("w-vis-1"), QStringLiteral("w-vis-0a"));
        scrollScreen->moveCell(QStringLiteral("w-offscreen"), QStringLiteral("w-vis-1"));
        QTRY_COMPARE(service.movedColumns.size(), 2);
        QCOMPARE(service.movedColumns.constFirst(), std::pair(1, 0));
        QCOMPARE(service.movedColumns.constLast(), std::pair(2, 1));
        scrollScreen->moveCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0b"));
        scrollScreen->moveCell(QStringLiteral("missing"), QStringLiteral("w-vis-1"));
        QTest::qWait(50);
        QCOMPARE(service.movedColumns.size(), 2);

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

    void inactiveTilingAndScrollingDesktopsUseRealFrameGeometryAndFallbackCleanly()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.dp2Mode = PlacementMapScreen::Scrolling;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080));
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(0, 36, 1920, 1044));
        // Secondary monitor with non-zero origin.
        service.screenGeometries.insert(QStringLiteral("DP-2"), QRect(1920, 0, 2560, 1440));
        service.availableGeometries.insert(QStringLiteral("DP-2"), QRect(1920, 40, 2560, 1400));
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Tiling);
        service.desktopModes.insert({QStringLiteral("DP-2"), 2}, PlacementMapScreen::Scrolling);

        auto makeState = [](const QString& winId, const QString& screenId) {
            PhosphorProtocol::WindowStateEntry e;
            e.windowId = winId;
            e.screenId = screenId;
            return e;
        };
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 2},
                                           {makeState(QStringLiteral("tile-master"), QStringLiteral("DP-1")),
                                            makeState(QStringLiteral("tile-stack-top"), QStringLiteral("DP-1")),
                                            makeState(QStringLiteral("tile-stack-bot"), QStringLiteral("DP-1"))});
        service.desktopWindowStates.insert({QStringLiteral("DP-2"), 2},
                                           {makeState(QStringLiteral("scroll-vis-1"), QStringLiteral("DP-2")),
                                            makeState(QStringLiteral("scroll-vis-2"), QStringLiteral("DP-2")),
                                            makeState(QStringLiteral("scroll-off-r"), QStringLiteral("DP-2"))});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);

        auto* inactiveTiling = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        auto* inactiveScrolling = map.forScreenDesktop(QStringLiteral("DP-2"), 1);
        QVERIFY(inactiveTiling->isPinned());
        QVERIFY(inactiveScrolling->isPinned());

        // Without supplied frame geometry, both fall back to equal stackedColumns.
        QTRY_COMPARE(inactiveTiling->cells().size(), 3);
        QTRY_COMPARE(inactiveScrolling->cells().size(), 3);
        QTRY_COMPARE(inactiveTiling->workArea(), QRect(0, 36, 1920, 1044));
        QTRY_COMPARE(inactiveScrolling->workArea(), QRect(0, 40, 2560, 1400));
        QVERIFY(qFuzzyCompare(inactiveTiling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 1.0 / 3.0));
        QVERIFY(qFuzzyCompare(inactiveTiling->cells()[0].toMap().value(QStringLiteral("h")).toDouble(), 1.0));
        QCOMPARE(inactiveScrolling->overflowRight(), 0);

        // Supply real compositor frame geometry via setWindowMetadataSnapshot.
        QSignalSpy tilingCellsSpy(inactiveTiling, &PlacementMapScreen::cellsChanged);
        QSignalSpy scrollCellsSpy(inactiveScrolling, &PlacementMapScreen::cellsChanged);
        QSignalSpy scrollOverflowSpy(inactiveScrolling, &PlacementMapScreen::overflowChanged);
        QVariantList snapshot = {
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("tile-master")},
                        {QStringLiteral("appId"), QStringLiteral("org.example.term")},
                        {QStringLiteral("title"), QStringLiteral("Terminal")},
                        {QStringLiteral("frameX"), 0},
                        {QStringLiteral("frameY"), 36},
                        {QStringLiteral("frameWidth"), 1152},
                        {QStringLiteral("frameHeight"), 1044}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("tile-stack-top")},
                        {QStringLiteral("frameX"), 1152},
                        {QStringLiteral("frameY"), 36},
                        {QStringLiteral("frameWidth"), 768},
                        {QStringLiteral("frameHeight"), 522}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("tile-stack-bot")},
                        {QStringLiteral("frameX"), 1152},
                        {QStringLiteral("frameY"), 558},
                        {QStringLiteral("frameWidth"), 768},
                        {QStringLiteral("frameHeight"), 522}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("scroll-vis-1")},
                        {QStringLiteral("frameX"), 1920},
                        {QStringLiteral("frameY"), 40},
                        {QStringLiteral("frameWidth"), 1536},
                        {QStringLiteral("frameHeight"), 1400}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("scroll-vis-2")},
                        {QStringLiteral("frameX"), 3456},
                        {QStringLiteral("frameY"), 40},
                        {QStringLiteral("frameWidth"), 1024},
                        {QStringLiteral("frameHeight"), 1400}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("scroll-off-r")},
                        {QStringLiteral("frameX"), 4480},
                        {QStringLiteral("frameY"), 40},
                        {QStringLiteral("frameWidth"), 1280},
                        {QStringLiteral("frameHeight"), 1400}},
        };
        map.setWindowMetadataSnapshot(snapshot);

        // Master-stack proportions (0.6 / 0.4 x 0.5) on DP-1.
        QTRY_VERIFY(qFuzzyCompare(inactiveTiling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.6));
        QCOMPARE(tilingCellsSpy.count(), 1);
        const QVariantMap master = inactiveTiling->cells()[0].toMap();
        const QVariantMap stackTop = inactiveTiling->cells()[1].toMap();
        const QVariantMap stackBot = inactiveTiling->cells()[2].toMap();
        QVERIFY(qFuzzyIsNull(master.value(QStringLiteral("x")).toDouble()));
        QVERIFY(qFuzzyIsNull(master.value(QStringLiteral("y")).toDouble()));
        QVERIFY(qFuzzyCompare(master.value(QStringLiteral("h")).toDouble(), 1.0));
        QCOMPARE(master.value(QStringLiteral("title")).toString(), QStringLiteral("Terminal"));
        QVERIFY(qFuzzyCompare(stackTop.value(QStringLiteral("x")).toDouble(), 0.6));
        QVERIFY(qFuzzyCompare(stackTop.value(QStringLiteral("w")).toDouble(), 0.4));
        QVERIFY(qFuzzyCompare(stackTop.value(QStringLiteral("h")).toDouble(), 0.5));
        QVERIFY(qFuzzyCompare(stackBot.value(QStringLiteral("y")).toDouble(), 0.5));
        QVERIFY(qFuzzyCompare(stackBot.value(QStringLiteral("h")).toDouble(), 0.5));

        // Scrolling desktop on multi-monitor DP-2: 2 visible columns + 1 offscreen right.
        QTRY_COMPARE(inactiveScrolling->cells().size(), 2);
        QCOMPARE(inactiveScrolling->windows().size(), 3);
        QCOMPARE(inactiveScrolling->overflowLeft(), 0);
        QCOMPARE(inactiveScrolling->overflowRight(), 1);
        QCOMPARE(scrollCellsSpy.count(), 1);
        QCOMPARE(scrollOverflowSpy.count(), 1);
        QVERIFY(qFuzzyCompare(inactiveScrolling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.6));
        QVERIFY(qFuzzyCompare(inactiveScrolling->cells()[1].toMap().value(QStringLiteral("x")).toDouble(), 0.6));
        QVERIFY(qFuzzyCompare(inactiveScrolling->cells()[1].toMap().value(QStringLiteral("w")).toDouble(), 0.4));
        QVERIFY(inactiveScrolling->windows()[2].toMap().value(QStringLiteral("offscreen")).toBool());
        // cellRect returns a valid rect for visible cells and a null rect for offscreen windows.
        QCOMPARE(inactiveScrolling->cellRect(QStringLiteral("scroll-vis-1")), QRect(0, 40, 1536, 1400));
        QVERIFY(inactiveScrolling->cellRect(QStringLiteral("scroll-off-r")).isNull());

        // Re-sending identical snapshot emits no spurious cellsChanged.
        map.setWindowMetadataSnapshot(snapshot);
        QTest::qWait(30);
        QCOMPARE(tilingCellsSpy.count(), 1);
        QCOMPARE(scrollCellsSpy.count(), 1);

        // Live geometry update moves cell smoothly.
        map.setWindowFrameGeometry(QStringLiteral("tile-master"), QRectF(0, 36, 960, 1044));
        QTRY_VERIFY(qFuzzyCompare(inactiveTiling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QCOMPARE(tilingCellsSpy.count(), 2);

        // Compositor disconnect clears snapshot -> deterministic fallback to stackedColumns with zero stale rects.
        map.setWindowMetadataSnapshot({});
        QTRY_VERIFY(qFuzzyCompare(inactiveTiling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 1.0 / 3.0));
        QTRY_COMPARE(inactiveScrolling->cells().size(), 3);
        QCOMPARE(inactiveScrolling->overflowRight(), 0);
        QVERIFY(qFuzzyCompare(inactiveScrolling->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 1.0 / 3.0));
    }

    void inactiveDesktopPartialCoverageAndActiveAndSnappingUnaffected()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        const double nan = std::numeric_limits<double>::quiet_NaN();
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 500));
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 500));
        service.currentTilesByScreen.insert(
            QStringLiteral("DP-1"),
            QStringLiteral(R"([{"windowId":"active-w","x":0,"y":0,"width":250,"height":500,"screenId":"DP-1",)"
                           R"("monocle":false,"floating":false,"zoneId":""}])"));
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Tiling);
        service.desktopModes.insert({QStringLiteral("DP-1"), 3}, PlacementMapScreen::Snapping);

        PhosphorProtocol::WindowStateEntry p1;
        p1.windowId = QStringLiteral("partial-valid");
        p1.screenId = QStringLiteral("DP-1");
        PhosphorProtocol::WindowStateEntry p2;
        p2.windowId = QStringLiteral("partial-zero");
        p2.screenId = QStringLiteral("DP-1");
        PhosphorProtocol::WindowStateEntry p3;
        p3.windowId = QStringLiteral("partial-missing");
        p3.screenId = QStringLiteral("DP-1");
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 2}, {p1, p2, p3});

        PhosphorProtocol::WindowStateEntry snapWin;
        snapWin.windowId = QStringLiteral("snap-w");
        snapWin.screenId = QStringLiteral("DP-1");
        snapWin.zoneId = QStringLiteral("zone-1");
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 3}, {snapWin});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QStringLiteral("Three"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);

        auto* active = map.forScreen(QStringLiteral("DP-1"));
        auto* inactivePartial = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        auto* inactiveSnapping = map.forScreenDesktop(QStringLiteral("DP-1"), 2);

        QTRY_COMPARE(active->cells().size(), 1);
        QTRY_VERIFY(qFuzzyCompare(active->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.25));
        QTRY_COMPARE(active->workArea(), QRect(0, 0, 1000, 500));
        QTRY_COMPARE(inactivePartial->cells().size(), 3);
        QTRY_COMPARE(inactivePartial->workArea(), QRect(0, 0, 1000, 500));
        QTRY_COMPARE(inactiveSnapping->cells().size(), 2);
        QTRY_COMPARE(inactiveSnapping->workArea(), QRect(0, 0, 1000, 500));
        QTRY_COMPARE(inactiveSnapping->cells()[0].toMap().value(QStringLiteral("windowId")).toString(),
                     QStringLiteral("snap-w"));

        // Unaffected live and pinned snapping screens must emit zero changed() signals
        // when frameGeometry updates land.
        QSignalSpy activeChangedSpy(active, &PlacementMapScreen::changed);
        QSignalSpy snappingChangedSpy(inactiveSnapping, &PlacementMapScreen::changed);

        // Supply partial geometry (one valid, one zero-sized, one NaN/missing) and also
        // supply frame geometry for active-w and snap-w to verify they remain unaffected.
        map.setWindowFrameGeometry(QStringLiteral("partial-valid"), QRectF(0, 0, 700, 500));
        map.setWindowFrameGeometry(QStringLiteral("partial-zero"), QRectF(0, 0, 0, 500));
        map.setWindowFrameGeometry(QStringLiteral("partial-missing"), QRectF(nan, 0, 100, 500));
        map.setWindowFrameGeometry(QStringLiteral("active-w"), QRectF(0, 0, 900, 500));
        map.setWindowFrameGeometry(QStringLiteral("snap-w"), QRectF(0, 0, 900, 500));

        // Partial desktop renders the valid cell at real geometry and preserves all 3 in windows().
        QTRY_COMPARE(inactivePartial->cells().size(), 1);
        QCOMPARE(inactivePartial->cells()[0].toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("partial-valid"));
        QVERIFY(qFuzzyCompare(inactivePartial->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.7));
        QCOMPARE(inactivePartial->windows().size(), 3);
        // cellRect returns a valid rect for the measured cell and null for unmeasured windows.
        QCOMPARE(inactivePartial->cellRect(QStringLiteral("partial-valid")), QRect(0, 0, 700, 500));
        QVERIFY(inactivePartial->cellRect(QStringLiteral("partial-missing")).isNull());

        // Active tiling desktop still uses engine currentTilesJson (0.25, not 0.9), with 0 changed() churn.
        QTest::qWait(30);
        QCOMPARE(active->cells().size(), 1);
        QVERIFY(qFuzzyCompare(active->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.25));
        QCOMPARE(activeChangedSpy.count(), 0);

        // Inactive snapping desktop still uses its snapping zone layout (0.5, not 0.9), with 0 changed() churn.
        QCOMPARE(inactiveSnapping->cells().size(), 2);
        QVERIFY(qFuzzyCompare(inactiveSnapping->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QCOMPARE(snappingChangedSpy.count(), 0);

        // Geometry-only snapshot update also produces zero changed() churn on unaffected screens.
        map.setWindowMetadataSnapshot({
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("partial-valid")},
                        {QStringLiteral("frameGeometry"), QRectF(0, 0, 600, 500)}},
            QVariantMap{{QStringLiteral("windowId"), QStringLiteral("active-w")},
                        {QStringLiteral("frameGeometry"), QRectF(0, 0, 800, 500)}},
        });
        QTRY_VERIFY(qFuzzyCompare(inactivePartial->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.6));
        QTest::qWait(30);
        QCOMPARE(activeChangedSpy.count(), 0);
        QCOMPARE(snappingChangedSpy.count(), 0);

        // Clearing frame geometries reverts partial desktop cleanly to 3 equal stackedColumns,
        // still with zero changed() churn on unaffected screens.
        map.clearWindowFrameGeometries();
        QTRY_COMPARE(inactivePartial->cells().size(), 3);
        QVERIFY(qFuzzyCompare(inactivePartial->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 1.0 / 3.0));
        QTest::qWait(30);
        QCOMPARE(activeChangedSpy.count(), 0);
        QCOMPARE(snappingChangedSpy.count(), 0);
    }

    void inactiveDesktopFallsBackToScreenGeometryAndPreservesFrameAcrossDbusMetadataAndGeometryRefresh()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(-1920, 0, 1920, 1080));
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Tiling);
        service.metadataReplies.insert(QStringLiteral("neg-w"),
                                       {QStringLiteral("org.example.app"), QStringLiteral("Initial D-Bus Title")});
        PhosphorProtocol::WindowStateEntry w;
        w.windowId = QStringLiteral("neg-w");
        w.screenId = QStringLiteral("DP-1");
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 2}, {w});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        map.setWindowFrameGeometry(QStringLiteral("neg-w"), QRectF(-1440, 270, 960, 540));

        auto* inactive = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QSignalSpy workAreaSpy(inactive, &PlacementMapScreen::workAreaChanged);
        QTRY_COMPARE(inactive->cells().size(), 1);
        QTRY_VERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("x")).toDouble(), 0.25));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("y")).toDouble(), 0.25));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("h")).toDouble(), 0.5));
        // Absent availableGeometry with non-zero screenGeometry origin keeps workArea() null.
        QVERIFY(inactive->workArea().isNull());
        QCOMPARE(workAreaSpy.count(), 0);

        // D-Bus getWindowMetadata reply and live windowMetadataChanged signal preserve frameGeometry.
        QTRY_COMPARE(inactive->cells()[0].toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Initial D-Bus Title"));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QVERIFY(service.emitWindowMetadataChanged(QStringLiteral("neg-w"), QStringLiteral("org.example.app"),
                                                  QStringLiteral("Updated D-Bus Title")));
        QTRY_COMPARE(inactive->cells()[0].toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Updated D-Bus Title"));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("x")).toDouble(), 0.25));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));

        // Updating screenGeometry and calling refreshGeometry() re-normalizes against the new screen rect.
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(-1920, 0, 960, 1080));
        inactive->refreshGeometry();
        QTRY_VERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("x")).toDouble(), 0.5));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QVERIFY(inactive->workArea().isNull());

        // Once availableGeometry becomes present, refreshGeometry() switches to workArea normalization.
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(-1920, 0, 1920, 1080));
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(-1920, 40, 1920, 1040));
        map.setWindowFrameGeometry(QStringLiteral("neg-w"), QRectF(-1920, 40, 960, 520));
        inactive->refreshGeometry();
        QTRY_COMPARE(inactive->workArea(), QRect(0, 40, 1920, 1040));
        QTRY_VERIFY(qFuzzyIsNull(inactive->cells()[0].toMap().value(QStringLiteral("x")).toDouble()));
        QVERIFY(qFuzzyIsNull(inactive->cells()[0].toMap().value(QStringLiteral("y")).toDouble()));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("h")).toDouble(), 0.5));
    }

    /// The windows that are open when a desktop changes to snapping are in no
    /// zone. The map still has them, and a zone takes one only once.
    void aWindowWithNoZoneStaysOnASnappingMap()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        const QString screen = QStringLiteral("DP-1");
        const auto entry = [&screen](const QString& id, const QString& zone = QString()) {
            PhosphorProtocol::WindowStateEntry e;
            e.windowId = id;
            e.screenId = screen;
            e.zoneId = zone;
            return e;
        };
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.virtualDesktop = 1;
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.desktopWindowStates.insert({screen, 1}, {entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QString(), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* live = map.forScreen(screen);
        const auto windowIds = [live] {
            QStringList ids;
            const auto windows = live->windows();
            for (const QVariant& window : windows)
                ids.append(window.toMap().value(QStringLiteral("windowId")).toString());
            ids.sort();
            return ids;
        };
        const QStringList both{QStringLiteral("a"), QStringLiteral("b")};
        QTRY_COMPARE(windowIds(), both);
        QTRY_COMPARE(live->cells().size(), 2);
        QVERIFY(live->isOccupied());
        for (const QVariant& cell : live->cells())
            QVERIFY(!cell.toMap().value(QStringLiteral("occupied")).toBool());

        // `a` goes to a zone before the desktop is read again.
        service.deferDesktopReads = true;
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("a"), QStringLiteral("zone-1"))));
        QTRY_VERIFY(live->cells().first().toMap().value(QStringLiteral("occupied")).toBool());
        QCOMPARE(windowIds(), both);
        service.deferDesktopReads = false;

        // `b` closes. The notice names no screen, and the map does not wait for the next read.
        service.deferDesktopReads = true;
        PhosphorProtocol::WindowStateEntry closed;
        closed.windowId = QStringLiteral("b");
        closed.changeType = QStringLiteral("closed");
        QVERIFY(service.emitWindowStateChanged(closed));
        QTRY_COMPARE(windowIds(), QStringList{QStringLiteral("a")});
        service.deferDesktopReads = false;

        // A new window opens with no zone.
        service.desktopWindowStates.insert(
            {screen, 1}, {entry(QStringLiteral("a"), QStringLiteral("zone-1")), entry(QStringLiteral("c"))});
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("c"))));
        QTRY_COMPARE(windowIds(), (QStringList{QStringLiteral("a"), QStringLiteral("c")}));

        // `a` leaves its zone. It stays on the map until the next read tells of it.
        service.deferDesktopReads = true;
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("a"))));
        QTRY_VERIFY(!live->cells().first().toMap().value(QStringLiteral("occupied")).toBool());
        QCOMPARE(windowIds(), (QStringList{QStringLiteral("a"), QStringLiteral("c")}));
        service.deferDesktopReads = false;

        // The map tells of a window that needs attention, also when it is in no zone.
        QVERIFY(!live->isUrgent());
        QVERIFY(service.emitWindowUrgencyChanged(QStringLiteral("c"), true));
        QTRY_VERIFY(live->isUrgent());
        QVERIFY(service.emitWindowUrgencyChanged(QStringLiteral("c"), false));
        QTRY_VERIFY(!live->isUrgent());
    }

    /// With placement off, the desktop still has its windows. The map tells them with no place.
    void aMapWithNoModeHasTheWindowsOfItsDesktop()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        const QString screen = QStringLiteral("DP-1");
        const auto entry = [&screen](const QString& id, const QString& zone = QString()) {
            PhosphorProtocol::WindowStateEntry e;
            e.windowId = id;
            e.screenId = screen;
            e.zoneId = zone;
            return e;
        };
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::None;
        service.virtualDesktop = 1;
        // The service can still know the zone that a window had.
        service.windowStates = {entry(QStringLiteral("a"), QStringLiteral("zone-1"))};
        service.desktopWindowStates.insert(
            {screen, 1}, {entry(QStringLiteral("a"), QStringLiteral("zone-1")), entry(QStringLiteral("b"))});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QString(), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* live = map.forScreen(screen);
        const auto windowIds = [live] {
            QStringList ids;
            const auto windows = live->windows();
            for (const QVariant& window : windows)
                ids.append(window.toMap().value(QStringLiteral("windowId")).toString());
            ids.sort();
            return ids;
        };
        QTRY_COMPARE(windowIds(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        QCOMPARE(live->mode(), int(PlacementMapScreen::None));
        QVERIFY(live->cells().isEmpty());
        QVERIFY(live->isOccupied());
        for (const QVariant& window : live->windows()) {
            QCOMPARE(window.toMap().value(QStringLiteral("w")).toReal(), 0.0);
            QVERIFY(window.toMap().value(QStringLiteral("zoneIds")).toStringList().isEmpty());
        }

        // A window closes, and a new one opens.
        service.desktopWindowStates.insert({screen, 1}, {entry(QStringLiteral("b")), entry(QStringLiteral("c"))});
        PhosphorProtocol::WindowStateEntry closed;
        closed.windowId = QStringLiteral("a");
        closed.changeType = QStringLiteral("closed");
        QVERIFY(service.emitWindowStateChanged(closed));
        QTRY_COMPARE(windowIds(), (QStringList{QStringLiteral("b"), QStringLiteral("c")}));

        // A new start of the service. Its mode is not known yet, so the map does not show windows with no
        // place for a moment.
        service.dp1Mode = PlacementMapScreen::Snapping;
        bool shownWithNoMode = false;
        connect(live, &PlacementMapScreen::windowsChanged, this, [live, &shownWithNoMode] {
            shownWithNoMode =
                shownWithNoMode || (live->mode() == PlacementMapScreen::None && !live->windows().isEmpty());
        });
        live->serviceLost();
        QTRY_VERIFY(live->windows().isEmpty());
        const int readsBefore = service.desktopWindowReads;
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("c"))));
        QTest::qWait(100);
        QVERIFY(live->windows().isEmpty());
        QCOMPARE(service.desktopWindowReads, readsBefore);
        live->refreshMode();
        QTRY_COMPARE(live->windows().size(), 2);
        QCOMPARE(live->mode(), int(PlacementMapScreen::Snapping));
        QVERIFY(!shownWithNoMode);

        // The user turns placement off. The windows stay, with no empty map before the answer of the service.
        disconnect(live, &PlacementMapScreen::windowsChanged, this, nullptr);
        bool shownEmpty = false;
        connect(live, &PlacementMapScreen::windowsChanged, this, [live, &shownEmpty] {
            shownEmpty = shownEmpty || live->windows().isEmpty();
        });
        service.dp1Mode = PlacementMapScreen::None;
        int reads = service.desktopWindowReads;
        live->refreshMode();
        QTRY_VERIFY(service.desktopWindowReads > reads);
        QTest::qWait(50);
        QCOMPARE(live->mode(), int(PlacementMapScreen::None));
        QCOMPARE(windowIds(), (QStringList{QStringLiteral("b"), QStringLiteral("c")}));
        QVERIFY(!shownEmpty);
        disconnect(live, &PlacementMapScreen::windowsChanged, this, nullptr);

        // The windows of the strip or of the tiles do not come from this read.
        service.dp1Mode = PlacementMapScreen::Tiling;
        live->refreshMode();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QTRY_VERIFY(live->windows().isEmpty());
        QTest::qWait(50);
        reads = service.desktopWindowReads;
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("c"))));
        QTest::qWait(100);
        QCOMPARE(service.desktopWindowReads, reads);
    }

    /// The live map has the windows of the current desktop only: not those that are in a zone of
    /// the same screen on another desktop, and after a desktop switch not those of the old desktop.
    void aSnappingMapHasTheWindowsOfItsDesktop()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        const QString screen = QStringLiteral("DP-1");
        const auto entry = [&screen](const QString& id, const QString& zone = QString()) {
            PhosphorProtocol::WindowStateEntry e;
            e.windowId = id;
            e.screenId = screen;
            e.zoneId = zone;
            return e;
        };
        const auto first = entry(QStringLiteral("first"), QStringLiteral("zone-1"));
        const auto second = entry(QStringLiteral("second"), QStringLiteral("zone-2"));
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.virtualDesktop = 1;
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.windowStates = {first, second};
        service.desktopWindowStates.insert({screen, 1}, {first, entry(QStringLiteral("free"))});
        service.desktopWindowStates.insert({screen, 2}, {second});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QString(), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* live = map.forScreen(screen);
        const auto windowIds = [live] {
            QStringList ids;
            const auto windows = live->windows();
            for (const QVariant& window : windows)
                ids.append(window.toMap().value(QStringLiteral("windowId")).toString());
            ids.sort();
            return ids;
        };
        const auto occupied = [live](int cell) {
            return live->cells().value(cell).toMap().value(QStringLiteral("occupied")).toBool();
        };
        const QStringList ofFirst{QStringLiteral("first"), QStringLiteral("free")};
        QTRY_COMPARE(live->cells().size(), 2);
        QTRY_COMPARE(windowIds(), ofFirst);
        QVERIFY(occupied(0));
        QVERIFY(!occupied(1));

        // A window of the other desktop goes to a zone of the same screen.
        QSignalSpy cellsChanged(live, &PlacementMapScreen::cellsChanged);
        QVERIFY(service.emitWindowStateChanged(entry(QStringLiteral("second"), QStringLiteral("zone-1"))));
        QVERIFY(service.emitWindowStateChanged(second));
        QTest::qWait(100);
        QCOMPARE(cellsChanged.size(), 0);
        QCOMPARE(windowIds(), ofFirst);

        // A read that fails keeps the last answer.
        service.failNextDesktopRead = true;
        QVERIFY(service.emitWindowStateChanged(first));
        QTRY_VERIFY(!service.failNextDesktopRead);
        QTest::qWait(50);
        QCOMPARE(windowIds(), ofFirst);
        QVERIFY(!occupied(1));

        // The windows keep their order when the service gives them in a different one.
        const auto order = [live] {
            QStringList ids;
            const auto windows = live->windows();
            for (const QVariant& window : windows)
                ids.append(window.toMap().value(QStringLiteral("windowId")).toString());
            return ids;
        };
        const auto free = entry(QStringLiteral("free"));
        const auto other = entry(QStringLiteral("other"));
        const auto late = entry(QStringLiteral("late"));
        service.desktopWindowStates[{screen, 1}] = {first, free, other};
        QVERIFY(service.emitWindowStateChanged(other));
        const QStringList three{QStringLiteral("first"), QStringLiteral("free"), QStringLiteral("other")};
        QTRY_COMPARE(order(), three);
        service.desktopWindowStates[{screen, 1}] = {late, other, free, first};
        QVERIFY(service.emitWindowStateChanged(late));
        QTRY_COMPARE(order(), three + QStringList{QStringLiteral("late")});

        // A window that goes to a different screen leaves the map before the next read.
        service.deferDesktopReads = true;
        auto away = late;
        away.screenId = QStringLiteral("DP-2");
        away.changeType = QStringLiteral("screen_changed");
        QVERIFY(service.emitWindowStateChanged(away));
        QTRY_COMPARE(order(), three);
        QTRY_COMPARE(service.deferredDesktopReplies.size(), 1);
        service.deferredDesktopReplies.clear();
        service.deferDesktopReads = false;

        // A read of the old desktop is on its way when the desktop changes. Both have the same layout,
        // so only screenStatesChanged tells of the switch. The late answer changes nothing.
        service.deferDesktopReads = true;
        QVERIFY(service.emitWindowStateChanged(first));
        QTRY_COMPARE(service.deferredDesktopReplies.size(), 1);
        service.deferDesktopReads = false;
        service.virtualDesktop = 2;
        QVERIFY(service.emitScreenStatesChanged());
        const QStringList ofSecond{QStringLiteral("second")};
        QTRY_COMPARE(windowIds(), ofSecond);
        QVERIFY(!occupied(0));
        QVERIFY(occupied(1));
        service.flushDeferredDesktopReads();
        QTest::qWait(50);
        QCOMPARE(windowIds(), ofSecond);
    }

    /// The daemon has no focused window for a snapping screen. The map takes the one of the host then.
    void aSnappingMapShowsTheFocusOfTheHost()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        const QString screen = QStringLiteral("DP-1");
        const auto entry = [&screen](const QString& id, const QString& zone = QString()) {
            PhosphorProtocol::WindowStateEntry e;
            e.windowId = id;
            e.screenId = screen;
            e.zoneId = zone;
            return e;
        };
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(screen, QRect(0, 0, 1920, 1080));
        service.availableGeometries.insert(screen, QRect(0, 0, 1920, 1080));
        // No tiling engine owns a snapping screen, so the daemon has no focused window for it.
        service.managedFocus = QString();
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        const auto a = entry(QStringLiteral("app|a"), QStringLiteral("zone-1"));
        const auto b = entry(QStringLiteral("app|b"), QStringLiteral("zone-2"));
        service.windowStates = {a, b};
        service.desktopWindowStates.insert({screen, 1}, {a, b, entry(QStringLiteral("app|free"))});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QString(), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* live = map.forScreen(screen);
        const auto focusedOf = [](const QVariantList& entries) {
            QStringList ids;
            for (const QVariant& item : entries) {
                const QVariantMap window = item.toMap();
                if (window.value(QStringLiteral("focused")).toBool())
                    ids.append(window.value(QStringLiteral("windowId")).toString());
            }
            return ids;
        };
        // A host gives each window under more than one id, and the daemon knows only one of them.
        const auto snapshot = [](const QString& focused) {
            QVariantList entries;
            for (const QString& name : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("free")}) {
                for (const QString& id : QStringList{name, QStringLiteral("app|") + name}) {
                    entries.append(QVariantMap{{QStringLiteral("windowId"), id},
                                               {QStringLiteral("title"), name},
                                               {QStringLiteral("focused"), name == focused}});
                }
            }
            return entries;
        };
        QTRY_COMPARE(live->windows().size(), 3);
        // The zones need one more answer of the service than the windows.
        QTRY_COMPARE(live->cells().size(), 2);
        QTRY_VERIFY(service.managedFocusReads > 0);

        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("a")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|a")});
        QCOMPARE(focusedOf(live->cells()), QStringList{QStringLiteral("app|a")});

        // Only the focus changes, and nothing else of a window.
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("b")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|b")});
        QCOMPARE(focusedOf(live->cells()), QStringList{QStringLiteral("app|b")});

        // A window in no zone.
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("free")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|free")});
        QCOMPARE(focusedOf(live->cells()), QStringList());

        // The app id of `a` changed after the daemon saw the window.
        map.setWindowMetadataSnapshot(
            {QVariantMap{{QStringLiteral("windowId"), QStringLiteral("new|a")}, {QStringLiteral("focused"), true}},
             QVariantMap{{QStringLiteral("windowId"), QStringLiteral("a")}, {QStringLiteral("focused"), true}}});
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|a")});

        // No window has the focus, and then the host is gone. A focus request of the daemon can be old, and it
        // does not stand in for the host.
        map.setWindowMetadataSnapshot(snapshot(QString()));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList());
        QVERIFY(service.emitFocusWindowRequested(QStringLiteral("app|a")));
        QTRY_COMPARE(map.focusedWindowId(), QStringLiteral("app|a"));
        map.setWindowMetadataSnapshot({});
        QTest::qWait(50);
        QCOMPARE(focusedOf(live->windows()), QStringList());

        // A tiling screen has the focus of its engine, and not the one of the host.
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("a")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|a")});
        service.managedFocus = QStringLiteral("app|b");
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.currentTilesByScreen.insert(
            screen,
            QStringLiteral(R"([{"windowId":"app|a","x":0,"y":0,"width":960,"height":1080,"screenId":"DP-1"},)"
                           R"({"windowId":"app|b","x":960,"y":0,"width":960,"height":1080,"screenId":"DP-1"}])"));
        QVERIFY(service.emitScreenStatesChanged());
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QTRY_COMPARE(live->windows().size(), 2);
        QVERIFY(service.emitFocusedWindowChanged(screen, service.managedFocus.value()));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|b")});
    }

    /// A floating window is on no zone. Its workspace is still not empty: the
    /// dot of the workspace in the bar must tell so.
    void aFloatingWindowOccupiesItsDesktop()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");

        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080));
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Snapping);
        PhosphorProtocol::WindowStateEntry floating;
        floating.windowId = QStringLiteral("floating-w");
        floating.screenId = QStringLiteral("DP-1");
        floating.isFloating = true;
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 2}, {floating});
        // Desktop 4 has a window and no layout mode.
        service.desktopModes.insert({QStringLiteral("DP-1"), 4}, PlacementMapScreen::None);
        service.desktopWindowStates.insert({QStringLiteral("DP-1"), 4}, {floating});
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QString(), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QString(), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QString(), false, false},
            WorkspaceEntry{QStringLiteral("d4"), QString(), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr);
        auto* fourth = map.forScreenDesktop(QStringLiteral("DP-1"), 3);
        QTRY_VERIFY(fourth->isOccupied());
        QCOMPARE(fourth->mode(), PlacementMapScreen::None);
        QTRY_COMPARE(fourth->windows().size(), 1);
        QVERIFY(fourth->cells().isEmpty());
        auto* second = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        auto* third = map.forScreenDesktop(QStringLiteral("DP-1"), 2);
        QTRY_VERIFY(second->isOccupied());
        QCOMPARE(second->windows().size(), 1);
        QVERIFY(!third->isOccupied());
    }
};

QTEST_MAIN(TestPlacementMapLive)
#include "test_placementmap_live.moc"
