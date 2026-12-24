// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// LockSurface's one hard rule: it refuses to exist while no session lock
// is held. Under the offscreen platform there is no Wayland integration,
// so PhosphorWayland::SessionLock::canCreateSurfaces() is false and a show
// must be refused: the window reports it and hides itself. Built through a
// QQmlEngine, the way the shell builds it, so the QML registration of the
// type (`Phosphor.Lock.LockSurface`) is exercised as well.

#include <PhosphorShellLock/LockSurfaceWindow.h>

#include <PhosphorWayland/LockSurface.h>
#include <PhosphorWayland/SessionLock.h>

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QTest>
// Private Qt GUI: Qt has no public API that moves or removes a screen.
#include <qpa/qplatformnativeinterface.h>
#include <qpa/qwindowsysteminterface.h>

using PhosphorShellLock::LockSurfaceWindow;

class TestLockSurfaceWindow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void noLockIsHeldOffscreen();
    void windowIsMarkedAsALockSurface();
    void showIsRefusedWithoutALock();
    void qmlTypeBuildsAndRefuses();
    void eachScreenReachesTheLockSurface();
    void qmlShowsTheWindowAfterItsPropertiesAreSet();
    void hideDuringTheChangeOfTheScreenWins();
    void screensMoveBeforeTheShow();
    void screenSetWhileVisibleCountsFromTheNextShow();
    void screenGoesAwayBeforeTheShow();
};

void TestLockSurfaceWindow::noLockIsHeldOffscreen()
{
    // The premise of the other cases: no compositor, no lock.
    QVERIFY(!PhosphorWayland::SessionLock::canCreateSurfaces());
    QVERIFY(!PhosphorWayland::SessionLock::isSupported());
}

void TestLockSurfaceWindow::windowIsMarkedAsALockSurface()
{
    LockSurfaceWindow window;
    // The marker the QPA plugin keys on, set at construction so it precedes
    // the platform window's creation.
    QVERIFY(window.property(PhosphorWayland::LockSurfaceProps::IsSessionLock).toBool());
    QVERIFY(PhosphorWayland::LockSurface::find(&window) != nullptr);
    QVERIFY(!window.isConfigured());
    QVERIFY(!window.canExist());
}

void TestLockSurfaceWindow::showIsRefusedWithoutALock()
{
    LockSurfaceWindow window;
    QSignalSpy refused(&window, &LockSurfaceWindow::refused);
    window.show();
    QCOMPARE(refused.count(), 1);
    // The hide is queued behind the show that is still unwinding.
    QTRY_VERIFY(!window.isVisible());
}

void TestLockSurfaceWindow::qmlTypeBuildsAndRefuses()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(QByteArrayLiteral("import Phosphor.Lock\n"
                                        "LockSurface { visible: true }\n"),
                      QUrl(QStringLiteral("qrc:/test/lock.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY(object);
    auto* window = qobject_cast<LockSurfaceWindow*>(object.get());
    QVERIFY(window);
    QTRY_VERIFY(!window->isVisible());
}

/// The screen that the window already has must reach the lock surface too. Without it, the lock surface requests the
/// output where Qt puts the window.
void TestLockSurfaceWindow::eachScreenReachesTheLockSurface()
{
    const QList<QScreen*> screens = QGuiApplication::screens();
    QCOMPARE(screens.size(), 2);
    for (QScreen* const screen : screens) {
        LockSurfaceWindow window;
        window.setScreen(screen);
        QCOMPARE(PhosphorWayland::LockSurface::find(&window)->screen(), screen);
        QCOMPARE(window.screen(), screen);
        // Qt chooses the screen again when it creates the window.
        window.create();
        QCOMPARE(window.screen(), screen);
    }
}

void TestLockSurfaceWindow::qmlShowsTheWindowAfterItsPropertiesAreSet()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(QByteArrayLiteral("import Phosphor.Lock\n"
                                        "LockSurface { visible: true }\n"),
                      QUrl(QStringLiteral("qrc:/test/lock.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    const std::unique_ptr<QObject> object(component.beginCreate(engine.rootContext()));
    auto* const window = qobject_cast<LockSurfaceWindow*>(object.get());
    QVERIFY(window);
    QSignalSpy refused(window, &LockSurfaceWindow::refused);
    QVERIFY(!window->isVisible());
    window->setScreen(QGuiApplication::screens().last());
    component.completeCreate();
    // The show ran, and there is no lock.
    QCOMPARE(refused.count(), 1);
    QCOMPARE(PhosphorWayland::LockSurface::find(window)->screen(), QGuiApplication::screens().last());
    QCOMPARE(window->screen(), QGuiApplication::screens().last());
    QTRY_VERIFY(!window->isVisible());
    // After the creation, the property acts at once.
    QVERIFY(window->setProperty("visible", true));
    QCOMPARE(refused.count(), 2);
}

/// The screens change places between setScreen() and the show.
void TestLockSurfaceWindow::screensMoveBeforeTheShow()
{
    QScreen* const first = QGuiApplication::screens().first();
    QScreen* const last = QGuiApplication::screens().last();
    const QRect firstGeometry = first->geometry();
    const QRect lastGeometry = last->geometry();
    const auto move = [](QScreen* screen, const QRect& geometry) {
        QWindowSystemInterface::handleScreenGeometryChange(screen, geometry, geometry);
        QCoreApplication::processEvents();
    };
    const auto restore = qScopeGuard([&]() {
        move(first, firstGeometry);
        move(last, lastGeometry);
    });
    LockSurfaceWindow window;
    window.setScreen(last);
    move(first, QRect(lastGeometry.width(), 0, firstGeometry.width(), firstGeometry.height()));
    move(last, QRect(0, 0, lastGeometry.width(), lastGeometry.height()));
    QCOMPARE(last->geometry().topLeft(), QPoint(0, 0));
    window.setWindowVisible(true);
    QCOMPARE(window.screen(), last);
    QTRY_VERIFY(!window.isVisible());
}

/// A binding of `visible` can depend on the screen, which changes at the show.
void TestLockSurfaceWindow::hideDuringTheChangeOfTheScreenWins()
{
    QScreen* const first = QGuiApplication::screens().first();
    QScreen* const last = QGuiApplication::screens().last();
    LockSurfaceWindow window;
    window.setScreen(first);
    window.setWindowVisible(true);
    window.setScreen(last);
    QTRY_VERIFY(!window.isVisible());
    connect(&window, &QWindow::screenChanged, &window, [&window]() {
        window.setWindowVisible(false);
    });
    window.setWindowVisible(true);
    QCOMPARE(window.screen(), last);
    QVERIFY(!window.isVisible());
}

void TestLockSurfaceWindow::screenSetWhileVisibleCountsFromTheNextShow()
{
    QScreen* const first = QGuiApplication::screens().first();
    QScreen* const last = QGuiApplication::screens().last();
    LockSurfaceWindow window;
    window.setScreen(first);
    window.setWindowVisible(true);
    QVERIFY(window.isVisible());
    window.setScreen(last);
    QCOMPARE(window.screen(), first);
    QTRY_VERIFY(!window.isVisible());
    window.setWindowVisible(true);
    QCOMPARE(window.screen(), last);
    QCOMPARE(PhosphorWayland::LockSurface::find(&window)->screen(), last);
    QTRY_VERIFY(!window.isVisible());
}

/// Give the offscreen platform a configuration with the first screen only.
static void removeSecondScreen()
{
    QPlatformNativeInterface* const native = QGuiApplication::platformNativeInterface();
    using SetConfiguration = void (*)(const QJsonObject&, QPlatformNativeInterface*);
    const auto setConfiguration =
        reinterpret_cast<SetConfiguration>(native->nativeResourceForIntegration("setConfiguration"));
    QVERIFY(setConfiguration);
    const QScreen* const first = QGuiApplication::screens().first();
    const QRect geometry = first->geometry();
    const QJsonObject screen{{QStringLiteral("name"), first->name()},
                             {QStringLiteral("x"), geometry.x()},
                             {QStringLiteral("y"), geometry.y()},
                             {QStringLiteral("width"), geometry.width()},
                             {QStringLiteral("height"), geometry.height()}};
    setConfiguration({{QStringLiteral("screens"), QJsonArray{screen}}}, native);
}

/// Qt moves the window of a screen that is gone to the primary screen, which has a lock surface of its own. The last
/// case, because the screen does not come back.
void TestLockSurfaceWindow::screenGoesAwayBeforeTheShow()
{
    QScreen* const last = QGuiApplication::screens().last();
    LockSurfaceWindow window;
    QSignalSpy refused(&window, &LockSurfaceWindow::refused);
    window.setScreen(last);
    // Qt tells of the removal before it deletes the screen. QML can write null then.
    connect(qApp, &QGuiApplication::screenRemoved, &window, [&window]() {
        window.setScreen(nullptr);
        window.setWindowVisible(true);
        QVERIFY(!window.isVisible());
    });
    removeSecondScreen();
    QCOMPARE(QGuiApplication::screens().size(), 1);
    window.setWindowVisible(true);
    QVERIFY(!window.isVisible());
    // QML writes null to a property that it bound to the screen.
    window.setScreen(nullptr);
    window.setWindowVisible(true);
    QVERIFY(!window.isVisible());
    // The window did not even try to show.
    QCOMPARE(refused.count(), 0);
    // It shows with a screen that exists.
    window.setScreen(QGuiApplication::primaryScreen());
    QCOMPARE(refused.count(), 1);
    QTRY_VERIFY(!window.isVisible());
}

QTEST_MAIN(TestLockSurfaceWindow)
#include "test_locksurfacewindow.moc"
