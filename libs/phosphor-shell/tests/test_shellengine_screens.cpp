// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// A screen change does not rebuild the shell.
//
// The engine once answered every screen event (a mode change, a scale change,
// a hotplug) with a teardown of the QQmlEngine and a new build of the whole
// QML tree. Each rebuild cost about a million allocations, dropped every
// open surface, and left the process larger. The panels now follow their
// outputs: the engine and the QML root stay, a panel gets its new geometry,
// and only the panels of an output that arrives or leaves are made or
// removed.
//
// Built against the mock layer-shell transport and two offscreen screens, so
// no compositor is needed.

#include <PhosphorLayer/SurfaceFactory.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShell/PanelWindow.h>
#include <PhosphorShell/ShellEngine.h>

#include "mocks/mockscreenprovider.h"
#include "mocks/mocktransport.h"

#include <QFile>
#include <QGuiApplication>
#include <QList>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QRect>
#include <QRegularExpression>
#include <QSize>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

// The offscreen platform has no call that changes the mode of a screen, so the
// test reports one the way a platform plugin does.
#include <qpa/qwindowsysteminterface.h>

#include <memory>

using namespace PhosphorShell;

namespace {

// One full-width bar for each screen, as a shell declares it.
constexpr auto kBarShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PerScreenPanels {
        model: PhosphorShell.screens
        delegate: PanelWindow {
            objectName: "bar"
            edge: PanelWindow.Top
            thickness: 30
        }
    }
}
)";

// One full-screen overlay for each screen. It takes its depth from the model,
// so it shows that `modelData` follows a mode change.
constexpr auto kOverlayShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PerScreenPanels {
        model: PhosphorShell.screens
        delegate: PanelWindow {
            objectName: "overlay"
            edge: PanelWindow.Top
            thickness: modelData.height
            panelLayer: PanelWindow.LayerOverlay
            exclusiveZoneEnabled: false
        }
    }
}
)";

constexpr auto kStaticShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "bar"
        edge: PanelWindow.Top
        thickness: 30
    }
}
)";

constexpr auto kUnmappedShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "overlay"
        edge: PanelWindow.Top
        thickness: 400
        panelLayer: PanelWindow.LayerOverlay
        exclusiveZoneEnabled: false
        mapped: testState.open
    }
}
)";

constexpr auto kRaisedShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "bar"
        edge: PanelWindow.Top
        thickness: 30
        raised: testState.open
    }
}
)";

// What the unmapped shell binds `mapped` to. The panel has no surface, so the
// test cannot reach it through a window and drives it from here.
class TestState : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(int count READ count WRITE setCount NOTIFY countChanged)
public:
    [[nodiscard]] int count() const
    {
        return m_count;
    }
    void setCount(int count)
    {
        if (m_count != count) {
            m_count = count;
            Q_EMIT countChanged();
        }
    }
    [[nodiscard]] bool open() const
    {
        return m_open;
    }
    void setOpen(bool open)
    {
        if (m_open != open) {
            m_open = open;
            Q_EMIT openChanged();
        }
    }
Q_SIGNALS:
    void openChanged();
    void countChanged();

private:
    bool m_open = false;
    int m_count = 0;
};

// A materialized panel is reparented onto its surface's window, so it is
// reachable through the window list and not through the engine.
QList<PanelWindow*> materializedPanels(const QString& name)
{
    QList<PanelWindow*> found;
    const auto windows = QGuiApplication::allWindows();
    for (auto* w : windows) {
        found.append(w->findChildren<PanelWindow*>(name));
    }
    return found;
}

PanelWindow* panelOn(const QString& name, QScreen* screen)
{
    const auto panels = materializedPanels(name);
    for (PanelWindow* panel : panels) {
        if (panel->screen() == screen) {
            return panel;
        }
    }
    return nullptr;
}

struct Rig
{
    // First, so that it outlives the engine whose bindings read it.
    TestState state;
    QTemporaryDir dir;
    PhosphorLayer::Testing::MockTransport transport;
    PhosphorLayer::Testing::MockScreenProvider screens;
    std::unique_ptr<PhosphorLayer::SurfaceFactory> factory;
    std::unique_ptr<ShellEngine> engine;

    bool load(const char* qml)
    {
        if (!dir.isValid()) {
            return false;
        }
        const QString path = dir.filePath(QStringLiteral("shell.qml"));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(qml) <= 0) {
            return false;
        }
        file.close();
        factory =
            std::make_unique<PhosphorLayer::SurfaceFactory>(PhosphorLayer::Testing::makeDeps(&transport, &screens));
        ShellEngine::Deps deps;
        deps.surfaceFactory = factory.get();
        deps.screenProvider = &screens;
        deps.shellName = QStringLiteral("phosphorshell-test");
        engine = std::make_unique<ShellEngine>(deps);
        engine->addEngineHook([this](QQmlEngine* qmlEngine) {
            qmlEngine->rootContext()->setContextProperty(QStringLiteral("testState"), &state);
        });
        return engine->load(QUrl::fromLocalFile(path));
    }
};

} // namespace

class TestShellEngineScreens : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshell-test"));
        QVERIFY2(QGuiApplication::screens().size() >= 2, "the test needs the two-screen offscreen configuration");
    }
    void aModeChangeKeepsTheEngineAndResizesThePanels_data();
    void aModeChangeKeepsTheEngineAndResizesThePanels();
    void aNewOutputGetsItsPanelsAndALostOutputLosesThem();
    void aPanelThatIsNotPerScreenReloadsWhenItsOutputGoes();
    void aPanelThatIsNotMappedHasNoSurface();
    void aRootPanelThatIsNotMappedGetsItsSurfaceLater();
    void aHiddenPanelReservesNoMargin();
    void aPanelClosedByTheCompositorComesBack();
    void aShellWithNoOutputKeepsItsPanelsAndAFailedShellBuildsAgain();
    void perScreenPanelsCountFollowsTheEngine();
    void aRootPanelThatFailsLaterEndsWithFailedOnly();
    void aLatePanelInsideAMaterializedPanelGetsItsSurface();
    void aWaitingPanelWarnsOnce();
    void thePanelsOfALostOutputHideAtOnceAndComeBackWithIt();
    void aRaisedPanelStacksOnTheOverlayLayerAndKeepsItsZone_data();
    void aRaisedPanelStacksOnTheOverlayLayerAndKeepsItsZone();
    void aHeldReloadWaits();
    void aHeldReloadKeepsTheOtherPanelsOnTheirOutputs();
    void aWaitingReloadRunsWhenTheShellFails();
};

void TestShellEngineScreens::aModeChangeKeepsTheEngineAndResizesThePanels_data()
{
    QTest::addColumn<QByteArray>("shell");
    QTest::addColumn<QString>("panelName");
    QTest::addColumn<QSize>("sizeBefore");
    QTest::addColumn<QSize>("sizeAfter");
    QTest::newRow("bar") << QByteArray(kBarShell) << QStringLiteral("bar") << QSize(1920, 30) << QSize(2560, 30);
    QTest::newRow("overlay") << QByteArray(kOverlayShell) << QStringLiteral("overlay") << QSize(1920, 1080)
                             << QSize(2560, 1440);
}

void TestShellEngineScreens::aModeChangeKeepsTheEngineAndResizesThePanels()
{
    QFETCH(QByteArray, shell);
    QFETCH(QString, panelName);
    QFETCH(QSize, sizeBefore);
    QFETCH(QSize, sizeAfter);

    QScreen* const screen = QGuiApplication::screens().at(0);
    const QRect original = screen->geometry();
    QCOMPARE(original.size(), QSize(1920, 1080));
    const auto restore = qScopeGuard([screen, original] {
        QWindowSystemInterface::handleScreenGeometryChange(screen, original, original);
        QWindowSystemInterface::flushWindowSystemEvents();
    });
    Rig rig;
    rig.screens.setScreens({screen});
    QVERIFY(rig.load(shell.constData()));

    const QPointer<QQmlEngine> qmlEngine = rig.engine->engine();
    QVERIFY(qmlEngine);
    const QPointer<PanelWindow> panel = panelOn(panelName, screen);
    QVERIFY(panel);
    QCOMPARE(rig.transport.m_attachCount, 1);
    auto* const handle = rig.transport.m_lastHandle;
    QVERIFY(handle);
    QCOMPARE(panel->window()->size(), sizeBefore);
    const PhosphorLayer::Anchors anchorsBefore = handle->m_anchors;

    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy aboutToReload(rig.engine.get(), &ShellEngine::aboutToReload);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // The output changes its mode: 1920x1080 becomes 2560x1440.
    const QRect larger(original.topLeft(), QSize(2560, 1440));
    QWindowSystemInterface::handleScreenGeometryChange(screen, larger, larger);
    QWindowSystemInterface::flushWindowSystemEvents();
    QCOMPARE(screen->size(), larger.size());
    rig.screens.emitScreensChanged();
    QVERIFY(synced.wait(2000));

    // No reload: the same engine, the same panel, no new layer surface.
    QCOMPARE(reloaded.count(), 0);
    QCOMPARE(aboutToReload.count(), 0);
    QCOMPARE(rig.engine->engine(), qmlEngine.data());
    QVERIFY(panel);
    QCOMPARE(panelOn(panelName, screen), panel.data());
    QCOMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(rig.transport.m_lastHandle, handle);

    // And the window follows: the engine asks the compositor for the new size.
    // The anchors are those of materialization.
    QCOMPARE(handle->m_desiredSize, sizeAfter);
    QCOMPARE(handle->m_anchors, anchorsBefore);

    // A screen event with no change pushes nothing.
    handle->m_desiredSize = QSize();
    rig.screens.emitScreensChanged();
    QVERIFY(synced.wait(2000));
    QCOMPARE(handle->m_desiredSize, QSize());
    QCOMPARE(reloaded.count(), 0);
}

void TestShellEngineScreens::aNewOutputGetsItsPanelsAndALostOutputLosesThem()
{
    QScreen* const first = QGuiApplication::screens().at(0);
    QScreen* const second = QGuiApplication::screens().at(1);
    Rig rig;
    rig.screens.setScreens({first});
    QVERIFY(rig.load(kBarShell));

    const QPointer<QQmlEngine> qmlEngine = rig.engine->engine();
    const QPointer<PanelWindow> firstBar = panelOn(QStringLiteral("bar"), first);
    QVERIFY(firstBar);
    QVERIFY(!panelOn(QStringLiteral("bar"), second));
    QCOMPARE(rig.transport.m_attachCount, 1);

    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // A second output arrives. It gets a bar of its own.
    rig.screens.setScreens({first, second});
    QVERIFY(synced.wait(2000));
    QCOMPARE(reloaded.count(), 0);
    QCOMPARE(rig.engine->engine(), qmlEngine.data());
    QCOMPARE(panelOn(QStringLiteral("bar"), first), firstBar.data());
    const QPointer<PanelWindow> secondBar = panelOn(QStringLiteral("bar"), second);
    QVERIFY(secondBar);
    QCOMPARE(rig.transport.m_attachCount, 2);
    QVERIFY(rig.transport.m_lastHandle);
    QCOMPARE(secondBar->window()->size(), QSize(second->size().width(), 30));
    // The bar of the new output reserves its edge for popouts there.
    QCOMPARE(rig.engine->reservedMarginsFor(second).top(), 30);

    // The second output goes away. Its panel goes with it, and the first stays.
    rig.screens.setScreens({first});
    QVERIFY(synced.wait(2000));
    QCOMPARE(reloaded.count(), 0);
    QCOMPARE(rig.engine->engine(), qmlEngine.data());
    QVERIFY(firstBar);
    QTRY_VERIFY(!secondBar);
    QCOMPARE(rig.engine->reservedMarginsFor(second).top(), 0);
    QCOMPARE(rig.engine->reservedMarginsFor(first).top(), 30);

    // And back again: one new bar, not a duplicate of the first.
    rig.screens.setScreens({first, second});
    QVERIFY(synced.wait(2000));
    QCOMPARE(materializedPanels(QStringLiteral("bar")).size(), 2);
    QCOMPARE(panelOn(QStringLiteral("bar"), first), firstBar.data());
    QCOMPARE(rig.transport.m_attachCount, 3);
    QCOMPARE(reloaded.count(), 0);
}

void TestShellEngineScreens::aPanelThatIsNotPerScreenReloadsWhenItsOutputGoes()
{
    QScreen* const first = QGuiApplication::screens().at(0);
    QScreen* const second = QGuiApplication::screens().at(1);
    Rig rig;
    rig.screens.setScreens({first, second});
    QVERIFY(rig.load(kStaticShell));
    QCOMPARE(materializedPanels(QStringLiteral("bar")).size(), 1);
    const QPointer<PanelWindow> bar = materializedPanels(QStringLiteral("bar")).constFirst();

    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // A screen event that leaves the output of the panel in place: no reload.
    rig.screens.emitScreensChanged();
    QVERIFY(synced.wait(2000));
    QCOMPARE(reloaded.count(), 0);
    QVERIFY(bar);

    // The panel sits on the primary output, and that output goes away. Its
    // surface cannot move, so this is the one screen change that rebuilds.
    rig.screens.setScreens({second});
    QVERIFY(reloaded.wait(2000));
    QCOMPARE(reloaded.count(), 1);
    QCOMPARE(synced.count(), 1);
    QTRY_VERIFY(!bar);
    QTRY_COMPARE(materializedPanels(QStringLiteral("bar")).size(), 1);
}

void TestShellEngineScreens::aPanelThatIsNotMappedHasNoSurface()
{
    Rig rig;
    QVERIFY(rig.load(kUnmappedShell));

    // No surface, no window and no attach for a panel that starts unmapped.
    QCOMPARE(rig.transport.m_attachCount, 0);
    QVERIFY(materializedPanels(QStringLiteral("overlay")).isEmpty());

    // The first `mapped: true` gives it a surface. The engine does that from
    // the event loop, not inside the change signal of the panel.
    rig.state.setOpen(true);
    QCOMPARE(rig.transport.m_attachCount, 0);
    QTRY_COMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(materializedPanels(QStringLiteral("overlay")).size(), 1);
    const QPointer<PanelWindow> overlay = materializedPanels(QStringLiteral("overlay")).constFirst();
    QVERIFY(overlay->mapped());
    const QPointer<QQuickWindow> window = qobject_cast<QQuickWindow*>(overlay->window());
    QVERIFY(window);
    QVERIFY(window->isVisible());

    // After that, false hides the surface and true shows the same one again.
    rig.state.setOpen(false);
    QVERIFY(overlay);
    QVERIFY(!window->isVisible());
    rig.state.setOpen(true);
    QVERIFY(window->isVisible());
    QCOMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(qobject_cast<QQuickWindow*>(overlay->window()), window.data());
}

void TestShellEngineScreens::aRootPanelThatIsNotMappedGetsItsSurfaceLater()
{
    // The QML root is itself the panel. A walk of the children of the root never returns the root.
    constexpr auto kUnmappedRootShell = R"(
import QtQuick
import Phosphor.Shell

PanelWindow {
    objectName: "rootPanel"
    edge: PanelWindow.Top
    thickness: 30
    mapped: testState.open
}
)";
    Rig rig;
    QVERIFY(rig.load(kUnmappedRootShell));
    QCOMPARE(rig.transport.m_attachCount, 0);
    QSignalSpy failed(rig.engine.get(), &ShellEngine::failed);

    rig.state.setOpen(true);
    QTRY_COMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(materializedPanels(QStringLiteral("rootPanel")).size(), 1);
    QCOMPARE(failed.count(), 0);
    QVERIFY(rig.engine->engine());
    QCOMPARE(rig.engine->reservedMarginsFor(QGuiApplication::primaryScreen()).top(), 30);
}

void TestShellEngineScreens::aHiddenPanelReservesNoMargin()
{
    constexpr auto kToggledBarShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "bar"
        edge: PanelWindow.Top
        thickness: 30
        mapped: testState.open
    }
}
)";
    Rig rig;
    rig.state.setOpen(true);
    QVERIFY(rig.load(kToggledBarShell));
    QScreen* const primary = QGuiApplication::primaryScreen();
    QCOMPARE(rig.engine->reservedMarginsFor(primary).top(), 30);

    // A popout is not inset by a bar that is not on the screen.
    rig.state.setOpen(false);
    QCOMPARE(rig.engine->reservedMarginsFor(primary).top(), 0);
    rig.state.setOpen(true);
    QCOMPARE(rig.engine->reservedMarginsFor(primary).top(), 30);
}

void TestShellEngineScreens::aPanelClosedByTheCompositorComesBack()
{
    QScreen* const screen = QGuiApplication::screens().at(0);
    Rig rig;
    rig.screens.setScreens({screen});
    QVERIFY(rig.load(kBarShell));
    const QPointer<PanelWindow> bar = panelOn(QStringLiteral("bar"), screen);
    QVERIFY(bar);
    const QPointer<QQuickWindow> window = qobject_cast<QQuickWindow*>(bar->window());
    QVERIFY(window && window->isVisible());
    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // A compositor may close a layer surface when its output changes under
    // it. The platform plugin then closes the window. No reload recreates
    // the panel any more, so the sync shows it again.
    window->close();
    QVERIFY(!window->isVisible());
    rig.screens.emitScreensChanged();
    QVERIFY(synced.wait(2000));
    QVERIFY(bar);
    QVERIFY(window->isVisible());
    QCOMPARE(reloaded.count(), 0);
}

void TestShellEngineScreens::aShellWithNoOutputKeepsItsPanelsAndAFailedShellBuildsAgain()
{
    constexpr auto kRootPanelShell = R"(
import QtQuick
import Phosphor.Shell

PanelWindow {
    objectName: "rootPanel"
    edge: PanelWindow.Top
    thickness: 30
}
)";
    QScreen* const first = QGuiApplication::screens().at(0);

    // Every output goes, and one comes back: the shell is still there.
    {
        Rig rig;
        rig.screens.setScreens({first});
        QVERIFY(rig.load(kRootPanelShell));
        QSignalSpy failed(rig.engine.get(), &ShellEngine::failed);
        QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);
        rig.screens.setScreens({});
        QTest::qWait(300);
        QCOMPARE(failed.count(), 0);
        QVERIFY(rig.engine->engine());
        rig.screens.setScreens({first});
        QVERIFY(synced.wait(2000));
        QCOMPARE(materializedPanels(QStringLiteral("rootPanel")).size(), 1);
        QVERIFY(rig.engine->engine());
    }

    // A shell that could not build, because it had no output for its root
    // panel, builds when an output arrives.
    {
        Rig rig;
        rig.screens.setScreens({});
        QVERIFY(!rig.load(kRootPanelShell));
        QVERIFY(!rig.engine->engine());
        QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
        rig.screens.setScreens({first});
        QVERIFY(reloaded.wait(2000));
        QVERIFY(rig.engine->engine());
        QCOMPARE(materializedPanels(QStringLiteral("rootPanel")).size(), 1);
    }
}

void TestShellEngineScreens::perScreenPanelsCountFollowsTheEngine()
{
    constexpr auto kCountShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PerScreenPanels {
        id: panels
        model: PhosphorShell.screens
        onCountChanged: testState.count = count
        Component.onCompleted: testState.count = count
        delegate: PanelWindow {
            objectName: "bar"
            edge: PanelWindow.Top
            thickness: 30
        }
    }
}
)";
    QScreen* const first = QGuiApplication::screens().at(0);
    QScreen* const second = QGuiApplication::screens().at(1);
    Rig rig;
    rig.screens.setScreens({first, second});
    QVERIFY(rig.load(kCountShell));
    QCOMPARE(rig.state.count(), 2);

    // The engine removes the adopted panel of the output that went away, and
    // the count of its PerScreenPanels says so.
    rig.screens.setScreens({first});
    QTRY_COMPARE(rig.state.count(), 1);
    rig.screens.setScreens({first, second});
    QTRY_COMPARE(rig.state.count(), 2);
}

void TestShellEngineScreens::aRootPanelThatFailsLaterEndsWithFailedOnly()
{
    // The root panel waits for `mapped`, and its child bar has a surface from the start.
    constexpr auto kUnmappedRootShell = R"(
import QtQuick
import Phosphor.Shell

PanelWindow {
    objectName: "rootPanel"
    edge: PanelWindow.Top
    thickness: 30
    mapped: testState.open
    PanelWindow {
        objectName: "bar"
        edge: PanelWindow.Bottom
        thickness: 20
    }
}
)";
    Rig rig;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("nested inside another PanelWindow")));
    QVERIFY(rig.load(kUnmappedRootShell));
    QCOMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(materializedPanels(QStringLiteral("bar")).size(), 1);
    const QPointer<QQuickWindow> barWindow =
        qobject_cast<QQuickWindow*>(materializedPanels(QStringLiteral("bar")).constFirst()->window());
    QVERIFY(barWindow);
    QSignalSpy failed(rig.engine.get(), &ShellEngine::failed);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // The root panel asks for its surface in the middle of a screen sync, and
    // the compositor rejects that surface. To get there: the sync shows the
    // bar again after the compositor closed it, and that moment opens the
    // root. The engine cannot run without its root. It tears down, failed()
    // is its last word, and the sync that was running reports nothing more.
    barWindow->close();
    QObject::connect(barWindow.data(), &QWindow::visibleChanged, rig.engine.get(), [&rig](bool visible) {
        if (visible && !rig.state.open()) {
            rig.transport.rejectNextAttach();
            rig.state.setOpen(true);
        }
    });
    rig.screens.emitScreensChanged();
    QVERIFY(failed.wait(2000));
    QCOMPARE(failed.count(), 1);
    QVERIFY(!rig.engine->engine());
    QTest::qWait(250);
    QCOMPARE(synced.count(), 0);
    QCOMPARE(failed.count(), 1);
    QVERIFY(materializedPanels(QStringLiteral("rootPanel")).isEmpty());
}

void TestShellEngineScreens::aLatePanelInsideAMaterializedPanelGetsItsSurface()
{
    // The outer panel has a surface, so it is no longer under the QML root.
    // A walk from the root does not reach the panel inside it.
    constexpr auto kNestedShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "outer"
        edge: PanelWindow.Top
        thickness: 30
        PanelWindow {
            objectName: "inner"
            edge: PanelWindow.Bottom
            thickness: 20
            mapped: testState.open
        }
    }
}
)";
    Rig rig;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("nested inside another PanelWindow")));
    QVERIFY(rig.load(kNestedShell));
    QCOMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(materializedPanels(QStringLiteral("outer")).size(), 1);

    rig.state.setOpen(true);
    QTRY_COMPARE(rig.transport.m_attachCount, 2);
    QCOMPARE(rig.engine->reservedMarginsFor(QGuiApplication::primaryScreen()).bottom(), 20);
}

namespace {
int g_fillFallbackWarnings = 0;
QtMessageHandler g_previousHandler = nullptr;
void countFillFallback(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (message.contains(QLatin1String("Falling back to Fill"))) {
        ++g_fillFallbackWarnings;
    }
    if (g_previousHandler) {
        g_previousHandler(type, context, message);
    }
}
} // namespace

void TestShellEngineScreens::aWaitingPanelWarnsOnce()
{
    // A panel that waits for `mapped` comes through the engine at load and
    // at each sync. Its configuration warning belongs in the log once.
    constexpr auto kWarningShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "waiting"
        edge: PanelWindow.Top
        thickness: 30
        alignment: PanelWindow.Start
        mapped: testState.open
    }
}
)";
    g_fillFallbackWarnings = 0;
    g_previousHandler = qInstallMessageHandler(countFillFallback);
    const auto restore = qScopeGuard([] {
        qInstallMessageHandler(g_previousHandler);
        g_previousHandler = nullptr;
    });
    Rig rig;
    QVERIFY(rig.load(kWarningShell));
    QCOMPARE(g_fillFallbackWarnings, 1);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);
    for (int i = 0; i < 3; ++i) {
        rig.screens.emitScreensChanged();
        QVERIFY(synced.wait(2000));
    }
    rig.state.setOpen(true);
    QTRY_COMPARE(rig.transport.m_attachCount, 1);
    QCOMPARE(g_fillFallbackWarnings, 1);
}

void TestShellEngineScreens::thePanelsOfALostOutputHideAtOnceAndComeBackWithIt()
{
    QScreen* const first = QGuiApplication::screens().at(0);
    QScreen* const second = QGuiApplication::screens().at(1);
    Rig rig;
    rig.screens.setScreens({first, second});
    QVERIFY(rig.load(kBarShell));
    const QPointer<PanelWindow> secondBar = panelOn(QStringLiteral("bar"), second);
    QVERIFY(secondBar);
    const QPointer<QQuickWindow> window = qobject_cast<QQuickWindow*>(secondBar->window());
    QVERIFY(window && window->isVisible());
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // The output leaves the list. Its bar is hidden in the same turn, before
    // the debounced sync: Qt moves the window of a removed screen to another
    // screen, and a visible bar would map there with its exclusive zone.
    rig.screens.setScreens({first});
    QVERIFY(!window->isVisible());
    // A panel that toggles `mapped` before the sync stays hidden too.
    secondBar->setMapped(false);
    secondBar->setMapped(true);
    QVERIFY(!window->isVisible());

    // The output is back before the sync ran. The sync keeps the panel, so it
    // has to show it again.
    rig.screens.setScreens({first, second});
    QVERIFY(synced.wait(2000));
    QVERIFY(secondBar);
    QCOMPARE(panelOn(QStringLiteral("bar"), second), secondBar.data());
    QVERIFY(window->isVisible());
    QCOMPARE(rig.transport.m_attachCount, 2);
}

void TestShellEngineScreens::aRaisedPanelStacksOnTheOverlayLayerAndKeepsItsZone_data()
{
    QTest::addColumn<bool>("raisedAtLoad");
    QTest::newRow("raised later") << false;
    QTest::newRow("raised at load") << true;
}

void TestShellEngineScreens::aRaisedPanelStacksOnTheOverlayLayerAndKeepsItsZone()
{
    QFETCH(bool, raisedAtLoad);

    QScreen* const screen = QGuiApplication::screens().at(0);
    Rig rig;
    rig.screens.setScreens({screen});
    rig.state.setOpen(raisedAtLoad);
    QVERIFY(rig.load(kRaisedShell));

    const QList<PanelWindow*> panels = materializedPanels(QStringLiteral("bar"));
    QCOMPARE(panels.size(), 1);
    const QPointer<PanelWindow> panel = panels.front();
    QCOMPARE(rig.transport.m_attachCount, 1);
    auto* const handle = rig.transport.m_lastHandle;
    QVERIFY(handle);
    // The surface attaches on the layer the panel rests on, with that layer's zone.
    QCOMPARE(rig.transport.m_lastArgs.layer, PhosphorLayer::Layer::Top);
    QCOMPARE(rig.transport.m_lastArgs.exclusiveZone, 30);
    const int zoneBefore = handle->m_exclusiveZone;

    if (!raisedAtLoad) {
        rig.state.setOpen(true);
    }
    QCOMPARE(panel->stackingLayer(), PanelWindow::LayerOverlay);
    QCOMPARE(handle->m_layer, PhosphorLayer::Layer::Overlay);
    QCOMPARE(handle->m_exclusiveZone, zoneBefore);

    rig.state.setOpen(false);
    QCOMPARE(panel->stackingLayer(), PanelWindow::LayerTop);
    QCOMPARE(handle->m_layer, PhosphorLayer::Layer::Top);
    QCOMPARE(handle->m_exclusiveZone, zoneBefore);
    QCOMPARE(rig.transport.m_attachCount, 1);
}

void TestShellEngineScreens::aHeldReloadWaits()
{
    Rig rig;
    rig.screens.setScreens({QGuiApplication::screens().at(0)});
    QVERIFY(rig.load(kStaticShell));
    const QPointer<QQmlEngine> before = rig.engine->engine();
    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy failed(rig.engine.get(), &ShellEngine::failed);

    // The end of a hold with no waiting reload starts none.
    rig.engine->setReloadHeld(true);
    rig.engine->setReloadHeld(false);
    QTest::qWait(300);
    QCOMPARE(reloaded.count(), 0);

    // Two requests in the hold make one reload after it.
    rig.engine->setReloadHeld(true);
    rig.engine->requestReload();
    QTest::qWait(300);
    rig.engine->requestReload();
    QTest::qWait(300);
    QCOMPARE(reloaded.count(), 0);
    QCOMPARE(rig.engine->engine(), before.data());
    rig.engine->setReloadHeld(false);
    QTRY_COMPARE(reloaded.count(), 1);
    QVERIFY(!before);
    QTest::qWait(300);
    QCOMPARE(reloaded.count(), 1);

    // A hold does not stop the repair of a shell whose build failed.
    QFile file(rig.dir.filePath(QStringLiteral("shell.qml")));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("import QtQuick\nItem { broken");
    file.close();
    QTRY_COMPARE_GE(failed.count(), 1);
    rig.engine->setReloadHeld(true);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(kStaticShell);
    file.close();
    QTRY_COMPARE_GE(reloaded.count(), 2);
}

void TestShellEngineScreens::aHeldReloadKeepsTheOtherPanelsOnTheirOutputs()
{
    constexpr auto kMixedShell = R"(
import QtQuick
import Phosphor.Shell

Item {
    PanelWindow {
        objectName: "static"
        edge: PanelWindow.Bottom
        thickness: 20
    }
    PerScreenPanels {
        model: PhosphorShell.screens
        delegate: PanelWindow {
            objectName: "bar"
            edge: PanelWindow.Top
            thickness: 30
        }
    }
}
)";
    QScreen* const first = QGuiApplication::screens().at(0);
    QScreen* const second = QGuiApplication::screens().at(1);
    Rig rig;
    rig.screens.setScreens({first});
    QVERIFY(rig.load(kMixedShell));
    QCOMPARE(materializedPanels(QStringLiteral("static")).size(), 1);
    const QPointer<PanelWindow> fixed = materializedPanels(QStringLiteral("static")).constFirst();
    QVERIFY(fixed->window()->isVisible());
    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    QSignalSpy synced(rig.engine.get(), &ShellEngine::screensSynced);

    // The output of the static panel goes away in the hold. That panel hides,
    // and the new output still gets its bar.
    rig.engine->setReloadHeld(true);
    rig.screens.setScreens({second});
    QVERIFY(synced.wait(2000));
    QCOMPARE(reloaded.count(), 0);
    QVERIFY(fixed);
    QVERIFY(!fixed->window()->isVisible());
    QVERIFY(panelOn(QStringLiteral("bar"), second));
    QTRY_COMPARE(materializedPanels(QStringLiteral("bar")).size(), 1);

    // The end of the hold places the static panel again.
    rig.engine->setReloadHeld(false);
    QTRY_COMPARE(reloaded.count(), 1);
    QTRY_VERIFY(!fixed);
    QCOMPARE(materializedPanels(QStringLiteral("static")).size(), 1);
    QVERIFY(materializedPanels(QStringLiteral("static")).constFirst()->window()->isVisible());
    QCOMPARE(rig.engine->reservedMarginsFor(second).bottom(), 20);
}

void TestShellEngineScreens::aWaitingReloadRunsWhenTheShellFails()
{
    constexpr auto kUnmappedRootShell = R"(
import QtQuick
import Phosphor.Shell

PanelWindow {
    objectName: "bar"
    edge: PanelWindow.Top
    thickness: 30
    mapped: testState.open
}
)";
    Rig rig;
    QVERIFY(rig.load(kUnmappedRootShell));
    QSignalSpy failed(rig.engine.get(), &ShellEngine::failed);
    QSignalSpy reloaded(rig.engine.get(), &ShellEngine::reloaded);
    rig.engine->setReloadHeld(true);
    rig.engine->requestReload();
    QTest::qWait(300);
    QCOMPARE(reloaded.count(), 0);

    // The scene that would end the hold goes, so the reload does not wait.
    rig.transport.rejectNextAttach();
    rig.state.setOpen(true);
    QTRY_COMPARE(failed.count(), 1);
    QTRY_COMPARE(reloaded.count(), 1);
    QCOMPARE(materializedPanels(QStringLiteral("bar")).size(), 1);
}

QTEST_MAIN(TestShellEngineScreens)

#include "test_shellengine_screens.moc"
