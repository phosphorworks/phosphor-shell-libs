// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLock/LockSurfaceWindow.h>

#include <PhosphorWayland/LockSurface.h>
#include <PhosphorWayland/SessionLock.h>

#include <QColor>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QScreen>

Q_LOGGING_CATEGORY(lcLockSurfaceWindow, "phosphorshelllock.surface")

namespace PhosphorShellLock {

LockSurfaceWindow::LockSurfaceWindow(QWindow* parent)
    : QQuickWindow(parent)
{
    // The void ground as the window's clear colour,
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

/// Qt creates a window on the screen that holds the center of its geometry,
/// whatever setScreen() said. A window without a position thus goes to the
/// screen at 0,0, and its lock surface to that output.
static void coverScreen(QWindow& window, const PhosphorWayland::LockSurface* surface)
{
    QScreen* const target = surface ? surface->screen() : nullptr;
    if (!target || !QGuiApplication::screens().contains(target))
        return;
    // The geometry alone does not change the screen of a created window on Wayland.
    window.setScreen(target);
    window.setGeometry(target->geometry());
}

void LockSurfaceWindow::setScreen(QScreen* screen)
{
    // LockSurface gets each screen, also the one that the window already has:
    // Qt can move the window to another screen before the show.
    if (m_surface)
        m_surface->setScreen(screen);
    else
        QWindow::setScreen(screen);
    if (!isVisible())
        coverScreen(*this, m_surface);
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
    // The screens can have moved since setScreen(). The lock surface requests
    // its output after this event.
    coverScreen(*this, m_surface);
    QQuickWindow::showEvent(event);
}

} // namespace PhosphorShellLock
