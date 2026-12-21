// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "WindowThumbnail.h"
#include "LiveCaptureCoordinator.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QTransform>

#include <algorithm>
#include <utility>

namespace {

constexpr int kDefaultRefreshIntervalMs = 200;
constexpr int kMaxRefreshIntervalMs = 60000;
constexpr int kConstraintBackoffMinMs = 16;
constexpr int kMaxImmediateConstraintRetries = 4;

} // namespace

WindowThumbnail::WindowThumbnail(QQuickItem* parent)
    : QQuickItem(parent)
    , m_refreshIntervalMs(kDefaultRefreshIntervalMs)
{
    setFlag(ItemHasContents, true);
    setSmooth(true);
    connect(this, &QQuickItem::smoothChanged, this, &QQuickItem::update);

    m_refreshTimer.setSingleShot(true);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WindowThumbnail::captureNextFrame);

    if (QQuickWindow* win = window()) {
        watchWindow(win);
    }
}

WindowThumbnail::~WindowThumbnail()
{
    stopSession(false);
    unbindCoordinator();
    if (m_watchedWindow) {
        disconnect(m_watchedWindow, nullptr, this, nullptr);
        m_watchedWindow.clear();
    }
}

QString WindowThumbnail::windowId() const
{
    return m_windowId;
}

void WindowThumbnail::setWindowId(const QString& windowId)
{
    if (m_windowId == windowId) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_windowId = windowId;
    stopSession(true);
    if (!self) {
        return;
    }
    Q_EMIT windowIdChanged();
    if (self) {
        updateCaptureState();
    }
}

QString WindowThumbnail::screenName() const
{
    return m_screenName;
}

void WindowThumbnail::setScreenName(const QString& screenName)
{
    if (m_screenName == screenName) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_screenName = screenName;
    stopSession(true);
    if (!self) {
        return;
    }
    Q_EMIT screenNameChanged();
    if (self) {
        updateCaptureState();
    }
}

bool WindowThumbnail::isActive() const noexcept
{
    return m_active;
}

void WindowThumbnail::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_active = active;
    Q_EMIT activeChanged();
    if (self) {
        updateCaptureState();
    }
}

int WindowThumbnail::refreshIntervalMs() const noexcept
{
    return m_refreshIntervalMs;
}

void WindowThumbnail::setRefreshIntervalMs(int intervalMs)
{
    const int clamped = std::clamp(intervalMs, 0, kMaxRefreshIntervalMs);
    if (m_refreshIntervalMs == clamped) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_refreshIntervalMs = clamped;
    Q_EMIT refreshIntervalMsChanged();
    if (self && m_refreshTimer.isActive()) {
        m_refreshTimer.start(m_refreshIntervalMs);
    }
}

bool WindowThumbnail::hasFrame() const noexcept
{
    return m_hasFrame;
}

WindowThumbnail::Status WindowThumbnail::status() const noexcept
{
    return m_status;
}

QSize WindowThumbnail::sourceSize() const noexcept
{
    return m_sourceSize;
}

WindowThumbnail::FillMode WindowThumbnail::fillMode() const noexcept
{
    return m_fillMode;
}

void WindowThumbnail::setFillMode(FillMode fillMode)
{
    if (m_fillMode == fillMode) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_fillMode = fillMode;
    Q_EMIT fillModeChanged();
    if (self) {
        update();
    }
}

bool WindowThumbnail::paintCursors() const noexcept
{
    return m_paintCursors;
}

void WindowThumbnail::setPaintCursors(bool paintCursors)
{
    if (m_paintCursors == paintCursors) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    m_paintCursors = paintCursors;
    Q_EMIT paintCursorsChanged();
    if (self && m_session) {
        stopSession(false);
        updateCaptureState();
    }
}

void WindowThumbnail::setCoordinator(LiveCaptureCoordinator* coordinator)
{
    if (m_customCoordinator == coordinator) {
        return;
    }
    const QPointer<WindowThumbnail> self(this);
    stopSession(true);
    if (!self) {
        return;
    }
    unbindCoordinator();
    m_customCoordinator = coordinator;
    updateCaptureState();
}

LiveCaptureCoordinator* WindowThumbnail::coordinator() const noexcept
{
    return m_customCoordinator.data();
}

QImage WindowThumbnail::latestFrame() const
{
    return m_frame;
}

bool WindowThumbnail::hasActiveSession() const noexcept
{
    return m_session != nullptr && !m_session->isStopped();
}

QImage WindowThumbnail::applyInverseTransform(const QImage& image,
                                              PhosphorWayland::ExtImageCopyCaptureFrame::BufferTransform transform)
{
    using Transform = PhosphorWayland::ExtImageCopyCaptureFrame::BufferTransform;
    if (image.isNull() || transform == Transform::Normal) {
        return image;
    }
    switch (transform) {
    case Transform::Normal:
        return image;
    case Transform::Rotated90:
        return image.transformed(QTransform().rotate(90));
    case Transform::Rotated180:
        return image.transformed(QTransform().rotate(180));
    case Transform::Rotated270:
        return image.transformed(QTransform().rotate(270));
    case Transform::Flipped:
        return image.flipped(Qt::Horizontal);
    case Transform::Flipped90:
        return image.transformed(QTransform().rotate(90)).flipped(Qt::Horizontal);
    case Transform::Flipped180:
        return image.flipped(Qt::Vertical);
    case Transform::Flipped270:
        return image.transformed(QTransform().rotate(270)).flipped(Qt::Horizontal);
    }
    return image;
}

void WindowThumbnail::componentComplete()
{
    QQuickItem::componentComplete();
    updateCaptureState();
}

void WindowThumbnail::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size()) {
        return;
    }
    const bool wasPositive = oldGeometry.width() > 0.0 && oldGeometry.height() > 0.0;
    const bool isPositive = newGeometry.width() > 0.0 && newGeometry.height() > 0.0;
    if (wasPositive != isPositive) {
        updateCaptureState();
    }
    update();
}

void WindowThumbnail::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged) {
        updateCaptureState();
        return;
    }
    if (change == ItemSceneChange) {
        watchWindow(value.window);
        updateCaptureState();
    }
}

QSGNode* WindowThumbnail::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    if (m_frame.isNull() || width() <= 0.0 || height() <= 0.0 || !window()) {
        delete oldNode;
        return nullptr;
    }

    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(true);
        m_textureDirty = true;
    }

    if (m_textureDirty) {
        const QQuickWindow::CreateTextureOptions options =
            m_frame.hasAlphaChannel() ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque;
        QSGTexture* texture = window()->createTextureFromImage(m_frame, options);
        if (!texture) {
            delete node;
            return nullptr;
        }
        node->setTexture(texture);
        m_textureDirty = false;
    }

    const QSize texSize = node->texture() ? node->texture()->textureSize() : QSize();
    if (texSize.isEmpty()) {
        delete node;
        return nullptr;
    }

    node->setFiltering(smooth() ? QSGTexture::Linear : QSGTexture::Nearest);

    const qreal texW = static_cast<qreal>(texSize.width());
    const qreal texH = static_cast<qreal>(texSize.height());
    const qreal itemW = width();
    const qreal itemH = height();

    if (m_fillMode == FillMode::PreserveAspectCrop) {
        const qreal itemAspect = itemW / itemH;
        const qreal texAspect = texW / texH;
        QRectF srcRect(0.0, 0.0, texW, texH);
        if (texAspect > itemAspect) {
            const qreal srcW = texH * itemAspect;
            srcRect = QRectF((texW - srcW) * 0.5, 0.0, srcW, texH);
        } else if (texAspect < itemAspect) {
            const qreal srcH = texW / itemAspect;
            srcRect = QRectF(0.0, (texH - srcH) * 0.5, texW, srcH);
        }
        node->setSourceRect(srcRect);
        node->setRect(QRectF(0.0, 0.0, itemW, itemH));
    } else {
        const QSizeF fitted = QSizeF(texW, texH).scaled(itemW, itemH, Qt::KeepAspectRatio);
        const qreal x = (itemW - fitted.width()) * 0.5;
        const qreal y = (itemH - fitted.height()) * 0.5;
        node->setSourceRect(QRectF(0.0, 0.0, texW, texH));
        node->setRect(QRectF(x, y, fitted.width(), fitted.height()));
    }

    return node;
}

WindowThumbnail::TargetKind WindowThumbnail::currentTargetKind() const noexcept
{
    if (!m_windowId.isEmpty()) {
        return TargetKind::Toplevel;
    }
    if (!m_screenName.isEmpty()) {
        return TargetKind::Output;
    }
    return TargetKind::None;
}

bool WindowThumbnail::shouldCapture() const
{
    if (!m_active || !isComponentComplete()) {
        return false;
    }
    if (currentTargetKind() == TargetKind::None) {
        return false;
    }
    if (!isVisible()) {
        return false;
    }
    const QQuickWindow* win = window();
    if (!win || !win->isVisible()) {
        return false;
    }
    if (width() <= 0.0 || height() <= 0.0) {
        return false;
    }
    return true;
}

LiveCaptureCoordinator* WindowThumbnail::effectiveCoordinator() const
{
    if (m_customCoordinator) {
        return m_customCoordinator.data();
    }
    return LiveCaptureCoordinator::shared();
}

void WindowThumbnail::bindCoordinator(LiveCaptureCoordinator* coord)
{
    if (m_boundCoordinator == coord) {
        return;
    }
    unbindCoordinator();
    if (!coord) {
        return;
    }
    m_boundCoordinator = coord;
    connect(coord, &LiveCaptureCoordinator::shuttingDown, this, [this]() {
        const QPointer<WindowThumbnail> self(this);
        stopSession(true);
        if (self) {
            setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
        }
    });
    connect(coord, &LiveCaptureCoordinator::availabilityChanged, this, &WindowThumbnail::updateCaptureState);
    connect(coord, &LiveCaptureCoordinator::outputsChanged, this, &WindowThumbnail::updateCaptureState);
    connect(coord, &LiveCaptureCoordinator::outputRemoved, this, [this](const QString& screenName) {
        if (currentTargetKind() == TargetKind::Output && m_screenName == screenName) {
            const QPointer<WindowThumbnail> self(this);
            stopSession(true);
            if (self) {
                setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
            }
        }
    });
    connect(coord, &LiveCaptureCoordinator::toplevelAdded, this, [this](const QString& identifier) {
        if (currentTargetKind() == TargetKind::Toplevel && !m_session
            && LiveCaptureCoordinator::matchesToplevelIdentifier(m_windowId, identifier)) {
            updateCaptureState();
        }
    });
    connect(coord, &LiveCaptureCoordinator::toplevelRemoved, this, [this](const QString& identifier) {
        if (currentTargetKind() == TargetKind::Toplevel
            && LiveCaptureCoordinator::matchesToplevelIdentifier(m_windowId, identifier)) {
            const QPointer<WindowThumbnail> self(this);
            stopSession(true);
            if (self) {
                setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
            }
        }
    });
    connect(coord, &QObject::destroyed, this, [this]() {
        m_boundCoordinator.clear();
        const QPointer<WindowThumbnail> self(this);
        stopSession(true);
        if (self) {
            setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
        }
    });
}

void WindowThumbnail::unbindCoordinator()
{
    if (m_boundCoordinator) {
        disconnect(m_boundCoordinator, nullptr, this, nullptr);
        m_boundCoordinator.clear();
    }
}

void WindowThumbnail::watchWindow(QQuickWindow* win)
{
    if (m_watchedWindow == win) {
        return;
    }
    if (m_watchedWindow) {
        disconnect(m_watchedWindow, nullptr, this, nullptr);
    }
    m_watchedWindow = win;
    if (m_watchedWindow) {
        connect(m_watchedWindow, &QWindow::visibleChanged, this, &WindowThumbnail::updateCaptureState);
        connect(m_watchedWindow, &QObject::destroyed, this, [this]() {
            m_watchedWindow.clear();
            const QPointer<WindowThumbnail> self(this);
            stopSession(true);
            if (self) {
                setStatus(Status::Null);
            }
        });
    }
}

void WindowThumbnail::updateCaptureState()
{
    const QPointer<WindowThumbnail> self(this);
    if (!shouldCapture()) {
        stopSession(true);
        if (self) {
            setStatus(Status::Null);
        }
        return;
    }

    LiveCaptureCoordinator* coord = effectiveCoordinator();
    if (!coord) {
        stopSession(true);
        if (self) {
            setStatus(Status::Unavailable);
        }
        return;
    }

    bindCoordinator(coord);
    coord->ensureInitialized();
    if (!self) {
        return;
    }

    const TargetKind targetKind = currentTargetKind();
    if (m_session) {
        const bool stillSupported = (m_sessionKind == targetKind) && !m_session->isStopped()
            && ((targetKind == TargetKind::Toplevel && coord->canCaptureToplevels() && m_watchedToplevel
                 && !m_watchedToplevel->isClosed())
                || (targetKind == TargetKind::Output && coord->canCaptureOutputs() && coord->hasOutput(m_screenName)));
        if (stillSupported) {
            return;
        }
        stopSession(true);
        if (!self) {
            return;
        }
    }

    startSession();
}

void WindowThumbnail::startSession()
{
    const QPointer<WindowThumbnail> self(this);
    LiveCaptureCoordinator* coord = effectiveCoordinator();
    if (!coord) {
        setStatus(Status::Unavailable);
        return;
    }

    const TargetKind targetKind = currentTargetKind();
    PhosphorWayland::ExtImageCaptureSource source;

    if (targetKind == TargetKind::Toplevel) {
        if (!coord->canCaptureToplevels()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        PhosphorWayland::ExtForeignToplevelHandle* handle = coord->findToplevel(m_windowId);
        if (!handle || handle->isClosed()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        source = coord->createToplevelSource(m_windowId);
        if (!source.isValid()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        m_watchedToplevel = handle;
        connect(handle, &PhosphorWayland::ExtForeignToplevelHandle::closedChanged, this, [this]() {
            if (!m_watchedToplevel || m_watchedToplevel->isClosed()) {
                const QPointer<WindowThumbnail> guard(this);
                stopSession(true);
                if (guard) {
                    setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
                }
            }
        });
        connect(handle, &QObject::destroyed, this, [this]() {
            m_watchedToplevel.clear();
            const QPointer<WindowThumbnail> guard(this);
            stopSession(true);
            if (guard) {
                setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
            }
        });
    } else if (targetKind == TargetKind::Output) {
        if (!coord->canCaptureOutputs() || !coord->hasOutput(m_screenName)) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        source = coord->createOutputSource(m_screenName);
        if (!source.isValid()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
    } else {
        setStatus(Status::Null);
        return;
    }

    const auto options = m_paintCursors ? PhosphorWayland::ExtImageCopyCaptureManager::Option::PaintCursors
                                        : PhosphorWayland::ExtImageCopyCaptureManager::Option::None;
    auto session = coord->createSession(source, options);
    if (!session) {
        if (m_watchedToplevel) {
            disconnect(m_watchedToplevel, nullptr, this, nullptr);
            m_watchedToplevel.clear();
        }
        clearFrame();
        if (self) {
            setStatus(Status::Unavailable);
        }
        return;
    }

    m_source = std::move(source);
    m_session = std::move(session);
    m_sessionKind = targetKind;
    m_constraintsGeneration = 0;
    m_bufferConstraintsGeneration = 0;
    m_awaitingConstraints = false;
    m_consecutiveConstraintRetries = 0;

    connect(m_session.get(), &PhosphorWayland::ExtImageCopyCaptureSession::constraintsChanged, this,
            &WindowThumbnail::onConstraintsUpdated);
    connect(m_session.get(), &PhosphorWayland::ExtImageCopyCaptureSession::stopped, this,
            &WindowThumbnail::onSessionStopped);

    setStatus(m_hasFrame ? Status::Ready : Status::Loading);

    if (self && m_session && m_session->isConstraintsReady()) {
        onConstraintsUpdated();
    }
}

void WindowThumbnail::stopSession(bool clearImage)
{
    m_refreshTimer.stop();
    if (m_watchedToplevel) {
        disconnect(m_watchedToplevel, nullptr, this, nullptr);
        m_watchedToplevel.clear();
    }
    if (m_activeFrame) {
        disconnect(m_activeFrame.get(), nullptr, this, nullptr);
        m_activeFrame.reset();
    }
    if (m_session) {
        disconnect(m_session.get(), nullptr, this, nullptr);
        m_session.reset();
    }
    m_buffer.reset();
    m_source.reset();
    m_sessionKind = TargetKind::None;
    m_constraintsGeneration = 0;
    m_bufferConstraintsGeneration = 0;
    m_awaitingConstraints = false;
    m_consecutiveConstraintRetries = 0;

    if (clearImage) {
        clearFrame();
    }
}

void WindowThumbnail::clearFrame()
{
    const QPointer<WindowThumbnail> self(this);
    const bool hadFrame = m_hasFrame;
    const bool hadImage = !m_frame.isNull();
    const bool hadSourceSize = m_sourceSize.isValid();
    m_frame = QImage();
    m_textureDirty = true;
    m_hasFrame = false;
    m_sourceSize = QSize();
    if (hadFrame || hadImage) {
        update();
    }
    if (hadFrame) {
        Q_EMIT hasFrameChanged();
    }
    if (self && hadSourceSize) {
        Q_EMIT sourceSizeChanged();
    }
}

void WindowThumbnail::setStatus(Status status)
{
    if (m_status == status) {
        return;
    }
    m_status = status;
    Q_EMIT statusChanged();
}

void WindowThumbnail::onConstraintsUpdated()
{
    if (!m_session || m_session->isStopped() || !m_session->isConstraintsReady()) {
        return;
    }

    ++m_constraintsGeneration;

    // Do not touch m_buffer while a capture frame is in flight. If the
    // compositor rejects that frame with BufferConstraints, onFrameFailed
    // observes m_constraintsGeneration != m_bufferConstraintsGeneration and
    // reallocates against the new constraints.
    if (m_activeFrame) {
        return;
    }

    const QPointer<WindowThumbnail> self(this);
    const QSize requiredSize = m_session->bufferSize();
    const QList<uint32_t> formats = m_session->shmFormats();
    const std::optional<uint32_t> preferredFormat = PhosphorWayland::ShmBuffer::choosePreferredShmFormat(formats);

    if (!requiredSize.isValid() || requiredSize.isEmpty()) {
        m_buffer.reset();
        return;
    }
    if (!preferredFormat.has_value()) {
        m_buffer.reset();
        clearFrame();
        if (self) {
            setStatus(Status::Unavailable);
        }
        return;
    }

    const bool bufferMatches =
        m_buffer.isValid() && m_buffer.size() == requiredSize && m_buffer.shmFormat() == *preferredFormat;
    if (bufferMatches) {
        m_bufferConstraintsGeneration = m_constraintsGeneration;
    } else {
        m_buffer = m_session->createShmBuffer(*preferredFormat);
        if (!m_buffer.isValid()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        m_bufferConstraintsGeneration = m_constraintsGeneration;
    }

    const bool wasAwaiting = m_awaitingConstraints;
    m_awaitingConstraints = false;

    if (wasAwaiting || !m_refreshTimer.isActive()) {
        m_refreshTimer.stop();
        captureNextFrame();
    }
}

void WindowThumbnail::captureNextFrame()
{
    if (!shouldCapture() || !m_session || m_session->isStopped() || m_activeFrame || m_awaitingConstraints) {
        return;
    }

    const QPointer<WindowThumbnail> self(this);
    const QSize requiredSize = m_session->bufferSize();
    const std::optional<uint32_t> preferredFormat =
        PhosphorWayland::ShmBuffer::choosePreferredShmFormat(m_session->shmFormats());
    if (!requiredSize.isValid() || requiredSize.isEmpty()) {
        m_buffer.reset();
        return;
    }
    if (!preferredFormat.has_value()) {
        m_buffer.reset();
        clearFrame();
        if (self) {
            setStatus(Status::Unavailable);
        }
        return;
    }

    const bool bufferMatches =
        m_buffer.isValid() && m_buffer.size() == requiredSize && m_buffer.shmFormat() == *preferredFormat;
    if (bufferMatches) {
        m_bufferConstraintsGeneration = m_constraintsGeneration;
    } else {
        m_buffer = m_session->createShmBuffer(*preferredFormat);
        if (!m_buffer.isValid()) {
            clearFrame();
            if (self) {
                setStatus(Status::Unavailable);
            }
            return;
        }
        m_bufferConstraintsGeneration = m_constraintsGeneration;
    }

    auto frame = m_session->createFrame();
    if (!frame) {
        if (m_session->isStopped()) {
            onSessionStopped();
        } else {
            scheduleRetryCapture(kDefaultRefreshIntervalMs);
        }
        return;
    }
    if (!frame->attachBuffer(m_buffer)) {
        if (m_session->isStopped()) {
            onSessionStopped();
        } else {
            scheduleRetryCapture(kDefaultRefreshIntervalMs);
        }
        return;
    }
    // Damage the entire buffer so the compositor always writes a complete frame
    // into our reused SHM backing store.
    frame->damageBuffer(0, 0, m_buffer.width(), m_buffer.height());

    m_activeFrame = std::move(frame);
    connect(m_activeFrame.get(), &PhosphorWayland::ExtImageCopyCaptureFrame::ready, this,
            &WindowThumbnail::onFrameReady);
    connect(m_activeFrame.get(), &PhosphorWayland::ExtImageCopyCaptureFrame::failed, this,
            &WindowThumbnail::onFrameFailed);

    if (!m_activeFrame->capture()) {
        disconnect(m_activeFrame.get(), nullptr, this, nullptr);
        m_activeFrame.reset();
        if (m_session && m_session->isStopped()) {
            onSessionStopped();
        } else {
            scheduleRetryCapture(kDefaultRefreshIntervalMs);
        }
    }
}

void WindowThumbnail::onFrameReady()
{
    const QPointer<WindowThumbnail> self(this);
    std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureFrame> finishedFrame = std::move(m_activeFrame);
    if (!finishedFrame) {
        return;
    }
    disconnect(finishedFrame.get(), nullptr, this, nullptr);
    m_consecutiveConstraintRetries = 0;

    if (!m_buffer.isValid()) {
        scheduleRetryCapture(kDefaultRefreshIntervalMs);
        return;
    }

    QImage img = applyInverseTransform(m_buffer.copyToImage(), finishedFrame->transform());
    if (!img.isNull()) {
        m_frame = std::move(img);
        m_textureDirty = true;

        const QSize nextSize = m_frame.size();
        const bool sizeChanged = (m_sourceSize != nextSize);
        const bool frameBecameAvailable = !m_hasFrame;
        const bool statusChangedNow = (m_status != Status::Ready);

        m_sourceSize = nextSize;
        m_hasFrame = true;
        m_status = Status::Ready;
        update();

        if (sizeChanged) {
            Q_EMIT sourceSizeChanged();
        }
        if (self && frameBecameAvailable) {
            Q_EMIT hasFrameChanged();
        }
        if (self && statusChangedNow) {
            Q_EMIT statusChanged();
        }
    }

    if (self) {
        scheduleNextCapture();
    }
}

void WindowThumbnail::onFrameFailed(PhosphorWayland::ExtImageCopyCaptureFrame::FailureReason reason)
{
    const QPointer<WindowThumbnail> self(this);
    std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureFrame> finishedFrame = std::move(m_activeFrame);
    if (finishedFrame) {
        disconnect(finishedFrame.get(), nullptr, this, nullptr);
    }

    using Reason = PhosphorWayland::ExtImageCopyCaptureFrame::FailureReason;
    if (reason == Reason::Stopped) {
        stopSession(true);
        if (self) {
            setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
        }
        return;
    }

    if (reason == Reason::BufferConstraints) {
        m_buffer.reset();
        if (m_session && !m_session->isStopped() && m_constraintsGeneration != m_bufferConstraintsGeneration) {
            m_awaitingConstraints = false;
            if (m_consecutiveConstraintRetries < kMaxImmediateConstraintRetries) {
                ++m_consecutiveConstraintRetries;
                captureNextFrame();
                return;
            }
            m_consecutiveConstraintRetries = 0;
            scheduleRetryCapture(kConstraintBackoffMinMs);
            return;
        }
        m_awaitingConstraints = true;
        return;
    }

    // Transient FailureReason::Unknown: back off on a non-zero floor.
    scheduleRetryCapture(kDefaultRefreshIntervalMs);
}

void WindowThumbnail::onSessionStopped()
{
    const QPointer<WindowThumbnail> self(this);
    stopSession(true);
    if (self) {
        setStatus(shouldCapture() ? Status::Unavailable : Status::Null);
    }
}

void WindowThumbnail::scheduleNextCapture()
{
    if (!shouldCapture() || !m_session || m_session->isStopped() || m_activeFrame || m_awaitingConstraints) {
        return;
    }
    m_refreshTimer.start(m_refreshIntervalMs);
}

void WindowThumbnail::scheduleRetryCapture(int minIntervalMs)
{
    if (!shouldCapture() || !m_session || m_session->isStopped() || m_activeFrame || m_awaitingConstraints) {
        return;
    }
    m_refreshTimer.start(std::max(m_refreshIntervalMs, minIntervalMs));
}
