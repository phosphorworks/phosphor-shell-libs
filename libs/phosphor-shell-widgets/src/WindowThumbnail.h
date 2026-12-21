// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorWayland/ExtForeignToplevelList.h>
#include <PhosphorWayland/ExtImageCaptureSource.h>
#include <PhosphorWayland/ExtImageCopyCapture.h>
#include <PhosphorWayland/ShmBuffer.h>

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <memory>

class LiveCaptureCoordinator;
class QQuickWindow;

// Live Wayland window or output thumbnail item for Phosphor.Widgets.
// Captures frames through ext-image-copy-capture-v1 (SHM readback) only while
// active, visible, sized, and attached to a visible window. Falls back cleanly
// with hasFrame == false and zero Wayland work when hidden or unsupported.
class WindowThumbnail : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString windowId READ windowId WRITE setWindowId NOTIFY windowIdChanged FINAL)
    Q_PROPERTY(QString screenName READ screenName WRITE setScreenName NOTIFY screenNameChanged FINAL)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(
        int refreshIntervalMs READ refreshIntervalMs WRITE setRefreshIntervalMs NOTIFY refreshIntervalMsChanged FINAL)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY hasFrameChanged FINAL)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(QSize sourceSize READ sourceSize NOTIFY sourceSizeChanged FINAL)
    Q_PROPERTY(FillMode fillMode READ fillMode WRITE setFillMode NOTIFY fillModeChanged FINAL)
    Q_PROPERTY(bool paintCursors READ paintCursors WRITE setPaintCursors NOTIFY paintCursorsChanged FINAL)

public:
    enum Status {
        Null = 0,
        Loading = 1,
        Ready = 2,
        Unavailable = 3,
    };
    Q_ENUM(Status)

    enum FillMode {
        PreserveAspectFit = 0,
        PreserveAspectCrop = 1,
    };
    Q_ENUM(FillMode)

    explicit WindowThumbnail(QQuickItem* parent = nullptr);
    ~WindowThumbnail() override;

    [[nodiscard]] QString windowId() const;
    void setWindowId(const QString& windowId);

    [[nodiscard]] QString screenName() const;
    void setScreenName(const QString& screenName);

    [[nodiscard]] bool isActive() const noexcept;
    void setActive(bool active);

    [[nodiscard]] int refreshIntervalMs() const noexcept;
    void setRefreshIntervalMs(int intervalMs);

    [[nodiscard]] bool hasFrame() const noexcept;
    [[nodiscard]] Status status() const noexcept;
    [[nodiscard]] QSize sourceSize() const noexcept;

    [[nodiscard]] FillMode fillMode() const noexcept;
    void setFillMode(FillMode fillMode);

    [[nodiscard]] bool paintCursors() const noexcept;
    void setPaintCursors(bool paintCursors);

    /// Inject a custom capture coordinator (for C++ unit tests). Pass nullptr
    /// to revert to LiveCaptureCoordinator::shared().
    void setCoordinator(LiveCaptureCoordinator* coordinator);
    [[nodiscard]] LiveCaptureCoordinator* coordinator() const noexcept;

    /// Returns the latest upright frame image for unit-test inspection.
    [[nodiscard]] QImage latestFrame() const;

    /// True while a capture session is currently open.
    [[nodiscard]] bool hasActiveSession() const noexcept;

    /// Undo a compositor `wl_output.transform` so captured pixels display upright.
    [[nodiscard]] static QImage
    applyInverseTransform(const QImage& image, PhosphorWayland::ExtImageCopyCaptureFrame::BufferTransform transform);

Q_SIGNALS:
    void windowIdChanged();
    void screenNameChanged();
    void activeChanged();
    void refreshIntervalMsChanged();
    void hasFrameChanged();
    void statusChanged();
    void sourceSizeChanged();
    void fillModeChanged();
    void paintCursorsChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    enum class TargetKind : uint8_t {
        None,
        Toplevel,
        Output,
    };

    [[nodiscard]] TargetKind currentTargetKind() const noexcept;
    [[nodiscard]] bool shouldCapture() const;
    [[nodiscard]] LiveCaptureCoordinator* effectiveCoordinator() const;

    void bindCoordinator(LiveCaptureCoordinator* coord);
    void unbindCoordinator();
    void watchWindow(QQuickWindow* win);
    void updateCaptureState();
    void startSession();
    void stopSession(bool clearImage);
    void clearFrame();
    void setStatus(Status status);
    void onConstraintsUpdated();
    void captureNextFrame();
    void onFrameReady();
    void onFrameFailed(PhosphorWayland::ExtImageCopyCaptureFrame::FailureReason reason);
    void onSessionStopped();
    void scheduleNextCapture();
    void scheduleRetryCapture(int minIntervalMs);

    QString m_windowId;
    QString m_screenName;
    bool m_active = true;
    int m_refreshIntervalMs = 200;
    FillMode m_fillMode = FillMode::PreserveAspectFit;
    bool m_paintCursors = false;

    Status m_status = Status::Null;
    bool m_hasFrame = false;
    QSize m_sourceSize;
    QImage m_frame;
    bool m_textureDirty = false;

    QPointer<LiveCaptureCoordinator> m_customCoordinator;
    QPointer<LiveCaptureCoordinator> m_boundCoordinator;
    QPointer<QQuickWindow> m_watchedWindow;
    QPointer<PhosphorWayland::ExtForeignToplevelHandle> m_watchedToplevel;

    // Ordered for safe teardown: frame -> session -> buffer -> source.
    PhosphorWayland::ExtImageCaptureSource m_source;
    PhosphorWayland::ShmBuffer m_buffer;
    std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureSession> m_session;
    std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureFrame> m_activeFrame;

    TargetKind m_sessionKind = TargetKind::None;
    uint64_t m_constraintsGeneration = 0;
    uint64_t m_bufferConstraintsGeneration = 0;
    bool m_awaitingConstraints = false;
    int m_consecutiveConstraintRetries = 0;

    QTimer m_refreshTimer;
};
