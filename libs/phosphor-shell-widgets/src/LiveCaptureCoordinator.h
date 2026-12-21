// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorWayland/ExtForeignToplevelList.h>
#include <PhosphorWayland/ExtImageCaptureSource.h>
#include <PhosphorWayland/ExtImageCopyCapture.h>

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <cstdint>
#include <memory>
#include <vector>

QT_BEGIN_NAMESPACE
class QScreen;
QT_END_NAMESPACE

struct wl_display;
struct wl_output;
struct wl_registry;

// Process-shared lazy Wayland capture coordinator for Phosphor.Widgets.
// Owns one ExtForeignToplevelList, ExtImageCaptureSourceManager, and
// ExtImageCopyCaptureManager on the GUI thread and initializes them only when
// the first live thumbnail activates. Stays completely inert on non-Wayland
// platforms (such as QT_QPA_PLATFORM=offscreen) unless given an explicit
// wl_display* for testing.
class LiveCaptureCoordinator : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LiveCaptureCoordinator)

public:
    /// Connect lazily to Qt's active Wayland display on first activation.
    explicit LiveCaptureCoordinator(QObject* parent = nullptr);

    /// Connect to an explicit Wayland display (used by in-process mock tests).
    explicit LiveCaptureCoordinator(struct wl_display* display, QObject* parent = nullptr);

    ~LiveCaptureCoordinator() override;

    /// Process-shared coordinator (or the test override when installed).
    /// Returns nullptr if no QCoreApplication exists or the app is shutting down.
    [[nodiscard]] static LiveCaptureCoordinator* shared();

    /// Override the process-shared coordinator in unit tests. Pass nullptr to clear.
    static void setTestOverride(LiveCaptureCoordinator* coordinator) noexcept;

    /// Bind Wayland globals if not already initialized. No-op off Wayland when
    /// constructed without an explicit wl_display*, or during application shutdown.
    void ensureInitialized();

    /// Emit shuttingDown() and tear down all Wayland bindings immediately.
    void shutdown();

    [[nodiscard]] bool isInitialized() const noexcept;
    [[nodiscard]] bool canCaptureToplevels() const;
    [[nodiscard]] bool canCaptureOutputs() const;

    /// True when an output named @p screenName is currently available.
    [[nodiscard]] bool hasOutput(const QString& screenName) const;

    /// Extract the ext-foreign-toplevel-list-v1 identifier from a bare or
    /// canonical `appId|instanceId` window identifier.
    [[nodiscard]] static QString resolveToplevelIdentifier(const QString& windowId);

    /// True when @p windowId refers to a toplevel with protocol identifier @p identifier.
    [[nodiscard]] static bool matchesToplevelIdentifier(const QString& windowId, const QString& identifier);

    /// Look up a live foreign toplevel handle matching @p windowId, or nullptr.
    [[nodiscard]] PhosphorWayland::ExtForeignToplevelHandle* findToplevel(const QString& windowId) const;

    /// Create a capture source for the window identified by @p windowId.
    [[nodiscard]] PhosphorWayland::ExtImageCaptureSource createToplevelSource(const QString& windowId) const;

    /// Create a capture source for the output named @p screenName.
    [[nodiscard]] PhosphorWayland::ExtImageCaptureSource createOutputSource(const QString& screenName) const;

    /// Create a capture session for @p source.
    [[nodiscard]] std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureSession>
    createSession(const PhosphorWayland::ExtImageCaptureSource& source,
                  PhosphorWayland::ExtImageCopyCaptureManager::Options options =
                      PhosphorWayland::ExtImageCopyCaptureManager::Option::None) const;

Q_SIGNALS:
    void shuttingDown();
    void availabilityChanged();
    void toplevelAdded(const QString& identifier);
    void toplevelRemoved(const QString& identifier);
    void outputsChanged();
    void outputRemoved(const QString& screenName);

private:
    struct BoundOutput
    {
        LiveCaptureCoordinator* owner = nullptr;
        struct wl_output* proxy = nullptr;
        uint32_t globalName = 0;
        uint32_t version = 0;
        QString name;
    };

    void flushExplicitDisplay() const;
    void setupOutputRegistry();
    void teardownOutputRegistry();
    void bindOutputGlobal(uint32_t name, uint32_t version);
    void removeOutputGlobal(uint32_t name);

    static void handleRegistryGlobal(void* data, struct wl_registry* registry, uint32_t name, const char* interface,
                                     uint32_t version);
    static void handleRegistryGlobalRemove(void* data, struct wl_registry* registry, uint32_t name);
    static void handleOutputGeometry(void* data, struct wl_output* output, int32_t x, int32_t y, int32_t physicalWidth,
                                     int32_t physicalHeight, int32_t subpixel, const char* make, const char* model,
                                     int32_t transform);
    static void handleOutputMode(void* data, struct wl_output* output, uint32_t flags, int32_t width, int32_t height,
                                 int32_t refresh);
    static void handleOutputDone(void* data, struct wl_output* output);
    static void handleOutputScale(void* data, struct wl_output* output, int32_t factor);
    static void handleOutputName(void* data, struct wl_output* output, const char* name);
    static void handleOutputDescription(void* data, struct wl_output* output, const char* description);

    bool m_useQtDisplay = true;
    struct wl_display* m_explicitDisplay = nullptr;
    bool m_initialized = false;
    bool m_shuttingDown = false;
    bool m_quitting = false;
    const QScreen* m_removingScreen = nullptr;

    QMetaObject::Connection m_screenAddedConn;
    QMetaObject::Connection m_screenRemovedConn;

    std::unique_ptr<PhosphorWayland::ExtForeignToplevelList> m_toplevelList;
    std::unique_ptr<PhosphorWayland::ExtImageCaptureSourceManager> m_sourceManager;
    std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureManager> m_captureManager;

    struct wl_registry* m_outputRegistry = nullptr;
    std::vector<std::unique_ptr<BoundOutput>> m_outputs;
};
