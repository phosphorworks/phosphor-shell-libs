// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorIpc/IpcCallContext.h>
#include <PhosphorIpc/IpcPendingReply.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorShell/PlacementMap.h>
#include <PhosphorShell/Workspaces.h>

#include "workspacebackend_p.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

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
    /// The reads of the modes, with states() or resolve().
    int modeReads = 0;
    /// Each action as `function argument argument`.
    QStringList actions;
    bool failNextDropProxy = false;
    /// The reads of a layout and of a mode end with a timeout.
    bool isBusy = false;
    /// The number of the only read of a layout that ends with a timeout.
    int lostLayoutRead = 0;
    /// The answer to placement.windows() waits in windowsReply.
    bool deferWindows = false;
    std::optional<PhosphorIpc::IpcPendingReply> windowsReply;
    /// Runs one time, before the answer to a read of a layout.
    std::function<void()> onLayoutRead;
    QString layoutId = QStringLiteral("layout-1");
    QString algorithmId = QStringLiteral("grid");
    /// The algorithm that tiles when `algorithmId` is empty.
    QString activeAlgorithmId;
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
    /// The IDs of the outputs whose ID is not their name.
    QHash<QString, QString> screenIds;
    /// A monitor in parts is no screen for `assignments`.
    QStringList splitScreens;
    /// The arguments of each choice of a mode.
    QList<QJsonArray> modeChoices;
    bool deferModeChoices = false;
    std::vector<std::pair<PhosphorIpc::IpcPendingReply, std::optional<QString>>> deferredModeReplies;
    /// The reason of a refusal, empty for a choice that works, or nothing for an error without a reason.
    std::optional<QString> modeFault = QString();
    /// Optional `modes` IPC target state (off by default to exercise legacy hosts).
    bool publishModesTarget = false;
    QJsonArray modeDescriptors;
    QHash<QString, QJsonObject> modeStateByKey;
    QJsonArray statusModes;
    QJsonObject statusActiveModeByScreen;
    QList<QJsonArray> setScreenModeCalls;
    QList<QJsonArray> invokeModeCalls;
    /// Optional error code + detail for `modes.setScreenMode`.
    QString setScreenModeErrorCode;
    QString setScreenModeErrorReason;

    QJsonArray windowList() const
    {
        QJsonArray list;
        for (const QJsonObject& window : windows) {
            list.append(window);
        }
        return list;
    }
    void did(const char* function, const QJsonArray& args)
    {
        QStringList parts{QString::fromLatin1(function)};
        for (const QJsonValue& arg : args) {
            parts.append(arg.isObject()
                             ? QString::fromUtf8(QJsonDocument(arg.toObject()).toJson(QJsonDocument::Compact))
                             : arg.toVariant().toString());
        }
        actions.append(parts.join(QLatin1Char(' ')));
    }
    QString idOf(const QString& output) const
    {
        return screenIds.value(output, output);
    }
    QString algorithmInUse() const
    {
        return algorithmId.isEmpty() ? activeAlgorithmId : algorithmId;
    }
    int modeOf(const QString& screen) const
    {
        return screen == QLatin1String("DP-2") ? dp2Mode : dp1Mode;
    }
};

void answerModeChoice(PhosphorIpc::IpcPendingReply& reply, const std::optional<QString>& fault)
{
    if (!fault) {
        reply.fail(QStringLiteral("SESSION_LOCKED"), QStringLiteral("no reason"));
    } else if (*fault == QLatin1String("wrong_value")) {
        reply.fail(QStringLiteral("INVALID_ARG"), QStringLiteral("no such mode"));
    } else if (!fault->isEmpty()) {
        reply.fail(QStringLiteral("REFUSED"), QStringLiteral("refused"), {{QStringLiteral("reason"), *fault}});
    } else {
        reply.finish(QJsonObject());
    }
}

class PlacementTargetFake : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    explicit PlacementTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonObject status()
    {
        QJsonObject obj{{QStringLiteral("focusedWindow"), m_host->focusedWindow}};
        if (!m_host->statusModes.isEmpty()) {
            obj.insert(QStringLiteral("modes"), m_host->statusModes);
        }
        if (!m_host->statusActiveModeByScreen.isEmpty()) {
            obj.insert(QStringLiteral("activeModeByScreen"), m_host->statusActiveModeByScreen);
        }
        return obj;
    }
    Q_INVOKABLE QJsonArray windows()
    {
        if (m_host->deferWindows) {
            m_host->windowsReply = deferReply();
            return {};
        }
        return m_host->windowList();
    }
    Q_INVOKABLE QJsonArray tiles(const QString& screen)
    {
        return m_host->tilesByScreen.value(screen);
    }
    Q_INVOKABLE void activate(const QString& windowId)
    {
        m_host->did("activate", {windowId});
    }
    Q_INVOKABLE void setFloating(const QString& windowId, bool floating)
    {
        m_host->did("setFloating", {windowId, floating});
    }
    Q_INVOKABLE void toggleFloating(const QString& windowId)
    {
        m_host->did("toggleFloating", {windowId});
    }
    Q_INVOKABLE void moveToZone(const QString& windowId, const QVariant& zone, const QString& screen)
    {
        m_host->did("moveToZone", {windowId, zone.toString(), screen});
    }
    Q_INVOKABLE void moveToDesktop(const QString& windowId, int desktop)
    {
        m_host->did("moveToDesktop", {windowId, desktop});
    }
    Q_INVOKABLE void swap(const QString& windowId, const QString& otherWindowId)
    {
        m_host->did("swap", {windowId, otherWindowId});
    }
    Q_INVOKABLE void promote(const QString& windowId)
    {
        m_host->did("promote", {windowId});
    }
    Q_INVOKABLE void focusDirection(const QString& direction, const QString& screen)
    {
        m_host->did("focusDirection", {direction, screen});
    }
    Q_INVOKABLE void snapAll(const QString& screen)
    {
        m_host->did("snapAll", {screen});
    }
    Q_INVOKABLE void retile(const QString& screen)
    {
        m_host->did("retile", {screen});
    }
    Q_INVOKABLE void setDropProxy(const QString& screen, const QJsonObject& proxy)
    {
        m_host->did("setDropProxy", {screen, proxy});
        if (std::exchange(m_host->failNextDropProxy, false)) {
            sendErrorReply(QStringLiteral("ACCESS_DENIED"), QStringLiteral("another client has it"));
        }
    }
    Q_INVOKABLE void clearDropProxy(const QString& screen)
    {
        m_host->did("clearDropProxy", {screen});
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
                {QStringLiteral("screen"), m_host->idOf(screen)},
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

class AssignmentsTargetFake : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    explicit AssignmentsTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonArray states()
    {
        ++m_host->modeReads;
        QJsonArray list;
        for (const QString& screen : kScreens) {
            if (m_host->splitScreens.contains(screen)) {
                continue;
            }
            list.append(QJsonObject{{QStringLiteral("screen"), m_host->idOf(screen)},
                                    {QStringLiteral("mode"), modeName(m_host->modeOf(screen))},
                                    {QStringLiteral("desktop"), m_host->virtualDesktop},
                                    {QStringLiteral("activity"), m_host->activity},
                                    {QStringLiteral("layoutId"), m_host->layoutId},
                                    {QStringLiteral("algorithmId"), m_host->algorithmId},
                                    {QStringLiteral("activeAlgorithmId"), m_host->algorithmInUse()},
                                    {QStringLiteral("scrollingTemplateId"), QStringLiteral("layout-2")},
                                    {QStringLiteral("layoutsAvailable"), m_host->layoutsAvailable}});
        }
        return list;
    }
    Q_INVOKABLE void choose(const QString& screen, int desktop, const QString& activity, const QString& mode,
                            const QString& layout)
    {
        m_host->modeChoices.append({screen, desktop, activity, mode, layout});
        PhosphorIpc::IpcPendingReply reply = deferReply();
        if (m_host->deferModeChoices) {
            m_host->deferredModeReplies.emplace_back(std::move(reply), m_host->modeFault);
        } else {
            answerModeChoice(reply, m_host->modeFault);
        }
    }
    Q_INVOKABLE QJsonObject resolve(const QString& screen, int desktop)
    {
        ++m_host->modeReads;
        if (m_host->isBusy) {
            sendErrorReply(QStringLiteral("TIMEOUT"), QStringLiteral("no answer in time"));
            return {};
        }
        if (m_host->splitScreens.contains(screen)) {
            sendErrorReply(QStringLiteral("NO_SCREEN"), QStringLiteral("no such screen"));
            return {};
        }
        const int mode = m_host->desktopModes.value({screen, desktop}, m_host->modeOf(screen));
        // The mode of the assignment stays when the placement is off.
        const bool isOff = mode == PlacementMapScreen::None;
        return {{QStringLiteral("screen"), screen},
                {QStringLiteral("desktop"), desktop},
                {QStringLiteral("mode"), modeName(isOff ? int(PlacementMapScreen::Tiling) : mode)},
                {QStringLiteral("layout"),
                 mode != PlacementMapScreen::Tiling       ? QStringLiteral("layout-1")
                     : m_host->algorithmInUse().isEmpty() ? QStringLiteral("none")
                                                          : QStringLiteral("autotile:") + m_host->algorithmInUse()},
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
        if (const auto run = std::exchange(m_host->onLayoutRead, {})) {
            run();
        }
        if (m_host->isBusy || m_host->layoutReads == m_host->lostLayoutRead) {
            sendErrorReply(QStringLiteral("TIMEOUT"), QStringLiteral("no answer in time"));
            return {};
        }
        if ((id != QLatin1String("layout-1") && id != m_host->layoutId) || m_host->snappingLayoutJson.isEmpty()) {
            sendErrorReply(QStringLiteral("NO_LAYOUT"), QStringLiteral("no layout"));
            return {};
        }
        return QJsonDocument::fromJson(m_host->snappingLayoutJson.toUtf8()).object();
    }
    Q_INVOKABLE QJsonArray list(const QString& kind)
    {
        const bool isAlgorithm = kind == QLatin1String("algorithm");
        const auto layout = [&kind](const QString& id, const QString& name) {
            return QJsonObject{{QStringLiteral("id"), id},
                               {QStringLiteral("name"), name},
                               {QStringLiteral("kind"), kind}};
        };
        return {
            layout(isAlgorithm ? QStringLiteral("autotile:bsp") : QStringLiteral("layout-1"), QStringLiteral("One")),
            layout(isAlgorithm ? QStringLiteral("autotile:grid") : QStringLiteral("layout-2"), QStringLiteral("Two"))};
    }
    Q_INVOKABLE void edit(const QString& id, const QString& screen)
    {
        m_host->did("edit", {id, screen});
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
    Q_INVOKABLE void focus(int column, const QString& screen)
    {
        m_host->did("focus", {column, screen});
    }
    Q_INVOKABLE void moveColumn(int from, int to, const QString& screen)
    {
        m_host->did("moveColumn", {from, to, screen});
    }
    Q_INVOKABLE void moveToTab(const QString& windowId, int column)
    {
        m_host->did("moveToTab", {windowId, column});
    }
    Q_INVOKABLE void scroll(int delta, const QString& screen)
    {
        m_host->did("scroll", {delta, screen});
    }
    Q_INVOKABLE void scrollPixels(int pixels, const QString& screen)
    {
        m_host->did("scrollPixels", {pixels, screen});
    }
    Q_INVOKABLE void toggleMaximizeColumn(const QString& windowId)
    {
        m_host->did("toggleMaximizeColumn", {windowId});
    }
Q_SIGNALS:
    void changed();

private:
    HostState* m_host;
};

class ModesTargetFake : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    explicit ModesTargetFake(HostState* host)
        : m_host(host)
    {
    }
    Q_INVOKABLE QJsonObject list()
    {
        return {{QStringLiteral("modes"), m_host->modeDescriptors},
                {QStringLiteral("fallbackModeId"), QStringLiteral("snapping")},
                {QStringLiteral("hostCapabilities"), QJsonArray{}},
                {QStringLiteral("rejectedPlugins"), QJsonArray{}}};
    }
    Q_INVOKABLE QJsonObject state(const QString& screen, const QString& modeId)
    {
        const QString key = screen + QLatin1Char('|') + modeId;
        if (m_host->modeStateByKey.contains(key)) {
            return m_host->modeStateByKey.value(key);
        }
        return {{QStringLiteral("modeId"), modeId},
                {QStringLiteral("screen"), screen},
                {QStringLiteral("active"), true},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("state"), QJsonObject{}},
                {QStringLiteral("presets"), QJsonArray{}},
                {QStringLiteral("overviewActions"), QJsonArray{}}};
    }
    Q_INVOKABLE QJsonObject invoke(const QString& actionId, const QJsonObject& params, const QString& modeId,
                                   const QString& screen)
    {
        m_host->invokeModeCalls.append({actionId, params, modeId, screen});
        return {{QStringLiteral("modeId"), modeId},
                {QStringLiteral("actionId"), actionId},
                {QStringLiteral("screen"), screen},
                {QStringLiteral("handled"), true},
                {QStringLiteral("result"), QJsonObject{{QStringLiteral("handled"), true}}}};
    }
    Q_INVOKABLE QJsonObject setScreenMode(const QString& screen, const QString& modeId, int desktop,
                                          const QString& activity, bool sessionOnly)
    {
        m_host->setScreenModeCalls.append({screen, modeId, desktop, activity, sessionOnly});
        if (!m_host->setScreenModeErrorCode.isEmpty()) {
            QJsonObject detail;
            if (!m_host->setScreenModeErrorReason.isEmpty()) {
                detail.insert(QStringLiteral("reason"), m_host->setScreenModeErrorReason);
            }
            sendErrorReply(m_host->setScreenModeErrorCode, QStringLiteral("refused"), detail);
            return {};
        }
        return {{QStringLiteral("screen"), screen},       {QStringLiteral("desktop"), desktop},
                {QStringLiteral("activity"), activity},   {QStringLiteral("modeId"), modeId},
                {QStringLiteral("activeModeId"), modeId}, {QStringLiteral("sessionOnly"), sessionOnly}};
    }
Q_SIGNALS:
    void changed();
    void stateChanged();

private:
    HostState* m_host;
};

/// A placement host with its socket.
class PlacementService : public HostState
{
public:
    QString socketPath() const
    {
        return directory.filePath(QStringLiteral("placement.sock"));
    }
    bool publish()
    {
        router = std::make_unique<PhosphorIpc::IpcRouter>();
        const bool base = router->registerTarget(QStringLiteral("placement"), &placement)
            && router->registerTarget(QStringLiteral("screens"), &screens)
            && router->registerTarget(QStringLiteral("assignments"), &assignments)
            && router->registerTarget(QStringLiteral("layouts"), &layouts)
            && router->registerTarget(QStringLiteral("strip"), &strip);
        if (!base) {
            return false;
        }
        if (publishModesTarget && !router->registerTarget(QStringLiteral("modes"), &modes)) {
            return false;
        }
        return router->start(socketPath());
    }
    void withdraw()
    {
        router.reset();
    }
    void send(const char* target, const char* event, const QJsonObject& change)
    {
        router->broadcastEvent(QString::fromLatin1(target), QString::fromLatin1(event), {change});
    }
    bool hasSubscribers(const char* target, const char* event) const
    {
        return router && router->hasSubscribers(QString::fromLatin1(target), QString::fromLatin1(event));
    }
    /// Sends @p change until the host ends the connection of a client that reads nothing. False when it never does.
    bool floodWindows(const QJsonObject& change)
    {
        const QString target = QStringLiteral("placement");
        const QString event = QStringLiteral("windowsChanged");
        for (int i = 0; i < 100 && router->hasSubscribers(target, event); ++i) {
            router->broadcastEvent(target, event, {change});
        }
        return !router->hasSubscribers(target, event);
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
        // The last choice first.
        std::vector<std::pair<PhosphorIpc::IpcPendingReply, std::optional<QString>>> replies;
        std::swap(replies, deferredModeReplies);
        for (auto& [reply, fault] : replies | std::views::reverse) {
            answerModeChoice(reply, fault);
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

private:
    QTemporaryDir directory;
    PlacementTargetFake placement{this};
    ScreensTargetFake screens{this};
    AssignmentsTargetFake assignments{this};
    LayoutsTargetFake layouts{this};
    StripTargetFake strip{this};
    ModesTargetFake modes{this};
    std::unique_ptr<PhosphorIpc::IpcRouter> router;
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
    // A second monitor of the same type gives the first one another ID while the host runs.
    void aNewScreenIdKeepsTheModeAndMovesTheDropProxy()
    {
        PlacementService service;
        const QString output = QStringLiteral("DP-1");
        const QString newId = QStringLiteral("DP-1/2");
        service.availableGeometries = {{output, QRect(0, 0, 1000, 500)}};
        service.screenGeometries = service.availableGeometries;
        service.tilesByScreen = {{output, {tileJson(QStringLiteral("before"), QRect(0, 0, 1000, 500))}},
                                 {newId, {tileJson(QStringLiteral("after"), QRect(0, 0, 1000, 500))}}};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(output);
        QTRY_COMPARE(windowIds(screen), QStringList{QStringLiteral("before")});
        screen->registerDropProxy(QRect(0, 0, 100, 50), {});
        QTRY_COMPARE(service.actions.size(), 1);
        service.actions.clear();
        QSignalSpy modes(screen, &PlacementMapScreen::modeChanged);

        service.screenIds = {{output, newId}};
        service.send("screens", "changed", {});
        QTRY_COMPARE(windowIds(screen), QStringList{QStringLiteral("after")});
        QCOMPARE(screen->screenId(), newId);
        QCOMPARE(modes.count(), 0);
        QCOMPARE(service.actions.size(), 2);
        QCOMPARE(service.actions.at(0), QStringLiteral("clearDropProxy DP-1"));
        QVERIFY(service.actions.at(1).startsWith(QStringLiteral("setDropProxy DP-1/2 ")));
    }

    void aPinnedMapOfAMonitorInPartsHasNoMode()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* pinned = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QTRY_COMPARE(pinned->cells().size(), 2);

        service.splitScreens = {QStringLiteral("DP-1")};
        service.assignmentsChanged();
        QTRY_COMPARE(pinned->mode(), int(PlacementMapScreen::None));
        QTRY_VERIFY(pinned->cells().isEmpty());
    }

    void settingsRefreshCapabilitiesOnEveryOutputAndOwnerLossClearsThem()
    {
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
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("moveToDesktop win-topmost 2")});
        service.actions.clear();

        // Offscreen scrolling window not in cells() still resolves through navigation windows.
        scrollScreen->moveToDesktop(QStringLiteral("w-offscreen"), 2);
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("moveToDesktop w-offscreen 3")});
        service.actions.clear();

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
        QCOMPARE(service.actions, QStringList());
    }

    /// The service decides about each choice, also with the placement off and with the mode that the map shows.
    void aChoiceOfAModeTellsWhyItIsRefused()
    {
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
        QCOMPARE(service.modeChoices.constLast(),
                 (QJsonArray{QStringLiteral("DP-2"), 1, QString(), modeName(1), QString()}));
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
                 (QJsonArray{QStringLiteral("DP-1"), 1, QString(), modeName(1), QStringLiteral("autotile:bsp")}));

        service.modeFault = QStringLiteral("wrong_value");
        screen->setPlacementMode(0);
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("wrong_value"));
        service.modeFault.reset();
        screen->setPlacementMode(0);
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("not_saved"));
        screen->clearModeFault();
        QCOMPARE(screen->modeFault(), QString());
        QCOMPARE(changes.count(), 8);
    }

    /// A refusal is about one desktop in one activity, and about the last choice.
    void aRefusalGoesWithItsDesktop()
    {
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
        QCOMPARE(service.modeChoices.constLast(),
                 (QJsonArray{QStringLiteral("DP-1"), 2, work, modeName(2), QString()}));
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
        const std::array kinds{std::tuple(QStringLiteral("layout"), 0, QString(), QStringLiteral("id")),
                               std::tuple(QStringLiteral("algorithm"), 1, work, QStringLiteral("autotile:id")),
                               std::tuple(QStringLiteral("template"), 2, work, QStringLiteral("id"))};
        for (const auto& [kind, mode, activity, wireId] : kinds) {
            const qsizetype before = service.modeChoices.size();
            screen->applyMenuChoice(kind, QStringLiteral("id"));
            QTRY_COMPARE(service.modeChoices.size(), before + 1);
            QCOMPARE(service.modeChoices.constLast(),
                     (QJsonArray{QStringLiteral("DP-1"), 2, activity, modeName(mode), wireId}));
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

    /// The desktop has the mode tiling but no algorithm. The map shows the text and the algorithms at the same time.
    /// The change can come before the answer, and a map can show one desktop only.
    void tilingWithoutAnAlgorithmListsTheAlgorithms_data()
    {
        QTest::addColumn<bool>("isPinned");
        QTest::addColumn<bool>("answersFirst");
        QTest::addColumn<int>("before");
        const int snapping = PlacementMapScreen::Snapping;
        const int off = PlacementMapScreen::None;
        QTest::newRow("answer, then change") << false << true << snapping;
        QTest::newRow("change, then answer") << false << false << snapping;
        QTest::newRow("off, answer, then change") << false << true << off;
        QTest::newRow("off, change, then answer") << false << false << off;
        QTest::newRow("one desktop, answer, then change") << true << true << snapping;
        QTest::newRow("one desktop, change, then answer") << true << false << snapping;
    }
    void tilingWithoutAnAlgorithmListsTheAlgorithms()
    {
        QFETCH(const bool, isPinned);
        QFETCH(const bool, answersFirst);
        QFETCH(const int, before);
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Scrolling;
        service.algorithmId = QString();
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* const screen =
            isPinned ? map.forScreenDesktop(QStringLiteral("DP-1"), 0) : map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Scrolling));
        const auto change = [&](int mode) {
            service.dp1Mode = mode;
            service.assignmentsChanged();
            return QTest::qWaitFor([&] {
                return screen->mode() == mode;
            });
        };
        const auto kind = [&] {
            const QVariantList menu = screen->menuModel();
            return menu.isEmpty() ? QString() : menu.first().toMap().value(QStringLiteral("kind")).toString();
        };
        QVERIFY(change(before));
        screen->refreshMenu();
        QTRY_COMPARE(kind(), before == PlacementMapScreen::None ? QString() : QStringLiteral("layout"));
        const auto answers = [&](const QString& fault) {
            return QTest::qWaitFor([&] {
                return screen->modeFault() == fault;
            });
        };
        // A refusal from before shows until the mode comes on.
        service.modeFault = QStringLiteral("screen_off");
        screen->setPlacementMode(PlacementMapScreen::Tiling);
        QVERIFY(answers(QStringLiteral("screen_off")));

        const QString fault = QStringLiteral("no_layout");
        service.modeFault = fault;
        service.deferModeChoices = true;
        const qsizetype choices = service.modeChoices.size();
        screen->setPlacementMode(PlacementMapScreen::Tiling);
        QTRY_COMPARE(service.modeChoices.size(), choices + 1);
        if (answersFirst) {
            service.flushDeferredModeChoices();
            QVERIFY(answers(fault));
            QVERIFY(change(PlacementMapScreen::Tiling));
        } else {
            QVERIFY(change(PlacementMapScreen::Tiling));
            service.flushDeferredModeChoices();
            QVERIFY(answers(fault));
        }
        service.deferModeChoices = false;
        QTRY_COMPARE(kind(), QStringLiteral("algorithm"));
        QCOMPARE(screen->modeFault(), fault);
        // The answers come in the order of the reads.
        const auto readsAgain = [&] {
            const int reads = service.modeReads;
            service.assignmentsChanged();
            return QTest::qWaitFor([&] {
                return service.modeReads > reads;
            });
        };
        // An event that changes nothing here keeps the text.
        QVERIFY(readsAgain());
        QTest::qWait(50);
        QCOMPARE(screen->modeFault(), fault);

        // The default algorithm comes on. The assignment still names none.
        service.activeAlgorithmId = QStringLiteral("grid");
        service.assignmentsChanged();
        QVERIFY(answers(QString()));

        // The text also goes with another mode.
        service.activeAlgorithmId = QString();
        QVERIFY(readsAgain());
        screen->setPlacementMode(PlacementMapScreen::Tiling);
        QVERIFY(answers(fault));
        QVERIFY(change(PlacementMapScreen::Scrolling));
        QVERIFY(answers(QString()));
    }

    /// The map of one desktop marks the algorithm that the desktop uses.
    void theMapOfOneDesktopMarksItsAlgorithm()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Tiling;
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* const screen = map.forScreenDesktop(QStringLiteral("DP-1"), 0);
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Tiling));
        screen->refreshMenu();
        QTRY_VERIFY(!screen->menuModel().isEmpty());
        QStringList current;
        const QVariantList menu = screen->menuModel();
        for (const QVariant& entry : menu) {
            if (entry.toMap().value(QStringLiteral("current")).toBool()) {
                current.append(entry.toMap().value(QStringLiteral("id")).toString());
            }
        }
        QCOMPARE(current, QStringList{QStringLiteral("grid")});
    }

    /// A window fills two zones, and another window is in front of it in each.
    void aSnappedWindowTellsAllOfItsZones()
    {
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

        const auto sent = [&service](const char* function) {
            return service.actions.filter(QRegularExpression(QLatin1Char('^') + QString::fromLatin1(function)));
        };

        // Pinned screens never register a drop proxy.
        pinned->registerDropProxy(miniRect, snapCells);
        QTest::qWait(40);
        QVERIFY(sent("setDropProxy").isEmpty());

        // Snapping mode registers and change-gates duplicate payloads.
        live->registerDropProxy(miniRect, snapCells);
        QTRY_COMPARE(sent("setDropProxy").size(), 1);
        QCOMPARE(
            sent("setDropProxy").constLast(),
            QStringLiteral(R"(setDropProxy DP-1 {"cells":[{"id":"zone-1","rect":[10,4,40,32]}],"rect":[10,4,80,32]})"));
        live->registerDropProxy(miniRect, snapCells);
        QTest::qWait(40);
        QCOMPARE(sent("setDropProxy").size(), 1);

        // Switching to Tiling keeps drop proxy support active without withdrawing.
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        QVERIFY(sent("clearDropProxy").isEmpty());

        const QVariantList tileCells = {
            QVariantMap{{QStringLiteral("id"), QStringLiteral("tile-1")},
                        {QStringLiteral("x"), 10},
                        {QStringLiteral("y"), 4},
                        {QStringLiteral("w"), 40},
                        {QStringLiteral("h"), 32}},
        };
        live->registerDropProxy(miniRect, tileCells);
        QTRY_COMPARE(sent("setDropProxy").size(), 2);
        QVERIFY(sent("setDropProxy").constLast().contains(QStringLiteral("tile-1")));

        // Switching to Scrolling keeps drop proxy support active and registers column cells.
        service.dp1Mode = PlacementMapScreen::Scrolling;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Scrolling));
        QVERIFY(sent("clearDropProxy").isEmpty());

        const QVariantList scrollCells = {
            QVariantMap{{QStringLiteral("id"), QStringLiteral("col-win-1")},
                        {QStringLiteral("x"), 10},
                        {QStringLiteral("y"), 4},
                        {QStringLiteral("w"), 40},
                        {QStringLiteral("h"), 32}},
        };
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_COMPARE(sent("setDropProxy").size(), 3);
        QVERIFY(sent("setDropProxy").constLast().contains(QStringLiteral("col-win-1")));

        // An empty rect withdraws the active registration.
        live->registerDropProxy(QRect(), {});
        QTRY_COMPARE(sent("clearDropProxy").size(), 1);
        QCOMPARE(sent("clearDropProxy").constLast(), QStringLiteral("clearDropProxy DP-1"));

        // After a refusal, the same picture goes again.
        service.failNextDropProxy = true;
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_VERIFY(!service.failNextDropProxy);
        QCOMPARE(sent("setDropProxy").size(), 4);
        QTest::qWait(30);
        live->registerDropProxy(miniRect, scrollCells);
        QTRY_COMPARE(sent("setDropProxy").size(), 5);

        // Leaving placement modes withdraws automatically.
        service.dp1Mode = PlacementMapScreen::None;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::None));
        QTRY_COMPARE(sent("clearDropProxy").size(), 2);
    }

    void tabCellMovesAWindowToAColumnAndGuards()
    {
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

        // Visible scrolling cell onto another column moves it there as a tab.
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-1"));
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("moveToTab w-vis-0a 1")});
        service.actions.clear();

        // Offscreen scrolling window resolves through navigation windows.
        scrollScreen->tabCell(QStringLiteral("w-offscreen"), QStringLiteral("w-vis-0a"));
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("moveToTab w-offscreen 0")});
        service.actions.clear();

        // Guards: non-scrolling screen, same cell, same column, empty or unknown ids do nothing.
        snapScreen->tabCell(QStringLiteral("zone-1"), QStringLiteral("zone-2"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0a"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0b"));
        scrollScreen->tabCell(QString(), QStringLiteral("w-vis-1"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QString());
        scrollScreen->tabCell(QStringLiteral("missing"), QStringLiteral("w-vis-1"));
        scrollScreen->tabCell(QStringLiteral("w-vis-0a"), QStringLiteral("missing"));
        QTest::qWait(50);
        QCOMPARE(service.actions, QStringList());

        // A column moves to the place of another one, also from a place off the screen.
        scrollScreen->moveCell(QStringLiteral("w-vis-1"), QStringLiteral("w-vis-0a"));
        scrollScreen->moveCell(QStringLiteral("w-offscreen"), QStringLiteral("w-vis-1"));
        const QStringList moves{QStringLiteral("moveColumn 1 0 DP-2"), QStringLiteral("moveColumn 2 1 DP-2")};
        QTRY_COMPARE(service.actions, moves);
        scrollScreen->moveCell(QStringLiteral("w-vis-0a"), QStringLiteral("w-vis-0b"));
        scrollScreen->moveCell(QStringLiteral("missing"), QStringLiteral("w-vis-1"));
        QTest::qWait(50);
        QCOMPARE(service.actions, moves);
    }

    void eachActionOfASnappingMapGoesToTheHost()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(QStringLiteral("left"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-1")})};
        service.focusedWindow = QStringLiteral("left");
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_VERIFY(isOccupied(screen, 0));

        screen->activate(QStringLiteral("zone-1"));
        // An empty zone takes the window with the focus.
        screen->activate(QStringLiteral("zone-2"));
        screen->moveCell(QStringLiteral("zone-1"), QStringLiteral("zone-2"));
        screen->placeNavigationWindowInZone(QStringLiteral("left"), QStringLiteral("zone-2"));
        screen->toggleFloat(QStringLiteral("zone-1"));
        screen->scrollView(5);
        screen->scrollView(-1);
        screen->applyMenuChoice(QStringLiteral("verb"), QStringLiteral("editLayout"));
        screen->applyMenuChoice(QStringLiteral("verb"), QStringLiteral("snapAll"));
        const QStringList expected{
            QStringLiteral("activate left"),
            QStringLiteral("moveToZone active zone-2 DP-1"),
            QStringLiteral("moveToZone left zone-2 DP-1"),
            QStringLiteral("moveToZone left zone-2 DP-1"),
            QStringLiteral("toggleFloating left"),
            QStringLiteral("focusDirection right DP-1"),
            QStringLiteral("focusDirection left DP-1"),
            QStringLiteral("edit layout-1 DP-1"),
            QStringLiteral("snapAll DP-1"),
        };
        QTRY_COMPARE(service.actions, expected);

        service.actions.clear();
        service.put(windowJson(QStringLiteral("right"), QStringLiteral("DP-1"), 1, {QStringLiteral("zone-2")}));
        QTRY_VERIFY(isOccupied(screen, 1));
        screen->moveCell(QStringLiteral("zone-1"), QStringLiteral("zone-2"));
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("swap left right")});
    }

    void eachActionOfATilingMapGoesToTheHost()
    {
        PlacementService service;
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 1000));
        service.tilesByScreen[QStringLiteral("DP-1")] = {
            tileJson(QStringLiteral("a"), QRect(0, 0, 500, 1000), true),
            tileJson(QStringLiteral("b"), QRect(500, 0, 500, 1000)),
        };
        service.windows = {windowJson(QStringLiteral("a"), QStringLiteral("DP-1"), 1, {}, QStringLiteral("tiled")),
                           windowJson(QStringLiteral("b"), QStringLiteral("DP-1"), 1, {}, QStringLiteral("tiled"))};
        service.focusedWindow = QStringLiteral("a");
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 2);
        QTRY_COMPARE(screen->focusedCellId(), QStringLiteral("a"));

        screen->activate(QStringLiteral("b"));
        screen->moveCell(QStringLiteral("a"), QStringLiteral("b"));
        screen->toggleFloat(QStringLiteral("b"));
        screen->scrollView(1);
        screen->scrollView(-1);
        screen->scrollViewByPx(20); // Only a strip moves.
        screen->applyMenuChoice(QStringLiteral("verb"), QStringLiteral("retile"));
        screen->applyMenuChoice(QStringLiteral("verb"), QStringLiteral("promoteToMaster"));
        const QStringList expected{
            QStringLiteral("activate b"),
            QStringLiteral("swap a b"),
            QStringLiteral("setFloating b true"),
            QStringLiteral("focusDirection next DP-1"),
            QStringLiteral("focusDirection previous DP-1"),
            QStringLiteral("retile DP-1"),
            QStringLiteral("promote a"),
        };
        QTRY_COMPARE(service.actions, expected);
    }

    void eachActionOfAScrollingMapGoesToTheHost()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Scrolling;
        service.stripModelJson = QStringLiteral(R"({
            "axis":0,"viewOffsetPx":0,"viewportPx":200,"stripExtentPx":200,"activeColumn":0,
            "columns":[
                {"index":0,"stripPosPx":0,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"a","crossPx":500,"minimized":false}]},
                {"index":1,"stripPosPx":100,"extentPx":100,"display":0,"activeTile":0,"maximized":false,
                 "tiles":[{"windowId":"b","crossPx":500,"minimized":false}]}
            ]
        })");
        service.focusedWindow = QStringLiteral("a");
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 2);
        QTRY_COMPARE(screen->focusedCellId(), QStringLiteral("a"));

        screen->activate(QStringLiteral("a")); // It has the focus.
        screen->activate(QStringLiteral("b"));
        screen->activateNavigationWindow(QStringLiteral("b"));
        screen->toggleFloat(QStringLiteral("b"));
        screen->scrollView(3);
        screen->scrollViewByPx(-40);
        screen->applyMenuChoice(QStringLiteral("verb"), QStringLiteral("toggleMaximizeColumn"));
        const QStringList expected{
            QStringLiteral("focus 1 DP-1"),          QStringLiteral("activate b"),
            QStringLiteral("setFloating b true"),    QStringLiteral("scroll 1 DP-1"),
            QStringLiteral("scrollPixels -40 DP-1"), QStringLiteral("toggleMaximizeColumn a"),
        };
        QTRY_COMPARE(service.actions, expected);
    }

    /// The choices of each mode, with a mark at the one of the screen.
    void theMenuHasTheLayoutsOfTheMode()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        const auto menu = [screen] {
            QStringList entries;
            const QVariantList model = screen->menuModel();
            for (const QVariant& value : model) {
                const QVariantMap entry = value.toMap();
                entries.append(entry.value(QStringLiteral("kind")).toString() + QLatin1Char(' ')
                               + entry.value(QStringLiteral("id")).toString()
                               + (entry.value(QStringLiteral("current")).toBool() ? QStringLiteral(" *") : QString()));
            }
            return entries;
        };
        const auto use = [&](int mode) {
            service.dp1Mode = mode;
            service.assignmentsChanged();
        };
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Snapping));
        QTRY_COMPARE(screen->screenId(), QStringLiteral("DP-1"));
        screen->refreshMenu();
        QTRY_COMPARE(menu(),
                     QStringList({QStringLiteral("layout layout-1 *"), QStringLiteral("layout layout-2"),
                                  QStringLiteral("verb editLayout"), QStringLiteral("verb snapAll")}));
        QCOMPARE(screen->menuModel().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("One"));

        use(PlacementMapScreen::Tiling);
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Tiling));
        screen->refreshMenu();
        QTRY_COMPARE(menu(),
                     QStringList({QStringLiteral("algorithm bsp"), QStringLiteral("algorithm grid *"),
                                  QStringLiteral("verb retile"), QStringLiteral("verb promoteToMaster")}));

        use(PlacementMapScreen::Scrolling);
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Scrolling));
        screen->refreshMenu();
        QTRY_COMPARE(menu(),
                     QStringList({QStringLiteral("template layout-1"), QStringLiteral("template layout-2 *"),
                                  QStringLiteral("verb toggleMaximizeColumn")}));
    }

    void windowIconNameOverridesMergeWithHostLabelsAndSurviveTitleUpdates()
    {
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

    /// The host ends the connection of a client that is too far behind. The map connects again and reads everything,
    /// also what changed in the events that it never got.
    void aMapThatFellBehindIsRight()
    {
        PlacementService service;
        const QString output = QStringLiteral("DP-1");
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.dp2Mode = PlacementMapScreen::Snapping;
        service.availableGeometries = {{output, QRect(0, 0, 1000, 500)},
                                       {QStringLiteral("DP-2"), QRect(1000, 0, 1000, 500)}};
        service.screenGeometries = service.availableGeometries;
        const QString full = QStringLiteral(
            R"({"zones":[{"id":"zone-1","zoneNumber":1,"relativeGeometry":{"x":0,"y":0,"width":1,"height":1}}]})");
        service.snappingLayoutJson = full;
        service.windows = {windowJson(QStringLiteral("gone"), output, 1, {QStringLiteral("zone-1")}),
                           windowJson(QStringLiteral("stays"), QStringLiteral("DP-2"))};
        service.windows[0].insert(QStringLiteral("urgent"), true);
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        QSignalSpy available(&map, &PlacementMap::availableChanged);
        auto* live = map.forScreen(output);
        auto* other = map.forScreen(QStringLiteral("DP-2"));
        auto* pinned = map.forScreenDesktop(output, 1);
        QTRY_COMPARE(windowIds(live), QStringList{QStringLiteral("gone")});
        QTRY_COMPARE(windowIds(other), QStringList{QStringLiteral("stays")});
        QTRY_COMPARE(pinned->mode(), int(PlacementMapScreen::Snapping));
        QTRY_VERIFY(live->isUrgent());
        const QRect proxy(0, 0, 100, 50);
        live->registerDropProxy(proxy, {});
        QTRY_COMPARE(service.actions.size(), 1);
        // An event that no read confirms.
        const auto flood = [&output](const QString& title) {
            return labelled(windowJson(QStringLiteral("flood"), output, 1, {QStringLiteral("zone-1")}),
                            QStringLiteral("app"), title);
        };
        service.send("placement", "windowsChanged", {{QStringLiteral("changed"), QJsonArray{flood(QString())}}});
        QTRY_VERIFY(map.windowMetadata().contains(QStringLiteral("flood")));
        QCOMPARE(available.size(), 1);

        // The map is in this thread, so it reads nothing meanwhile. No event tells of these changes.
        service.snappingLayoutJson = twoZones();
        service.availableGeometries.insert(output, QRect(0, 40, 1000, 460));
        service.dp2Mode = PlacementMapScreen::Tiling;
        service.tilesByScreen = {
            {QStringLiteral("DP-2"), {tileJson(QStringLiteral("stays"), QRect(1000, 0, 1000, 500))}}};
        service.desktopModes = {{{output, 2}, PlacementMapScreen::Scrolling}};
        service.windows = {windowJson(QStringLiteral("new"), output, 1, {QStringLiteral("zone-2")}),
                           windowJson(QStringLiteral("stays"), QStringLiteral("DP-2"), 1, {}, QStringLiteral("tiled"))};
        service.focusedWindow = QStringLiteral("new");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("closing the connection")));
        QVERIFY(service.floodWindows(
            {{QStringLiteral("changed"), QJsonArray{flood(QString(1024 * 1024, QLatin1Char('x')))}}}));
        QCOMPARE(available.size(), 1);

        QTRY_COMPARE(windowIds(live), QStringList{QStringLiteral("new")});
        QCOMPARE(available.size(), 3);
        QVERIFY(map.isAvailable());
        QTRY_COMPARE(live->cells().size(), 2);
        QTRY_COMPARE(live->workArea(), QRect(0, 40, 1000, 460));
        QVERIFY(!isOccupied(live, 0));
        QVERIFY(isOccupied(live, 1));
        QVERIFY(!live->isUrgent());
        QVERIFY(!map.windowMetadata().contains(QStringLiteral("flood")));
        QTRY_COMPARE(live->cells().value(1).toMap().value(QStringLiteral("focused")).toBool(), true);
        QTRY_COMPARE(other->mode(), int(PlacementMapScreen::Tiling));
        QTRY_COMPARE(windowIds(other), QStringList{QStringLiteral("stays")});
        QTRY_COMPARE(pinned->mode(), int(PlacementMapScreen::Scrolling));

        // The host forgot the drop proxy with the connection, so the same one goes out again.
        live->registerDropProxy(proxy, {});
        QTRY_COMPARE(service.actions.size(), 2);
        QCOMPARE(service.actions.at(1), service.actions.at(0));

        // The events of the new connection count.
        service.remove(QStringLiteral("new"));
        QTRY_VERIFY(live->windows().isEmpty());
        QCOMPARE(available.size(), 3);
    }

    /// The host can stand still for longer than the time limit of a call. Its answer counts all the same.
    void aLateAnswerOfTheHostCounts()
    {
        PlacementService service;
        const QString output = QStringLiteral("DP-1");
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.windows = {windowJson(QStringLiteral("first"), output)};
        service.deferWindows = true;
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(output);
        QTRY_VERIFY(service.windowsReply.has_value());
        QTest::qWait(5500);
        QVERIFY(live->windows().isEmpty());
        QVERIFY(service.windowsReply->finish(service.windowList()));
        QTRY_COMPARE(windowIds(live), QStringList{QStringLiteral("first")});
        // The events count from now on.
        service.put(windowJson(QStringLiteral("second"), output));
        QTRY_COMPARE(live->windows().size(), 2);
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

        // The layout changes while the screen has another mode.
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.assignmentsChanged();
        QTRY_COMPARE(live->mode(), int(PlacementMapScreen::Tiling));
        service.snappingLayoutJson = layout(500);
        service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{QStringLiteral("layout-1")}}});
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.assignmentsChanged();
        QTRY_COMPARE(width(), 0.5);
    }

    void aReadWithoutAnAnswerKeepsTheMap()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(QStringLiteral("DP-1"));
        auto* pinned = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QTRY_COMPARE(live->cells().size(), 2);
        QTRY_COMPARE(pinned->cells().size(), 2);

        service.isBusy = true;
        const int reads = service.layoutReads;
        service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{QStringLiteral("layout-1")}}});
        service.assignmentsChanged();
        QTRY_VERIFY(service.layoutReads >= reads + 2);
        QTest::qWait(50);
        QCOMPARE(live->cells().size(), 2);
        QCOMPARE(pinned->mode(), int(PlacementMapScreen::Snapping));
        QCOMPARE(pinned->cells().size(), 2);

        // But not the zones of another layout.
        service.layoutId = QStringLiteral("layout-2");
        service.assignmentsChanged();
        QTRY_VERIFY(live->cells().isEmpty());
    }

    void aLostReadOfALayoutIsMadeUpLater_data()
    {
        QTest::addColumn<QString>("layout");
        QTest::newRow("the same layout") << QStringLiteral("layout-1");
        QTest::newRow("another layout") << QStringLiteral("layout-2");
    }
    void aLostReadOfALayoutIsMadeUpLater()
    {
        QFETCH(QString, layout);
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 2);

        // The layout changes during a read, and the read after it gets no answer.
        const int reads = service.layoutReads;
        service.lostLayoutRead = reads + 2;
        const auto change = [&service, layout] {
            service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{layout}}});
        };
        service.onLayoutRead = change;
        if (service.layoutId == layout) {
            change();
        } else {
            service.layoutId = layout;
            service.assignmentsChanged();
        }
        QTRY_COMPARE(service.layoutReads, reads + 2);
        service.snappingLayoutJson = QStringLiteral(
            R"({"zones":[{"id":"zone-1","zoneNumber":1,"relativeGeometry":{"x":0,"y":0,"width":1,"height":1}}]})");
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.assignmentsChanged();
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Tiling));
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.assignmentsChanged();
        QTRY_COMPARE(screen->cells().size(), 1);
    }

    void aLayoutWithoutAnAnswerShowsNoTilesAsZones()
    {
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Tiling;
        service.snappingLayoutJson = twoZones();
        service.availableGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1000, 500));
        service.tilesByScreen.insert(QStringLiteral("DP-1"),
                                     {tileJson(QStringLiteral("a"), QRect(0, 0, 1000, 500), true)});
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->cells().size(), 1);

        service.isBusy = true;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.assignmentsChanged();
        QTRY_COMPARE(service.layoutReads, 1);
        QTRY_VERIFY(screen->cells().isEmpty());

        service.isBusy = false;
        service.send("layouts", "changed", {{QStringLiteral("changed"), QJsonArray{QStringLiteral("layout-1")}}});
        QTRY_COMPARE(screen->cells().size(), 2);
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

    /// A window on a monitor that is off is on no map, also when the host names the wrong monitor. The same is true
    /// for a state that this version does not know. With a known state, the window is back.
    void aWindowThatWaitsForItsMonitorIsOnNoMap_data()
    {
        QTest::addColumn<QString>("state");
        QTest::newRow("waiting") << QStringLiteral("waiting");
        QTest::newRow("of a later version") << QStringLiteral("something new");
    }

    void aWindowThatWaitsForItsMonitorIsOnNoMap()
    {
        QFETCH(const QString, state);
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.virtualDesktop = 1;
        service.screenGeometries.insert(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080));
        service.desktopModes.insert({QStringLiteral("DP-1"), 2}, PlacementMapScreen::Snapping);
        const auto shown = windowJson(QStringLiteral("shown-w"), QStringLiteral("DP-1"), 2);
        service.windows = {shown, windowJson(QStringLiteral("off-w"), QStringLiteral("DP-1"), 2, {}, state)};
        QVERIFY(service.publish());

        FakeWorkspaceBackend backend;
        backend.entries = {
            WorkspaceEntry{QStringLiteral("d1"), QString(), true, false},
            WorkspaceEntry{QStringLiteral("d2"), QString(), false, false},
        };
        Workspaces workspaces(&backend);
        PlacementMap map(&workspaces, nullptr, service.socketPath());
        auto* second = map.forScreenDesktop(QStringLiteral("DP-1"), 1);
        QTRY_COMPARE(second->windows().size(), 1);

        service.put(windowJson(QStringLiteral("off-w"), QStringLiteral("DP-1"), 2));
        QTRY_COMPARE(second->windows().size(), 2);
    }

    /// The monitor goes off and on. The window that was on top in its zone is on top again, in each order of the rows.
    void aZoneKeepsItsTopWindowWhileTheMonitorIsOff()
    {
        const QString output = QStringLiteral("DP-1");
        const QStringList zone{QStringLiteral("zone-1")};
        const QString top = QStringLiteral("a-top");
        const QString below = QStringLiteral("b-below");
        PlacementService service;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.windows = {windowJson(below, output, 1, zone), windowJson(top, output, 1, zone)};
        QVERIFY(service.publish());
        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* live = map.forScreen(output);
        const auto shown = [live] {
            return live->cells().value(0).toMap().value(QStringLiteral("windowId")).toString();
        };
        QTRY_COMPARE(shown(), top);

        const auto sendBoth = [&](const QStringList& zones, const QString& state) {
            service.windows = {windowJson(top, output, 1, zones, state), windowJson(below, output, 1, zones, state)};
            service.send("placement", "windowsChanged",
                         {{QStringLiteral("changed"), QJsonArray{service.windows.at(0), service.windows.at(1)}}});
        };
        sendBoth({}, QStringLiteral("waiting"));
        QTRY_VERIFY(!isOccupied(live, 0));
        QVERIFY(live->windows().isEmpty());
        sendBoth(zone, QStringLiteral("snapped"));
        QTRY_VERIFY(isOccupied(live, 0));
        QCOMPARE(shown(), top);
    }

    void dynamicModesTargetDrivesCustomFourthModeMenuActionsAndModeless()
    {
        const QString output = QStringLiteral("DP-1");
        const auto modeObj =
            [](const QString& id, const QString& name, const QString& icon, int order, const QStringList& activeScreens,
               const QString& dragModel = QStringLiteral("dragInsert"), const QString& layoutPrefix = {}) {
                return QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("name"), name},
                                   {QStringLiteral("icon"), icon},
                                   {QStringLiteral("order"), order},
                                   {QStringLiteral("layoutIdPrefix"), layoutPrefix},
                                   {QStringLiteral("layoutSupport"), QStringLiteral("placement")},
                                   {QStringLiteral("dragModel"), dragModel},
                                   {QStringLiteral("shortcutScope"), id},
                                   {QStringLiteral("enabled"), true},
                                   {QStringLiteral("activeScreens"), QJsonArray::fromStringList(activeScreens)}};
            };

        PlacementService service;
        service.publishModesTarget = true;
        service.availableGeometries = {{output, QRect(0, 0, 1000, 500)}};
        service.screenGeometries = service.availableGeometries;
        service.tilesByScreen = {
            {output,
             {tileJson(QStringLiteral("win-a"), QRect(0, 0, 500, 500), true),
              tileJson(QStringLiteral("win-b"), QRect(500, 0, 500, 500), false)}},
        };
        service.modeDescriptors = {
            modeObj(QStringLiteral("snapping"), QStringLiteral("Snapping"), QStringLiteral("view-grid-symbolic"), 10,
                    {}),
            modeObj(QStringLiteral("autotile"), QStringLiteral("Autotile"), QStringLiteral("view-split-left-right"), 20,
                    {}),
            modeObj(QStringLiteral("scrolling"), QStringLiteral("Scrolling"), QStringLiteral("view-column"), 30, {}),
            modeObj(QStringLiteral("monocle"), QStringLiteral("Monocle"), QStringLiteral("view-fullscreen"), 40,
                    {output}, QStringLiteral("dragInsert"), QStringLiteral("monocle:")),
        };
        service.modeStateByKey.insert(
            output + QStringLiteral("|monocle"),
            QJsonObject{
                {QStringLiteral("modeId"), QStringLiteral("monocle")},
                {QStringLiteral("screen"), output},
                {QStringLiteral("active"), true},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("state"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("focus")}}},
                {QStringLiteral("presets"),
                 QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("monocle:focus")},
                                        {QStringLiteral("name"), QStringLiteral("Focus")}},
                            QJsonObject{{QStringLiteral("id"), QStringLiteral("monocle:stack")},
                                        {QStringLiteral("name"), QStringLiteral("Stack")}}}},
                {QStringLiteral("overviewActions"),
                 QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("cycleTop")},
                                        {QStringLiteral("icon"), QStringLiteral("go-next")},
                                        {QStringLiteral("label"), QStringLiteral("Cycle Top")}}}},
            });
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(output);
        QTRY_VERIFY(map.modesKnown());
        QCOMPARE(map.availableModes().size(), 4);
        QCOMPARE(screen->availableModes().size(), 4);
        QVERIFY(screen->modesKnown());
        QTRY_COMPARE(screen->modeId(), QStringLiteral("monocle"));
        QCOMPARE(screen->mode(), int(PlacementMapScreen::None));
        QCOMPARE(screen->modeDescriptor().value(QStringLiteral("name")).toString(), QStringLiteral("Monocle"));
        QCOMPARE(map.modeDescriptor(QStringLiteral("tiling")).value(QStringLiteral("id")).toString(),
                 QStringLiteral("autotile"));
        QTRY_COMPARE(screen->cells().size(), 2);

        // 4th mode interactions: activate, moveCell, toggleFloat, scrollView, drop proxy.
        screen->activate(QStringLiteral("win-b"));
        screen->moveCell(QStringLiteral("win-a"), QStringLiteral("win-b"));
        screen->toggleFloat(QStringLiteral("win-a"));
        screen->scrollView(1);
        screen->registerDropProxy(QRect(0, 0, 100, 50), {});
        QTRY_COMPARE(service.actions.size(), 5);
        QCOMPARE(service.actions.at(0), QStringLiteral("activate win-b"));
        QCOMPARE(service.actions.at(1), QStringLiteral("swap win-a win-b"));
        QCOMPARE(service.actions.at(2), QStringLiteral("setFloating win-a true"));
        QCOMPARE(service.actions.at(3), QStringLiteral("focusDirection next DP-1"));
        QVERIFY(service.actions.at(4).startsWith(QStringLiteral("setDropProxy DP-1 ")));

        // Custom mode menu populates presets and modeAction entries from modes.state().
        screen->refreshMenu();
        QTRY_COMPARE(screen->menuModel().size(), 3);
        const QVariantMap focusPreset = screen->menuModel().at(0).toMap();
        const QVariantMap stackPreset = screen->menuModel().at(1).toMap();
        const QVariantMap cycleAction = screen->menuModel().at(2).toMap();
        QCOMPARE(focusPreset.value(QStringLiteral("kind")).toString(), QStringLiteral("preset"));
        QCOMPARE(focusPreset.value(QStringLiteral("id")).toString(), QStringLiteral("monocle:focus"));
        QVERIFY(focusPreset.value(QStringLiteral("current")).toBool());
        QVERIFY(!stackPreset.value(QStringLiteral("current")).toBool());
        QCOMPARE(cycleAction.value(QStringLiteral("kind")).toString(), QStringLiteral("modeAction"));
        QCOMPARE(cycleAction.value(QStringLiteral("id")).toString(), QStringLiteral("cycleTop"));
        QCOMPARE(cycleAction.value(QStringLiteral("name")).toString(), QStringLiteral("Cycle Top"));

        // Applying preset and modeAction invokes modes.invoke().
        screen->applyMenuChoice(QStringLiteral("preset"), QStringLiteral("monocle:stack"));
        screen->applyMenuChoice(QStringLiteral("modeAction"), QStringLiteral("cycleTop"));
        QTRY_COMPARE(service.invokeModeCalls.size(), 2);
        QCOMPARE(service.invokeModeCalls.at(0).at(0).toString(), QStringLiteral("applyPreset"));
        QCOMPARE(service.invokeModeCalls.at(0).at(1).toObject().value(QStringLiteral("presetId")).toString(),
                 QStringLiteral("monocle:stack"));
        QCOMPARE(service.invokeModeCalls.at(0).at(2).toString(), QStringLiteral("monocle"));
        QCOMPARE(service.invokeModeCalls.at(1).at(0).toString(), QStringLiteral("cycleTop"));

        // setPlacementModeId uses modes.setScreenMode and maps refusal codes cleanly.
        screen->setPlacementModeId(QStringLiteral("monocle"));
        QTRY_COMPARE(service.setScreenModeCalls.size(), 1);
        QCOMPARE(service.setScreenModeCalls.constLast(),
                 (QJsonArray{output, QStringLiteral("monocle"), 1, QString(), false}));

        service.setScreenModeErrorCode = QStringLiteral("MODE_UNAVAILABLE");
        screen->setPlacementModeId(QStringLiteral("monocle"));
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("mode_unavailable"));
        QCOMPARE(screen->refusedModeId(), QStringLiteral("monocle"));
        QCOMPARE(screen->refusedMode(), int(PlacementMapScreen::None));

        service.setScreenModeErrorCode = QStringLiteral("REFUSED");
        service.setScreenModeErrorReason = QStringLiteral("locked");
        screen->setPlacementModeId(QStringLiteral("scrolling"));
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("locked"));
        QCOMPARE(screen->refusedModeId(), QStringLiteral("scrolling"));
        QCOMPARE(screen->refusedMode(), int(PlacementMapScreen::Scrolling));

        service.setScreenModeErrorCode = QStringLiteral("INVALID_ARG");
        service.setScreenModeErrorReason.clear();
        screen->setPlacementModeId(QStringLiteral("snapping"));
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("wrong_value"));

        service.setScreenModeErrorCode = QStringLiteral("WRITE_FAILED");
        screen->setPlacementModeId(QStringLiteral("snapping"));
        QTRY_COMPARE(screen->modeFault(), QStringLiteral("not_saved"));
        service.setScreenModeErrorCode.clear();

        // modes.stateChanged updates the screen's active mode dynamically.
        service.send("modes", "stateChanged",
                     {{QStringLiteral("screen"), output}, {QStringLiteral("modeId"), QStringLiteral("autotile")}});
        QTRY_COMPARE(screen->modeId(), QStringLiteral("autotile"));
        QCOMPARE(screen->mode(), int(PlacementMapScreen::Tiling));

        // dragModel == "none" withdraws an active drop proxy.
        service.actions.clear();
        service.modeDescriptors = {
            modeObj(QStringLiteral("monocle"), QStringLiteral("Monocle"), QStringLiteral("view-fullscreen"), 40,
                    {output}, QStringLiteral("none")),
        };
        service.send("modes", "changed", {{QStringLiteral("revision"), 2}});
        QTRY_COMPARE(screen->modeId(), QStringLiteral("monocle"));
        QTRY_COMPARE(service.actions, QStringList{QStringLiteral("clearDropProxy DP-1")});

        // Removing all modes (0 modes / modeless) empties availableModes and clears modeId.
        service.modeDescriptors = {};
        service.send("modes", "changed", {{QStringLiteral("revision"), 3}});
        QTRY_VERIFY(map.availableModes().isEmpty());
        QVERIFY(map.modesKnown());
        QTRY_COMPARE(screen->modeId(), QString());
        QCOMPARE(screen->mode(), int(PlacementMapScreen::None));

        // Host disconnect resets modesKnown to false.
        service.withdraw();
        QTRY_VERIFY(!map.isAvailable());
        QVERIFY(!map.modesKnown());
        QVERIFY(map.availableModes().isEmpty());

        // Host reconnect re-subscribes to modes.* and delivers subsequent modeStateChanged updates.
        service.modeDescriptors = {
            modeObj(QStringLiteral("snapping"), QStringLiteral("Snapping"), QStringLiteral("view-grid-symbolic"), 10,
                    {output}),
            modeObj(QStringLiteral("monocle"), QStringLiteral("Monocle"), QStringLiteral("view-fullscreen"), 40, {}),
        };
        QVERIFY(service.publish());
        QTRY_VERIFY(map.isAvailable());
        QTRY_VERIFY(map.modesKnown());
        QTRY_COMPARE(screen->modeId(), QStringLiteral("snapping"));
        QTRY_VERIFY(service.hasSubscribers("modes", "stateChanged"));
        service.send("modes", "stateChanged",
                     {{QStringLiteral("screen"), output}, {QStringLiteral("modeId"), QStringLiteral("monocle")}});
        QTRY_COMPARE(screen->modeId(), QStringLiteral("monocle"));
        QCOMPARE(screen->mode(), int(PlacementMapScreen::None));
    }

    void pinnedDesktopScreenClearsWhenModeUnloadsOrGoesModeless()
    {
        const QString output = QStringLiteral("DP-1");
        const auto modeObj = [](const QString& id, const QString& name, int order) {
            return QJsonObject{{QStringLiteral("id"), id},
                               {QStringLiteral("name"), name},
                               {QStringLiteral("order"), order},
                               {QStringLiteral("enabled"), true},
                               {QStringLiteral("activeScreens"), QJsonArray{}}};
        };

        PlacementService service;
        service.publishModesTarget = true;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.snappingLayoutJson = twoZones();
        service.availableGeometries = {{output, QRect(0, 0, 1000, 500)}};
        service.screenGeometries = service.availableGeometries;
        service.desktopModes.insert({output, 2}, PlacementMapScreen::Snapping);
        service.desktopModes.insert({output, 3}, PlacementMapScreen::Tiling);
        service.modeDescriptors = {
            modeObj(QStringLiteral("snapping"), QStringLiteral("Snapping"), 10),
            modeObj(QStringLiteral("autotile"), QStringLiteral("Autotile"), 20),
        };
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* pinnedSnap = map.forScreenDesktop(output, 1);
        auto* pinnedTile = map.forScreenDesktop(output, 2);
        QTRY_VERIFY(map.modesKnown());
        QTRY_COMPARE(pinnedSnap->modeId(), QStringLiteral("snapping"));
        QTRY_COMPARE(pinnedSnap->cells().size(), 2);
        QTRY_COMPARE(pinnedTile->modeId(), QStringLiteral("autotile"));
        QTRY_VERIFY(service.hasSubscribers("modes", "changed"));

        // Unloading snapping clears only the pinned desktop assigned to snapping.
        service.modeDescriptors = {
            modeObj(QStringLiteral("autotile"), QStringLiteral("Autotile"), 20),
        };
        service.send("modes", "changed", {{QStringLiteral("revision"), 2}});
        QTRY_COMPARE(pinnedSnap->modeId(), QString());
        QCOMPARE(pinnedSnap->mode(), int(PlacementMapScreen::None));
        QTRY_VERIFY(pinnedSnap->cells().isEmpty());
        QCOMPARE(pinnedTile->modeId(), QStringLiteral("autotile"));

        // Unloading all modes (modeless) clears the remaining pinned desktop as well.
        service.modeDescriptors = {};
        service.send("modes", "changed", {{QStringLiteral("revision"), 3}});
        QTRY_VERIFY(map.availableModes().isEmpty());
        QTRY_COMPARE(pinnedTile->modeId(), QString());
        QCOMPARE(pinnedTile->mode(), int(PlacementMapScreen::None));
    }

    void legacyHostWithoutModesTargetFallsBackGracefully()
    {
        PlacementService service;
        service.publishModesTarget = false;
        service.dp1Mode = PlacementMapScreen::Tiling;
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_COMPARE(screen->mode(), int(PlacementMapScreen::Tiling));
        QCOMPARE(screen->modeId(), QStringLiteral("autotile"));
        QVERIFY(!map.modesKnown());
        QVERIFY(map.availableModes().isEmpty());

        // Built-in modeId delegates to legacy assignments.choose.
        screen->setPlacementModeId(QStringLiteral("scrolling"));
        QTRY_COMPARE(service.modeChoices.size(), 1);
        QCOMPARE(service.modeChoices.constLast().at(3).toString(), QStringLiteral("scrolling"));

        // Custom 4th mode on a legacy host without modes target refuses with mode_unavailable.
        screen->setPlacementModeId(QStringLiteral("monocle"));
        QCOMPARE(screen->modeFault(), QStringLiteral("mode_unavailable"));
        QCOMPARE(screen->refusedModeId(), QStringLiteral("monocle"));
    }

    void placementStatusFallbackPopulatesModesAndActiveModeByScreen()
    {
        PlacementService service;
        service.publishModesTarget = false;
        service.dp1Mode = PlacementMapScreen::Snapping;
        service.statusModes = {
            QJsonObject{{QStringLiteral("id"), QStringLiteral("snapping")},
                        {QStringLiteral("name"), QStringLiteral("Snapping")},
                        {QStringLiteral("icon"), QStringLiteral("view-grid-symbolic")}},
            QJsonObject{{QStringLiteral("id"), QStringLiteral("monocle")},
                        {QStringLiteral("name"), QStringLiteral("Monocle")},
                        {QStringLiteral("icon"), QStringLiteral("view-fullscreen")}},
        };
        service.statusActiveModeByScreen = {{QStringLiteral("DP-1"), QStringLiteral("monocle")}};
        QVERIFY(service.publish());

        PlacementMap map(nullptr, nullptr, service.socketPath());
        auto* screen = map.forScreen(QStringLiteral("DP-1"));
        QTRY_VERIFY(map.modesKnown());
        QCOMPARE(map.availableModes().size(), 2);
        QTRY_COMPARE(screen->modeId(), QStringLiteral("monocle"));
        QCOMPARE(screen->modeDescriptor().value(QStringLiteral("name")).toString(), QStringLiteral("Monocle"));

        // Clearing activeModeByScreen and signaling assignments.changed drops the stale fallback entry.
        service.statusActiveModeByScreen = {};
        service.assignmentsChanged();
        QTRY_COMPARE(screen->modeId(), QStringLiteral("snapping"));
        QCOMPARE(screen->mode(), int(PlacementMapScreen::Snapping));

        // Re-entering a mode in status.activeModeByScreen still refreshes after the map cleared it.
        service.statusActiveModeByScreen = {{QStringLiteral("DP-1"), QStringLiteral("monocle")}};
        service.assignmentsChanged();
        QTRY_COMPARE(screen->modeId(), QStringLiteral("monocle"));
        QCOMPARE(screen->mode(), int(PlacementMapScreen::None));
    }
};

QTEST_MAIN(TestPlacementMapLive)
#include "test_placementmap_live.moc"
