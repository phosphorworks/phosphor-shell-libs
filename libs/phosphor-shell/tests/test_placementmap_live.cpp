// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorIpc/IpcCallContext.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorProtocol/ServiceConstants.h>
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
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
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

QJsonObject rectJson(const QRect& rect)
{
    return {{QStringLiteral("x"), rect.x()},
            {QStringLiteral("y"), rect.y()},
            {QStringLiteral("width"), rect.width()},
            {QStringLiteral("height"), rect.height()}};
}

QString modeName(int mode)
{
    static const QStringList names{QStringLiteral("snapping"), QStringLiteral("tiling"), QStringLiteral("scrolling")};
    return names.value(mode, QStringLiteral("off"));
}

/// One entry of placement.windows(). A window with no zone is free, or in the layout with `state` "tiled".
QJsonObject windowJson(const QString& id, const QString& screen, int desktop = 1, const QStringList& zones = {},
                       const QString& state = {})
{
    const QString usual = zones.isEmpty() ? QStringLiteral("free") : QStringLiteral("snapped");
    return {{QStringLiteral("windowId"), id},
            {QStringLiteral("screen"), screen},
            {QStringLiteral("desktop"), desktop},
            {QStringLiteral("zones"), QJsonArray::fromStringList(zones)},
            {QStringLiteral("state"), state.isEmpty() ? usual : state},
            {QStringLiteral("floating"), state == QLatin1String("floating")},
            {QStringLiteral("urgent"), false}};
}

QJsonObject with(QJsonObject object, const QString& key, const QJsonValue& value)
{
    object.insert(key, value);
    return object;
}

QJsonObject labelled(const QJsonObject& window, const QString& appId, const QString& title)
{
    return with(with(window, QStringLiteral("appId"), appId), QStringLiteral("title"), title);
}

QJsonObject tileJson(const QString& id, const QRect& rect, bool focused = false)
{
    return {{QStringLiteral("windowId"), id},
            {QStringLiteral("geometry"), rectJson(rect)},
            {QStringLiteral("floating"), false},
            {QStringLiteral("monocle"), false},
            {QStringLiteral("focused"), focused}};
}

const QStringList kScreens{QStringLiteral("DP-1"), QStringLiteral("DP-2")};
} // namespace

/// What the fake host answers. The tests write to it.
struct HostState
{
    bool layoutsAvailable = true;
    int dp1Mode = 1;
    int dp2Mode = 1;
    int virtualDesktop = 1;
    int layoutReads = 0;
    QString snappingLayoutJson;
    QString stripModelJson;
    QString focusedWindow;
    QString activity;
    QList<QJsonObject> windows;
    QHash<QString, QRect> screenGeometries;
    QHash<QString, QRect> availableGeometries;
    QHash<QString, QSize> pixelSizes;
    QHash<QString, QJsonArray> tilesByScreen;
    QHash<QPair<QString, int>, int> desktopModes;

    int modeOf(const QString& screen) const
    {
        return screen == QLatin1String("DP-2") ? dp2Mode : dp1Mode;
    }
};

class PlacementTargetFake : public QObject
{
    Q_OBJECT
public:
    explicit PlacementTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonObject status()
    {
        return {{QStringLiteral("focusedWindow"), m_host->focusedWindow}};
    }
    Q_INVOKABLE QJsonArray windows()
    {
        QJsonArray list;
        for (const QJsonObject& window : std::as_const(m_host->windows)) {
            list.append(window);
        }
        return list;
    }
    Q_INVOKABLE QJsonArray tiles(const QString& screen)
    {
        return m_host->tilesByScreen.value(screen);
    }
Q_SIGNALS:
    void windowsChanged();
    void focusChanged();
    void tilesChanged();

private:
    HostState* m_host;
};

class ScreensTargetFake : public QObject
{
    Q_OBJECT
public:
    explicit ScreensTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonArray list()
    {
        QJsonArray list;
        for (const QString& screen : kScreens) {
            const QSize pixels = m_host->pixelSizes.value(screen);
            list.append(QJsonObject{
                {QStringLiteral("screen"), screen},
                {QStringLiteral("output"), screen},
                {QStringLiteral("geometry"), rectJson(m_host->screenGeometries.value(screen))},
                {QStringLiteral("availableGeometry"), rectJson(m_host->availableGeometries.value(screen))},
                {QStringLiteral("pixelSize"),
                 QJsonObject{{QStringLiteral("width"), pixels.width()}, {QStringLiteral("height"), pixels.height()}}}});
        }
        return list;
    }
Q_SIGNALS:
    void changed();

private:
    HostState* m_host;
};

class AssignmentsTargetFake : public QObject
{
    Q_OBJECT
public:
    explicit AssignmentsTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonArray states()
    {
        QJsonArray list;
        for (const QString& screen : kScreens) {
            list.append(QJsonObject{{QStringLiteral("screen"), screen},
                                    {QStringLiteral("mode"), modeName(m_host->modeOf(screen))},
                                    {QStringLiteral("desktop"), m_host->virtualDesktop},
                                    {QStringLiteral("activity"), m_host->activity},
                                    {QStringLiteral("layoutId"), QStringLiteral("layout-1")},
                                    {QStringLiteral("layoutsAvailable"), m_host->layoutsAvailable}});
        }
        return list;
    }
    Q_INVOKABLE QJsonObject resolve(const QString& screen, int desktop)
    {
        const int mode = m_host->desktopModes.value({screen, desktop}, m_host->modeOf(screen));
        // The mode of the assignment stays when the placement is off.
        const bool isOff = mode == PlacementMapScreen::None;
        return {{QStringLiteral("screen"), screen},
                {QStringLiteral("desktop"), desktop},
                {QStringLiteral("mode"), modeName(isOff ? int(PlacementMapScreen::Tiling) : mode)},
                {QStringLiteral("layout"), QStringLiteral("layout-1")},
                {QStringLiteral("enabled"), !isOff}};
    }
Q_SIGNALS:
    void changed();

private:
    HostState* m_host;
};

class LayoutsTargetFake : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    explicit LayoutsTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonObject get(const QString& id)
    {
        ++m_host->layoutReads;
        if (id != QLatin1String("layout-1") || m_host->snappingLayoutJson.isEmpty()) {
            sendErrorReply(QStringLiteral("NO_LAYOUT"), QStringLiteral("no layout"));
            return {};
        }
        return QJsonDocument::fromJson(m_host->snappingLayoutJson.toUtf8()).object();
    }
Q_SIGNALS:
    void changed();

private:
    HostState* m_host;
};

class StripTargetFake : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    explicit StripTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonObject get(const QString& screen)
    {
        if (m_host->modeOf(screen) != PlacementMapScreen::Scrolling) {
            sendErrorReply(QStringLiteral("WRONG_MODE"), QStringLiteral("the screen does not scroll"));
            return {};
        }
        return {{QStringLiteral("screen"), screen},
                {QStringLiteral("model"), QJsonDocument::fromJson(m_host->stripModelJson.toUtf8()).object()}};
    }
Q_SIGNALS:
    void changed();

private:
    HostState* m_host;
};

/// A placement host: its socket for the reads and the events, and its D-Bus service for the actions.
class PlacementService : public QDBusVirtualObject, public HostState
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
    QString socketPath() const
    {
        return directory.filePath(QStringLiteral("placement.sock"));
    }
    bool publish()
    {
        if (!objectRegistered) {
            objectRegistered = bus.registerVirtualObject(ObjectPath, this);
        }
        published = objectRegistered && bus.registerService(Name);
        router = std::make_unique<PhosphorIpc::IpcRouter>();
        return published && router->registerTarget(QStringLiteral("placement"), &placement)
            && router->registerTarget(QStringLiteral("screens"), &screens)
            && router->registerTarget(QStringLiteral("assignments"), &assignments)
            && router->registerTarget(QStringLiteral("layouts"), &layouts)
            && router->registerTarget(QStringLiteral("strip"), &strip) && router->start(socketPath());
    }
    void withdraw()
    {
        router.reset();
        if (published)
            bus.unregisterService(Name);
        published = false;
    }
    void send(const char* target, const char* event, const QJsonObject& change)
    {
        router->broadcastEvent(QString::fromLatin1(target), QString::fromLatin1(event), {change});
    }
    void assignmentsChanged()
    {
        send("assignments", "changed", {{QStringLiteral("screens"), QJsonArray::fromStringList(kScreens)}});
    }
    void switchActivity(const QString& id)
    {
        activity = id;
        assignmentsChanged();
    }
    void flushDeferredModeChoices()
    {
        for (const QDBusMessage& reply : std::exchange(deferredModeReplies, {})) {
            bus.send(reply);
        }
    }
    /// Adds a window or changes it, and tells it.
    void put(const QJsonObject& window)
    {
        const auto same = std::ranges::find_if(windows, [&window](const QJsonObject& known) {
            return known[QLatin1String("windowId")] == window[QLatin1String("windowId")];
        });
        if (same == windows.end()) {
            windows.append(window);
        } else {
            *same = window;
        }
        send("placement", "windowsChanged", {{QStringLiteral("changed"), QJsonArray{window}}});
    }
    void remove(const QString& windowId)
    {
        windows.removeIf([&windowId](const QJsonObject& window) {
            return window[QLatin1String("windowId")].toString() == windowId;
        });
        send("placement", "windowsChanged", {{QStringLiteral("removed"), QJsonArray{windowId}}});
    }
    void focus(const QString& windowId)
    {
        focusedWindow = windowId;
        send("placement", "focusChanged", {{QStringLiteral("windowId"), windowId}});
    }
    QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.interface() == Interface::WindowTracking
            && message.member() == QLatin1String("moveWindowToDesktop")) {
            movedWindows.append({message.arguments().value(0).toString(), message.arguments().value(1).toInt()});
            connection.send(message.createReply());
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

    QList<QVariantList> modeChoices;
    bool deferModeChoices = false;
    QList<QDBusMessage> deferredModeReplies;
    /// The answer of chooseMode, or an error.
    std::optional<QString> modeFault = QString();
    bool supportMoveWindowToColumnAsTab = true;
    bool failNextDropProxy = false;
    int tabCallAttempts = 0;
    int failedDropProxyAttempts = 0;
    QList<QPair<QString, int>> movedWindows;
    QList<QPair<QString, QString>> registeredDropProxies;
    QStringList unregisteredDropProxies;
    QList<TabCall> tabbedWindows;
    /// The columns of each moveColumnTo call: from, to.
    QList<std::pair<int, int>> movedColumns;

private:
    QTemporaryDir directory;
    PlacementTargetFake placement{this};
    ScreensTargetFake screens{this};
    AssignmentsTargetFake assignments{this};
    LayoutsTargetFake layouts{this};
    StripTargetFake strip{this};
    std::unique_ptr<PhosphorIpc::IpcRouter> router;
    QDBusConnection bus;
    bool objectRegistered = false;
    bool published = false;
};

class TestPlacementMapLive : public QObject
{
    Q_OBJECT

    static QString twoZones()
    {
        return QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
    }
    static QStringList windowIds(const PlacementMapScreen* screen)
    {
        QStringList ids;
        const QVariantList windows = screen->windows();
        for (const QVariant& window : windows)
            ids.append(window.toMap().value(QStringLiteral("windowId")).toString());
        return ids;
    }
    static bool isOccupied(const PlacementMapScreen* screen, int cell)
    {
        return screen->cells().value(cell).toMap().value(QStringLiteral("occupied")).toBool();
    }

private Q_SLOTS:
    void settingsRefreshCapabilitiesOnEveryOutputAndOwnerLossClearsThem()
    {
        const auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        if (bus.interface()->isServiceRegistered(Name))
            QSKIP("Requires the isolated test bus; never replace a running daemon");
        PlacementService service;
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* first = map.forScreen(QStringLiteral("DP-1"));
        auto* second = map.forScreen(QStringLiteral("DP-2"));
        QTRY_VERIFY(first->layoutsAvailable());
        QTRY_VERIFY(second->layoutsAvailable());
        QSignalSpy firstChanges(first, &PlacementMapScreen::layoutsAvailableChanged);
        QSignalSpy secondChanges(second, &PlacementMapScreen::layoutsAvailableChanged);

        service.layoutsAvailable = false;
        service.assignmentsChanged();
        QTRY_VERIFY(!first->layoutsAvailable());
        QTRY_VERIFY(!second->layoutsAvailable());
        QCOMPARE(firstChanges.count(), 1);
        QCOMPARE(secondChanges.count(), 1);
        QCOMPARE(first->mode(), 1);
        QCOMPARE(second->mode(), 1);

        service.layoutsAvailable = true;
        service.assignmentsChanged();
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
        service.windows = {
            windowJson(QStringLiteral("win-older"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-1")}),
            windowJson(QStringLiteral("win-topmost"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-1")})};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QStringLiteral("Three"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());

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
        PlacementMap map(nullptr, nullptr, service.socketPath());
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
        PlacementMap map(nullptr, nullptr, service.socketPath());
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
        service.assignmentsChanged();
        QTRY_COMPARE(screen->modeFault(), QString());
        // Another activity.
        QVERIFY(choose(QStringLiteral("activity_off")));
        QCOMPARE(service.modeChoices.constLast(), (QVariantList{QStringLiteral("DP-1"), 2, work, 2, QString()}));
        service.switchActivity(QStringLiteral("home"));
        QTRY_COMPARE(screen->modeFault(), QString());
        // The mode came on in another way.
        QVERIFY(choose(QStringLiteral("mode_off")));
        service.dp1Mode = 2;
        service.assignmentsChanged();
        QTRY_COMPARE(screen->modeFault(), QString());
        service.dp1Mode = 1;
        service.assignmentsChanged();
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
        service.switchActivity(work);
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
        service.switchActivity(QString());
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
            return windowJson(windowId, QStringLiteral("DP-1"), 1, zones);
        };
        const QString first = QStringLiteral("zone-1");
        const QString second = QStringLiteral("zone-2");
        service.windows = {entry(QStringLiteral("wide"), {second, first}), entry(QStringLiteral("left"), {first}),
                           entry(QStringLiteral("right"), {second})};
        QVERIFY(service.publish());
        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());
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
        service.put(entry(wide, {second}));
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
        PlacementMap map(&workspaces, nullptr, service.socketPath());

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
        service.assignmentsChanged();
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
        service.assignmentsChanged();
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
        service.assignmentsChanged();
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

        PlacementMap map(nullptr, nullptr, service.socketPath());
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

    void windowIconNameOverridesMergeWithHostLabelsAndSurviveTitleUpdates()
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
        service.windows = {labelled(windowJson(QStringLiteral("org.example.editor|view-1"), QStringLiteral("DP-1"), 1,
                                               {}, QStringLiteral("tiled")),
                                    QStringLiteral("org.example.editor"), QStringLiteral("Initial Title"))};
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        map.setWindowIconName(QStringLiteral("org.example.editor|view-1"), QStringLiteral("accessories-text-editor"));
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Initial Title"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("appId")).toString(),
                 QStringLiteral("org.example.editor"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                 QStringLiteral("accessories-text-editor"));

        // A title change of the host updates title while preserving shell-supplied iconName.
        service.put(labelled(windowJson(QStringLiteral("org.example.editor|view-1"), QStringLiteral("DP-1"), 1, {},
                                        QStringLiteral("tiled")),
                             QStringLiteral("org.example.editor"), QStringLiteral("Updated Title")));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Updated Title"));
        QCOMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                 QStringLiteral("accessories-text-editor"));
    }

    void anIconOverrideIsClearedByAnEmptyName()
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
        service.windows = {labelled(windowJson(QStringLiteral("org.example.editor|view-2"), QStringLiteral("DP-1"), 1,
                                               {}, QStringLiteral("tiled")),
                                    QStringLiteral("org.example.editor"), QStringLiteral("Host Title"))};
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Host Title"));
        map.setWindowMetadata(QStringLiteral("org.example.editor|view-2"), QStringLiteral("org.example.editor"),
                              QStringLiteral("Shell Title"));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Shell Title"));
        QVERIFY(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString().isEmpty());

        // An empty string clears the override.
        map.setWindowIconName(QStringLiteral("org.example.editor|view-2"), QStringLiteral("override-icon"));
        QTRY_COMPARE(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString(),
                     QStringLiteral("override-icon"));
        map.setWindowIconName(QStringLiteral("org.example.editor|view-2"), QString());
        QTRY_VERIFY(screen->cells().first().toMap().value(QStringLiteral("iconName")).toString().isEmpty());
    }

    /// The host leaves the titles out while the session is locked, and sends them after the unlock.
    void theTitlesComeBackAfterTheLock()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        const QJsonObject window = windowJson(QStringLiteral("a"), QStringLiteral("DP-1"));
        service.windows = {labelled(window, QStringLiteral("app"), QStringLiteral("Letter"))};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(QStringLiteral("DP-1"));
        const auto title = [live] {
            return live->windows().value(0).toMap().value(QStringLiteral("title")).toString();
        };
        QTRY_COMPARE(title(), QStringLiteral("Letter"));
        service.put(labelled(window, QStringLiteral("app"), QString()));
        QTRY_VERIFY(title().isEmpty());
        QCOMPARE(live->windows().size(), 1);
        service.put(labelled(window, QStringLiteral("app"), QStringLiteral("Letter")));
        QTRY_COMPARE(title(), QStringLiteral("Letter"));
    }

    /// The map connects to a host that starts later, and reads everything again after a restart.
    void aRestartOfTheHostIsReadAgain()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = QStringLiteral(
            R"({"zones":[{"id":"zone-1","zoneNumber":1,"relativeGeometry":{"x":0,"y":0,"width":1,"height":1}}]})");
        service.windows = {windowJson(QStringLiteral("old"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-1")})};
        service.windows[0].insert(QStringLiteral("urgent"), true);
        PlacementMap map(nullptr, nullptr, service.socketPath());
        QSignalSpy available(&map, &PlacementMap::availableChanged);
        auto* live = map.forScreen(QStringLiteral("DP-1"));
        QVERIFY(!map.isAvailable());
        QVERIFY(service.publish());
        const auto windowId = [live] {
            return live->cells().value(0).toMap().value(QStringLiteral("windowId")).toString();
        };
        QTRY_COMPARE(windowId(), QStringLiteral("old"));
        QTRY_VERIFY(live->isUrgent());
        QVERIFY(map.isAvailable());

        service.withdraw();
        QTRY_VERIFY(!map.isAvailable());
        QTRY_VERIFY(live->cells().isEmpty());
        QCOMPARE(live->mode(), int(PlacementMapScreen::None));
        QVERIFY(live->windows().isEmpty());
        QVERIFY(!live->isUrgent());
        QVERIFY(map.windowMetadata().isEmpty());

        service.windows = {windowJson(QStringLiteral("new"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-1")})};
        QVERIFY(service.publish());
        QTRY_COMPARE(windowId(), QStringLiteral("new"));
        QCOMPARE(live->windows().size(), 1);
        QVERIFY(!live->isUrgent());
        QCOMPARE(available.size(), 3);
    }

    /// A new version of the layout is read, and another layout is not. A zone in device pixels uses the scale of the
    /// host.
    void aChangedLayoutIsReadAgain()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 500));
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 500));
        service.pixelSizes.insert(QStringLiteral("DP-1"), QSize(1250, 625));
        const auto layout = [](int width) {
            return QStringLiteral(R"({"fixedGeometryInDevicePixels":true,"zones":[{"id":"z","zoneNumber":1,)"
                                  R"("geometryMode":1,"fixedGeometry":{"x":0,"y":0,"width":%1,"height":625}}]})")
                .arg(width);
        };
        service.snappingLayoutJson = layout(625);
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(QStringLiteral("DP-1"));
        const auto width = [live] {
            return live->cells().value(0).toMap().value(QStringLiteral("w")).toDouble();
        };
        QTRY_COMPARE(width(), 0.5);

        service.snappingLayoutJson = layout(250);
        const int reads = service.layoutReads;
        service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{QStringLiteral("layout-2")}}});
        QTest::qWait(50);
        QCOMPARE(service.layoutReads, reads);
        service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{QStringLiteral("layout-1")}}});
        QTRY_COMPARE(width(), 0.2);

        // Another scale needs no new read.
        const int readsNow = service.layoutReads;
        service.pixelSizes.insert(QStringLiteral("DP-1"), QSize(1000, 500));
        service.send("screens", "changed", {});
        QTRY_COMPARE(width(), 0.25);
        QCOMPARE(service.layoutReads, readsNow);
    }

    /// The tiles and the strip follow their events, with the focus of the engine.
    void theTilesAndTheStripFollowTheirEvents()
    {
        PlacementService service;
        const QString first = QStringLiteral("DP-1");
        const QString second = QStringLiteral("DP-2");
        service.dp2Mode = PlacementMapScreen::Scrolling;
        service.availableGeometries.insert(first, QRect(0, 0, 100, 100));
        service.tilesByScreen.insert(first, {tileJson(QStringLiteral("a"), QRect(0, 0, 100, 100), true)});
        const auto model = [](int active) {
            return QStringLiteral(
                       R"({"axis":0,"viewOffsetPx":0,"viewportPx":200,"stripExtentPx":200,"activeColumn":%1,)"
                       R"("columns":[{"index":0,"stripPosPx":0,"extentPx":100,"tiles":[{"windowId":"c"}]},)"
                       R"({"index":1,"stripPosPx":100,"extentPx":100,"tiles":[{"windowId":"d"}]}]})")
                .arg(active);
        };
        service.stripModelJson = model(0);
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* tiled = map.forScreen(first);
        auto* strip = map.forScreen(second);
        QTRY_COMPARE(tiled->focusedCellId(), QStringLiteral("a"));
        QTRY_COMPARE(strip->focusedCellId(), QStringLiteral("c"));

        service.tilesByScreen.insert(first,
                                     {tileJson(QStringLiteral("a"), QRect(0, 0, 50, 100)),
                                      tileJson(QStringLiteral("b"), QRect(50, 0, 50, 100), true)});
        service.send("placement", "tilesChanged", {{QStringLiteral("screen"), first}});
        QTRY_COMPARE(tiled->cells().size(), 2);
        QCOMPARE(tiled->focusedCellId(), QStringLiteral("b"));

        service.stripModelJson = model(1);
        service.send("strip", "changed", {{QStringLiteral("screen"), second}});
        QTRY_COMPARE(strip->focusedCellId(), QStringLiteral("d"));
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

        const auto tiled = [](const char* windowId, const char* screen) {
            return windowJson(QString::fromLatin1(windowId), QString::fromLatin1(screen), 2, {},
                              QStringLiteral("tiled"));
        };
        service.windows = {tiled("tile-master", "DP-1"),    tiled("tile-stack-top", "DP-1"),
                           tiled("tile-stack-bot", "DP-1"), tiled("scroll-vis-1", "DP-2"),
                           tiled("scroll-vis-2", "DP-2"),   tiled("scroll-off-r", "DP-2")};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());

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
        service.tilesByScreen.insert(QStringLiteral("DP-1"),
                                     {tileJson(QStringLiteral("active-w"), QRect(0, 0, 250, 500))});
        service.snappingLayoutJson = QStringLiteral(R"({"zones":[
            {"id":"zone-1","zoneNumber":1,"name":"Left","relativeGeometry":{"x":0,"y":0,"width":0.5,"height":1}},
            {"id":"zone-2","zoneNumber":2,"name":"Right","relativeGeometry":{"x":0.5,"y":0,"width":0.5,"height":1}}
        ]})");
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Tiling);
        service.desktopModes.insert({QStringLiteral("DP-1"), 3}, PlacementMapScreen::Snapping);

        const QString tiled = QStringLiteral("tiled");
        const QString output = QStringLiteral("DP-1");
        service.windows = {windowJson(QStringLiteral("partial-valid"), output, 2, {}, tiled),
                           windowJson(QStringLiteral("partial-zero"), output, 2, {}, tiled),
                           windowJson(QStringLiteral("partial-missing"), output, 2, {}, tiled),
                           windowJson(QStringLiteral("snap-w"), output, 3, {QStringLiteral("zone-1")})};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QStringLiteral("Three"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());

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

        // Active tiling desktop still uses the tiles of the engine (0.25, not 0.9), with 0 changed() churn.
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

    void inactiveDesktopFallsBackToScreenGeometryAndPreservesFrameAcrossHostLabelsAndGeometryRefresh()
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
        const QJsonObject window =
            windowJson(QStringLiteral("neg-w"), QStringLiteral("DP-1"), 2, {}, QStringLiteral("tiled"));
        service.windows = {labelled(window, QStringLiteral("org.example.app"), QStringLiteral("Initial Title"))};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QStringLiteral("One"), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QStringLiteral("Two"), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());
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

        // The labels of the host leave the frame geometry as it is.
        QTRY_COMPARE(inactive->cells()[0].toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Initial Title"));
        QVERIFY(qFuzzyCompare(inactive->cells()[0].toMap().value(QStringLiteral("w")).toDouble(), 0.5));
        service.put(labelled(window, QStringLiteral("org.example.app"), QStringLiteral("Updated Title")));
        QTRY_COMPARE(inactive->cells()[0].toMap().value(QStringLiteral("title")).toString(),
                     QStringLiteral("Updated Title"));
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
        const QString screen = QStringLiteral("DP-1");
        const QString a = QStringLiteral("a");
        const QString b = QStringLiteral("b");
        const QString c = QStringLiteral("c");
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(a, screen), windowJson(b, screen)};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(screen);
        QTRY_COMPARE(windowIds(live), (QStringList{a, b}));
        QTRY_COMPARE(live->cells().size(), 2);
        QVERIFY(live->isOccupied());
        QVERIFY(!isOccupied(live, 0));
        QVERIFY(!isOccupied(live, 1));

        service.put(windowJson(a, screen, 1, {QStringLiteral("zone-1")}));
        QTRY_VERIFY(isOccupied(live, 0));
        QCOMPARE(windowIds(live), (QStringList{a, b}));
        service.remove(b);
        QTRY_COMPARE(windowIds(live), QStringList{a});
        service.put(windowJson(c, screen));
        QTRY_COMPARE(windowIds(live), (QStringList{a, c}));
        service.put(windowJson(a, screen));
        QTRY_VERIFY(!isOccupied(live, 0));
        QCOMPARE(windowIds(live), (QStringList{a, c}));

        // The map tells of a window that needs attention, also when it is in no zone.
        QVERIFY(!live->isUrgent());
        service.put(with(windowJson(c, screen), QStringLiteral("urgent"), true));
        QTRY_VERIFY(live->isUrgent());
        service.put(windowJson(c, screen));
        QTRY_VERIFY(!live->isUrgent());

        // A closed window that needed attention is not in the set.
        service.put(with(windowJson(c, screen), QStringLiteral("urgent"), true));
        QTRY_VERIFY(map.urgentWindows().contains(c));
        service.remove(c);
        QTRY_VERIFY(map.urgentWindows().isEmpty());
        QVERIFY(!map.windowMetadata().contains(c));
    }

    /// With placement off, the desktop still has its windows. The map tells them with no place.
    void aMapWithNoModeHasTheWindowsOfItsDesktop()
    {
        const QString screen = QStringLiteral("DP-1");
        const QString a = QStringLiteral("a");
        const QString b = QStringLiteral("b");
        const QString c = QStringLiteral("c");
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::None;
        service.snappingLayoutJson = twoZones();
        // The host can still know the zone that a window had.
        service.windows = {windowJson(a, screen, 1, {QStringLiteral("zone-1")}), windowJson(b, screen)};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(screen);
        QTRY_COMPARE(windowIds(live), (QStringList{a, b}));
        QCOMPARE(live->mode(), int(PlacementMapScreen::None));
        QVERIFY(live->cells().isEmpty());
        QVERIFY(live->isOccupied());
        for (const QVariant& window : live->windows()) {
            QCOMPARE(window.toMap().value(QStringLiteral("w")).toReal(), 0.0);
            QVERIFY(window.toMap().value(QStringLiteral("zoneIds")).toStringList().isEmpty());
        }
        service.remove(a);
        service.put(windowJson(c, screen));
        QTRY_COMPARE(windowIds(live), (QStringList{b, c}));

        // The host starts again with another mode. The map shows no windows without a place before it knows the mode.
        service.dp1Mode = PlacementMapScreen::Snapping;
        bool shownWithNoMode = false;
        connect(live, &PlacementMapScreen::windowsChanged, this, [live, &shownWithNoMode] {
            shownWithNoMode |= live->mode() == PlacementMapScreen::None && !live->windows().isEmpty();
        });
        service.withdraw();
        QTRY_VERIFY(live->windows().isEmpty());
        QVERIFY(service.publish());
        QTRY_COMPARE(windowIds(live), (QStringList{b, c}));
        QCOMPARE(live->mode(), int(PlacementMapScreen::Snapping));
        QVERIFY(!shownWithNoMode);
        disconnect(live, &PlacementMapScreen::windowsChanged, this, nullptr);

        // The user turns placement off. The windows stay, and the map is never empty.
        bool shownEmpty = false;
        connect(live, &PlacementMapScreen::windowsChanged, this, [live, &shownEmpty] {
            shownEmpty |= live->windows().isEmpty();
        });
        service.dp1Mode = PlacementMapScreen::None;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::None));
        QTRY_VERIFY(live->cells().isEmpty());
        QCOMPARE(windowIds(live), (QStringList{b, c}));
        QVERIFY(!shownEmpty);
        disconnect(live, &PlacementMapScreen::windowsChanged, this, nullptr);

        // The windows of the strip or of the tiles do not come from the table.
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QTRY_VERIFY(live->windows().isEmpty());
        service.put(windowJson(a, screen));
        QTest::qWait(50);
        QVERIFY(live->windows().isEmpty());
    }

    /// The live map has the windows of the current desktop only: not those that are in a zone of
    /// the same screen on another desktop, and after a desktop switch not those of the old desktop.
    void aSnappingMapHasTheWindowsOfItsDesktop()
    {
        const QString screen = QStringLiteral("DP-1");
        const QStringList left{QStringLiteral("zone-1")};
        const QStringList right{QStringLiteral("zone-2")};
        const QString first = QStringLiteral("first");
        const QString second = QStringLiteral("second");
        const QString free = QStringLiteral("free");
        const QString everywhere = QStringLiteral("everywhere");
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(first, screen, 1, left), windowJson(second, screen, 2, right),
                           windowJson(free, screen, 1)};
        QVERIFY(service.publish());
        FakeWorkspaceBackend backend;
        backend.entries = {WorkspaceEntry{QStringLiteral("d1"), QString(), true, false},
                           WorkspaceEntry{QStringLiteral("d2"), QString(), false, false},
                           WorkspaceEntry{QStringLiteral("d3"), QString(), false, false}};
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());
        auto* live = map.forScreen(screen);
        QTRY_COMPARE(live->cells().size(), 2);
        QCOMPARE(windowIds(live), (QStringList{first, free}));
        QVERIFY(isOccupied(live, 0));
        QVERIFY(!isOccupied(live, 1));

        // A window of the other desktop goes to a zone of the same screen.
        QSignalSpy cellsChanged(live, &PlacementMapScreen::cellsChanged);
        service.put(windowJson(second, screen, 2, left));
        QTRY_COMPARE(map.windowMetadata().size(), 3);
        QTest::qWait(50);
        QCOMPARE(cellsChanged.size(), 0);
        QCOMPARE(windowIds(live), (QStringList{first, free}));

        // The windows keep their order, and a window that goes to another screen leaves.
        service.put(windowJson(everywhere, screen, 0));
        QTRY_COMPARE(windowIds(live), (QStringList{first, free, everywhere}));
        service.put(labelled(windowJson(free, screen, 1), QStringLiteral("app"), QStringLiteral("New")));
        QTest::qWait(50);
        QCOMPARE(windowIds(live), (QStringList{first, free, everywhere}));
        service.put(windowJson(free, QStringLiteral("DP-2"), 1));
        QTRY_COMPARE(windowIds(live), (QStringList{first, everywhere}));

        // The desktop changes, and the layout is the same.
        const int reads = service.layoutReads;
        service.virtualDesktop = 2;
        service.assignmentsChanged();
        QTRY_COMPARE(windowIds(live), (QStringList{second, everywhere}));
        QCOMPARE(service.layoutReads, reads);

        // A window on some of the desktops.
        service.put(with(windowJson(first, screen, 1, right), QStringLiteral("desktops"), QJsonArray{1, 3}));
        auto* third = map.forScreenDesktop(screen, 2);
        QTRY_COMPARE(windowIds(third), (QStringList{first, everywhere}));
        QVERIFY(!windowIds(live).contains(first));
    }

    /// The window that went to a zone last is on top there, and a new title does not change that.
    void theLastWindowOfAZoneIsOnTop()
    {
        const QString screen = QStringLiteral("DP-1");
        const QStringList zone{QStringLiteral("zone-1")};
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(QStringLiteral("a"), screen, 1, zone),
                           windowJson(QStringLiteral("b"), screen, 1, zone)};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(screen);
        const auto top = [live] {
            return live->cells().value(0).toMap().value(QStringLiteral("windowId")).toString();
        };
        QTRY_COMPARE(top(), QStringLiteral("b"));
        service.put(
            labelled(windowJson(QStringLiteral("a"), screen, 1, zone), QStringLiteral("app"), QStringLiteral("New")));
        QTRY_COMPARE(map.windowMetadata().value(QStringLiteral("a")).title, QStringLiteral("New"));
        QTest::qWait(20);
        QCOMPARE(top(), QStringLiteral("b"));
        service.put(windowJson(QStringLiteral("a"), screen, 1, {QStringLiteral("zone-2")}));
        service.put(windowJson(QStringLiteral("a"), screen, 1, zone));
        QTRY_COMPARE(top(), QStringLiteral("a"));
    }

    /// A screen with zones shows the focus of the shell's snapshot, or the one of the host without it.
    void aSnappingMapShowsTheFocusOfTheShellOrOfTheHost()
    {
        const QString screen = QStringLiteral("DP-1");
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.availableGeometries.insert(screen, QRect(0, 0, 1920, 1080));
        service.focusedWindow = QStringLiteral("app|b");
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(QStringLiteral("app|a"), screen, 1, {QStringLiteral("zone-1")}),
                           windowJson(QStringLiteral("app|b"), screen, 1, {QStringLiteral("zone-2")}),
                           windowJson(QStringLiteral("app|free"), screen)};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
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
        // A shell gives each window under more than one id, and the host knows only one of them.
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
        QTRY_COMPARE(live->cells().size(), 2);
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|b")});
        service.focus(QStringLiteral("app|a"));
        QTRY_COMPARE(focusedOf(live->cells()), QStringList{QStringLiteral("app|a")});

        // The snapshot of the shell comes first.
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("b")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|b")});
        QCOMPARE(focusedOf(live->cells()), QStringList{QStringLiteral("app|b")});
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("free")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|free")});
        QCOMPARE(focusedOf(live->cells()), QStringList());

        // The app id of `a` changed after the host saw the window.
        map.setWindowMetadataSnapshot(
            {QVariantMap{{QStringLiteral("windowId"), QStringLiteral("new|a")}, {QStringLiteral("focused"), true}},
             QVariantMap{{QStringLiteral("windowId"), QStringLiteral("a")}, {QStringLiteral("focused"), true}}});
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|a")});
        map.setWindowMetadataSnapshot(snapshot(QString()));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList());

        // A tiling screen has the focus of its engine, and not the one of the shell.
        map.setWindowMetadataSnapshot(snapshot(QStringLiteral("a")));
        QTRY_COMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|a")});
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.tilesByScreen.insert(screen,
                                     {tileJson(QStringLiteral("app|a"), QRect(0, 0, 960, 1080)),
                                      tileJson(QStringLiteral("app|b"), QRect(960, 0, 960, 1080), true)});
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QTRY_COMPARE(live->windows().size(), 2);
        QCOMPARE(focusedOf(live->windows()), QStringList{QStringLiteral("app|b")});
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
        const QString state = QStringLiteral("floating");
        service.windows = {windowJson(QStringLiteral("floating-w"), QStringLiteral("DP-1"), 2, {}, state),
                           windowJson(QStringLiteral("other-w"), QStringLiteral("DP-1"), 4, {}, state)};
        // Desktop 4 has a window and no layout mode.
        service.desktopModes.insert({QStringLiteral("DP-1"), 4}, PlacementMapScreen::None);
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QString(), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QString(), false, false},
            WorkspaceEntry{QStringLiteral("d3"), QString(), false, false},
            WorkspaceEntry{QStringLiteral("d4"), QString(), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());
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
