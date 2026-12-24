// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLock/LockSurfaceWindow.h>

#include <PhosphorWayland/LockSurface.h>
#include <PhosphorWayland/SessionLock.h>

#include <QGuiApplication>
#include <QColor>
#include <QLoggingCategory>
#include <QScreen>

Q_LOGGING_CATEGORY(lcLockSurfaceWindow, "phosphorshelllock.surface")

namespace PhosphorShellLock {

LockSurfaceWindow::LockSurfaceWindow(QWindow* parent)
    : QQuickWindow(parent)
{
    // The void ground as the window's clear color,
    // so the first frame the compositor presents is never a white flash
    // before QML paints.
    setColor(QColor(0x05, 0x09, 0x16));
    // Marks the window BEFORE any show: the platform window's role is
    // decided at creation.
    m_surface = PhosphorWayland::LockSurface::get(this);
    if (m_surface) {
        connect(m_surface, &PhosphorWayland::LockSurface::configuredChanged, this,
                &LockSurfaceWindow::configuredChanged);
    }
}

LockSurfaceWindow::~LockSurfaceWindow() = default;

QScreen* LockSurfaceWindow::screen() const
{
    return QWindow::screen();
}

/// Qt takes a screen out of screens() first, and deletes it later.
static bool isConnected(const QScreen* screen)
{
    return screen && QGuiApplication::screens().contains(screen);
}

void LockSurfaceWindow::setScreen(QScreen* screen)
{
    // QML writes null when the screen that it bound is destroyed. The primary
    // screen has a lock surface of its own, so it must not take over here.
    if (!screen && m_screenChosen && !isConnected(m_chosenScreen))
        return;
    m_screenChosen = true;
    m_chosenScreen = screen ? screen : QGuiApplication::primaryScreen();
    if (m_visibleWanted && !m_building)
        setWindowVisible(true);
    else
        coverScreen();
}

bool LockSurfaceWindow::coverScreen()
{
    // The output of a visible lock surface is fixed.
    if (!m_screenChosen || isVisible())
        return true;
    if (!isConnected(m_chosenScreen))
        return false;
    if (m_surface)
        m_surface->setScreen(m_chosenScreen);
    QWindow::setScreen(m_chosenScreen);
    // Qt creates a window on the screen that holds the center of its geometry,
    // whatever setScreen() said. A window without a position thus goes to the
    // screen at 0,0, and its lock surface to that output.
    setGeometry(m_chosenScreen->geometry());
    return true;
}

void LockSurfaceWindow::setWindowVisible(bool visible)
{
    m_visibleWanted = visible;
    if (m_building)
        return;
    // The screens can have changed since setScreen().
    if (visible && !coverScreen()) {
        // Qt would show the window on another output, which has a lock surface
        // of its own. A second one there ends the client.
        qCWarning(lcLockSurfaceWindow) << "The screen of the LockSurface is gone; not showing it";
        return;
    }
    // coverScreen() changes the screen and the geometry, and a binding on them
    // can write `visible` again. That later value is done already.
    if (m_visibleWanted != visible)
        return;
    m_visibleWanted = false;
    setVisible(visible);
}

void LockSurfaceWindow::classBegin()
{
    m_building = true;
}

void LockSurfaceWindow::componentComplete()
{
    m_building = false;
    if (m_visibleWanted)
        setWindowVisible(true);
}

bool LockSurfaceWindow::isConfigured() const
{
    return m_surface && m_surface->isConfigured();
}

bool LockSurfaceWindow::canExist() const
{
    return PhosphorWayland::SessionLock::canCreateSurfaces();
}

void LockSurfaceWindow::showEvent(QShowEvent* event)
{
    if (!canExist()) {
        // Queued rather than inline: this runs inside QWindow::setVisible,
        // which must finish before the window's visibility flips back.
        qCWarning(lcLockSurfaceWindow) << "LockSurface shown while no session lock is held; refusing";
        Q_EMIT refused();
        QMetaObject::invokeMethod(
            this,
            [this]() {
                hide();
            },
            Qt::QueuedConnection);
    }
    QQuickWindow::showEvent(event);
}

} // namespace PhosphorShellLock
