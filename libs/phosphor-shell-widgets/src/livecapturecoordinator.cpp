// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "LiveCaptureCoordinator.h"

#include <PhosphorIdentity/WindowId.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QStringList>

#include <wayland-client-protocol.h>
#include <wayland-client.h>

#include <algorithm>
#include <cstring>

namespace {

constexpr uint32_t kMaxOutputVersion = 4;

QPointer<LiveCaptureCoordinator>& sharedInstanceStorage()
{
    static QPointer<LiveCaptureCoordinator> s_shared;
    return s_shared;
}

QPointer<LiveCaptureCoordinator>& testOverrideStorage()
{
    static QPointer<LiveCaptureCoordinator> s_override;
    return s_override;
}

bool isRunningOnWayland()
{
    const auto* guiApp = qobject_cast<const QGuiApplication*>(QCoreApplication::instance());
    if (!guiApp) {
        return false;
    }
    return guiApp->platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive);
}

constexpr struct wl_registry_listener makeRegistryListener(void (*onGlobal)(void*, struct wl_registry*, uint32_t,
                                                                            const char*, uint32_t),
                                                           void (*onGlobalRemove)(void*, struct wl_registry*, uint32_t))
{
    struct wl_registry_listener listener{};
    listener.global = onGlobal;
    listener.global_remove = onGlobalRemove;
    return listener;
}

constexpr struct wl_output_listener
makeOutputListener(void (*onGeometry)(void*, struct wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t,
                                      const char*, const char*, int32_t),
                   void (*onMode)(void*, struct wl_output*, uint32_t, int32_t, int32_t, int32_t),
                   void (*onDone)(void*, struct wl_output*), void (*onScale)(void*, struct wl_output*, int32_t),
                   void (*onName)(void*, struct wl_output*, const char*),
                   void (*onDescription)(void*, struct wl_output*, const char*))
{
    struct wl_output_listener listener{};
    listener.geometry = onGeometry;
    listener.mode = onMode;
    listener.done = onDone;
    listener.scale = onScale;
    listener.name = onName;
    listener.description = onDescription;
    return listener;
}

} // namespace

LiveCaptureCoordinator::LiveCaptureCoordinator(QObject* parent)
    : QObject(parent)
    , m_useQtDisplay(true)
{
    if (QCoreApplication* app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, [this]() {
            m_quitting = true;
            shutdown();
        });
    }
}

LiveCaptureCoordinator::LiveCaptureCoordinator(struct wl_display* display, QObject* parent)
    : QObject(parent)
    , m_useQtDisplay(false)
    , m_explicitDisplay(display)
{
}

LiveCaptureCoordinator::~LiveCaptureCoordinator()
{
    shutdown();
    teardownOutputRegistry();
}

LiveCaptureCoordinator* LiveCaptureCoordinator::shared()
{
    if (LiveCaptureCoordinator* override = testOverrideStorage().data()) {
        return override;
    }
    QCoreApplication* app = QCoreApplication::instance();
    if (!app || QCoreApplication::closingDown()) {
        return nullptr;
    }
    QPointer<LiveCaptureCoordinator>& storage = sharedInstanceStorage();
    if (!storage) {
        storage = new LiveCaptureCoordinator(app);
    }
    return storage.data();
}

void LiveCaptureCoordinator::setTestOverride(LiveCaptureCoordinator* coordinator) noexcept
{
    testOverrideStorage() = coordinator;
}

void LiveCaptureCoordinator::ensureInitialized()
{
    if (m_initialized || m_shuttingDown) {
        return;
    }

    if (m_useQtDisplay) {
        if (m_quitting || QCoreApplication::closingDown() || !isRunningOnWayland()) {
            return;
        }
        m_initialized = true;
        m_toplevelList = std::make_unique<PhosphorWayland::ExtForeignToplevelList>(this);
        m_sourceManager = std::make_unique<PhosphorWayland::ExtImageCaptureSourceManager>(this);
        m_captureManager = std::make_unique<PhosphorWayland::ExtImageCopyCaptureManager>(this);

        if (auto* guiApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
            disconnect(m_screenAddedConn);
            disconnect(m_screenRemovedConn);
            m_screenAddedConn = connect(guiApp, &QGuiApplication::screenAdded, this, [this](QScreen*) {
                const QPointer<LiveCaptureCoordinator> self(this);
                Q_EMIT outputsChanged();
                if (self) {
                    Q_EMIT availabilityChanged();
                }
            });
            m_screenRemovedConn = connect(guiApp, &QGuiApplication::screenRemoved, this, [this](QScreen* screen) {
                const QPointer<LiveCaptureCoordinator> self(this);
                const QString removedName = screen ? screen->name() : QString();
                m_removingScreen = screen;
                if (!removedName.isEmpty()) {
                    Q_EMIT outputRemoved(removedName);
                }
                if (self) {
                    Q_EMIT outputsChanged();
                }
                if (self) {
                    m_removingScreen = nullptr;
                }
            });
        }
    } else {
        if (!m_explicitDisplay) {
            return;
        }
        m_initialized = true;
        m_toplevelList = std::make_unique<PhosphorWayland::ExtForeignToplevelList>(m_explicitDisplay, this);
        m_sourceManager = std::make_unique<PhosphorWayland::ExtImageCaptureSourceManager>(m_explicitDisplay, this);
        m_captureManager = std::make_unique<PhosphorWayland::ExtImageCopyCaptureManager>(m_explicitDisplay, this);
        setupOutputRegistry();
    }

    connect(m_toplevelList.get(), &PhosphorWayland::ExtForeignToplevelList::availableChanged, this,
            &LiveCaptureCoordinator::availabilityChanged);
    connect(m_toplevelList.get(), &PhosphorWayland::ExtForeignToplevelList::finishedChanged, this,
            &LiveCaptureCoordinator::availabilityChanged);
    connect(m_toplevelList.get(), &PhosphorWayland::ExtForeignToplevelList::toplevelAdded, this,
            [this](PhosphorWayland::ExtForeignToplevelHandle* handle) {
                if (!handle) {
                    return;
                }
                const QString id = handle->identifier();
                if (!id.isEmpty()) {
                    Q_EMIT toplevelAdded(id);
                }
            });
    connect(m_toplevelList.get(), &PhosphorWayland::ExtForeignToplevelList::toplevelRemoved, this,
            [this](PhosphorWayland::ExtForeignToplevelHandle* handle) {
                if (!handle) {
                    return;
                }
                const QString id = handle->identifier();
                if (!id.isEmpty()) {
                    Q_EMIT toplevelRemoved(id);
                }
            });

    connect(m_sourceManager.get(), &PhosphorWayland::ExtImageCaptureSourceManager::availabilityChanged, this,
            &LiveCaptureCoordinator::availabilityChanged);
    connect(m_captureManager.get(), &PhosphorWayland::ExtImageCopyCaptureManager::availableChanged, this,
            &LiveCaptureCoordinator::availabilityChanged);
}

void LiveCaptureCoordinator::shutdown()
{
    if (m_shuttingDown
        || (!m_initialized && !m_outputRegistry && m_outputs.empty() && !m_screenAddedConn && !m_screenRemovedConn)) {
        return;
    }
    m_shuttingDown = true;
    m_initialized = false;
    disconnect(m_screenAddedConn);
    m_screenAddedConn = {};
    disconnect(m_screenRemovedConn);
    m_screenRemovedConn = {};

    // Notify consumers before tearing down child Wayland proxies so active
    // sessions, frames, buffers, and sources destroy first.
    const QPointer<LiveCaptureCoordinator> self(this);
    Q_EMIT shuttingDown();
    if (!self) {
        return;
    }

    teardownOutputRegistry();
    m_captureManager.reset();
    m_sourceManager.reset();
    m_toplevelList.reset();
    m_shuttingDown = false;
}

bool LiveCaptureCoordinator::isInitialized() const noexcept
{
    return m_initialized;
}

bool LiveCaptureCoordinator::canCaptureToplevels() const
{
    return m_initialized && m_toplevelList && m_toplevelList->isAvailable() && m_sourceManager
        && m_sourceManager->isToplevelSourceSupported() && m_captureManager && m_captureManager->isAvailable()
        && m_captureManager->hasShm();
}

bool LiveCaptureCoordinator::canCaptureOutputs() const
{
    return m_initialized && m_sourceManager && m_sourceManager->isOutputSourceSupported() && m_captureManager
        && m_captureManager->isAvailable() && m_captureManager->hasShm();
}

bool LiveCaptureCoordinator::hasOutput(const QString& screenName) const
{
    if (!m_initialized || screenName.isEmpty()) {
        return false;
    }
    if (m_useQtDisplay) {
        const auto screens = QGuiApplication::screens();
        for (QScreen* screen : screens) {
            if (screen && screen != m_removingScreen && screen->name() == screenName) {
                return true;
            }
        }
        return false;
    }
    for (const std::unique_ptr<BoundOutput>& output : m_outputs) {
        if (output && output->proxy && output->name == screenName) {
            return true;
        }
    }
    return false;
}

QString LiveCaptureCoordinator::resolveToplevelIdentifier(const QString& windowId)
{
    if (windowId.isEmpty()) {
        return {};
    }
    const QString extracted = PhosphorIdentity::WindowId::extractInstanceId(windowId);
    return extracted.trimmed();
}

bool LiveCaptureCoordinator::matchesToplevelIdentifier(const QString& windowId, const QString& identifier)
{
    if (windowId.isEmpty() || identifier.isEmpty()) {
        return false;
    }
    if (windowId == identifier) {
        return true;
    }
    const QString resolved = resolveToplevelIdentifier(windowId);
    return !resolved.isEmpty() && resolved == identifier;
}

PhosphorWayland::ExtForeignToplevelHandle* LiveCaptureCoordinator::findToplevel(const QString& windowId) const
{
    if (!m_initialized || !m_toplevelList || windowId.isEmpty()) {
        return nullptr;
    }
    if (auto* direct = m_toplevelList->findByIdentifier(windowId); direct && !direct->isClosed()) {
        return direct;
    }
    const QString resolved = resolveToplevelIdentifier(windowId);
    if (resolved.isEmpty() || resolved == windowId) {
        return nullptr;
    }
    if (auto* handle = m_toplevelList->findByIdentifier(resolved); handle && !handle->isClosed()) {
        return handle;
    }
    return nullptr;
}

PhosphorWayland::ExtImageCaptureSource LiveCaptureCoordinator::createToplevelSource(const QString& windowId) const
{
    if (!canCaptureToplevels()) {
        return {};
    }
    PhosphorWayland::ExtForeignToplevelHandle* handle = findToplevel(windowId);
    if (!handle) {
        return {};
    }
    return m_sourceManager->createToplevelSource(handle);
}

PhosphorWayland::ExtImageCaptureSource LiveCaptureCoordinator::createOutputSource(const QString& screenName) const
{
    if (!canCaptureOutputs() || screenName.isEmpty()) {
        return {};
    }
    if (m_useQtDisplay) {
        const auto screens = QGuiApplication::screens();
        for (QScreen* screen : screens) {
            if (screen && screen != m_removingScreen && screen->name() == screenName) {
                return m_sourceManager->createOutputSource(screen);
            }
        }
        return {};
    }

    for (const std::unique_ptr<BoundOutput>& output : m_outputs) {
        if (output && output->proxy && output->name == screenName) {
            return m_sourceManager->createOutputSource(output->proxy);
        }
    }
    return {};
}

std::unique_ptr<PhosphorWayland::ExtImageCopyCaptureSession>
LiveCaptureCoordinator::createSession(const PhosphorWayland::ExtImageCaptureSource& source,
                                      PhosphorWayland::ExtImageCopyCaptureManager::Options options) const
{
    if (!m_initialized || !m_captureManager || !m_captureManager->isAvailable() || !source.isValid()) {
        return nullptr;
    }
    return m_captureManager->createSession(source, options);
}

void LiveCaptureCoordinator::flushExplicitDisplay() const
{
    if (m_explicitDisplay && wl_display_get_error(m_explicitDisplay) == 0) {
        wl_display_flush(m_explicitDisplay);
    }
}

void LiveCaptureCoordinator::setupOutputRegistry()
{
    if (!m_explicitDisplay || m_outputRegistry) {
        return;
    }
    m_outputRegistry = wl_display_get_registry(m_explicitDisplay);
    if (!m_outputRegistry) {
        return;
    }
    static constexpr struct wl_registry_listener kRegistryListener = makeRegistryListener(
        &LiveCaptureCoordinator::handleRegistryGlobal, &LiveCaptureCoordinator::handleRegistryGlobalRemove);
    wl_registry_add_listener(m_outputRegistry, &kRegistryListener, this);
    flushExplicitDisplay();
}

void LiveCaptureCoordinator::teardownOutputRegistry()
{
    bool destroyedAny = false;
    for (std::unique_ptr<BoundOutput>& output : m_outputs) {
        if (output && output->proxy) {
            wl_proxy_set_user_data(reinterpret_cast<struct wl_proxy*>(output->proxy), nullptr);
#ifdef WL_OUTPUT_RELEASE_SINCE_VERSION
            if (output->version >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
                wl_output_release(output->proxy);
            } else {
                wl_output_destroy(output->proxy);
            }
#else
            wl_output_destroy(output->proxy);
#endif
            output->proxy = nullptr;
            destroyedAny = true;
        }
    }
    m_outputs.clear();

    if (m_outputRegistry) {
        wl_proxy_set_user_data(reinterpret_cast<struct wl_proxy*>(m_outputRegistry), nullptr);
        wl_registry_destroy(m_outputRegistry);
        m_outputRegistry = nullptr;
        destroyedAny = true;
    }

    if (destroyedAny) {
        flushExplicitDisplay();
    }
}

void LiveCaptureCoordinator::bindOutputGlobal(uint32_t name, uint32_t version)
{
    if (!m_outputRegistry || version == 0) {
        return;
    }
    for (const std::unique_ptr<BoundOutput>& existing : m_outputs) {
        if (existing && existing->globalName == name) {
            return;
        }
    }
    const uint32_t bindVersion = std::min(version, kMaxOutputVersion);
    auto* proxy =
        static_cast<struct wl_output*>(wl_registry_bind(m_outputRegistry, name, &wl_output_interface, bindVersion));
    if (!proxy) {
        return;
    }
    auto entry = std::make_unique<BoundOutput>();
    entry->owner = this;
    entry->proxy = proxy;
    entry->globalName = name;
    entry->version = bindVersion;

    static constexpr struct wl_output_listener kOutputListener =
        makeOutputListener(&LiveCaptureCoordinator::handleOutputGeometry, &LiveCaptureCoordinator::handleOutputMode,
                           &LiveCaptureCoordinator::handleOutputDone, &LiveCaptureCoordinator::handleOutputScale,
                           &LiveCaptureCoordinator::handleOutputName, &LiveCaptureCoordinator::handleOutputDescription);
    wl_output_add_listener(proxy, &kOutputListener, entry.get());
    m_outputs.push_back(std::move(entry));
    flushExplicitDisplay();
}

void LiveCaptureCoordinator::removeOutputGlobal(uint32_t name)
{
    bool removed = false;
    QStringList removedNames;
    for (auto it = m_outputs.begin(); it != m_outputs.end();) {
        if (*it && (*it)->globalName == name) {
            if (!(*it)->name.isEmpty()) {
                removedNames.append((*it)->name);
            }
            if ((*it)->proxy) {
                wl_proxy_set_user_data(reinterpret_cast<struct wl_proxy*>((*it)->proxy), nullptr);
#ifdef WL_OUTPUT_RELEASE_SINCE_VERSION
                if ((*it)->version >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
                    wl_output_release((*it)->proxy);
                } else {
                    wl_output_destroy((*it)->proxy);
                }
#else
                wl_output_destroy((*it)->proxy);
#endif
                (*it)->proxy = nullptr;
            }
            it = m_outputs.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (removed) {
        flushExplicitDisplay();
        const QPointer<LiveCaptureCoordinator> self(this);
        for (const QString& removedName : std::as_const(removedNames)) {
            if (!self) {
                return;
            }
            Q_EMIT outputRemoved(removedName);
        }
        if (self) {
            Q_EMIT outputsChanged();
        }
        if (self) {
            Q_EMIT availabilityChanged();
        }
    }
}

void LiveCaptureCoordinator::handleRegistryGlobal(void* data, struct wl_registry*, uint32_t name, const char* interface,
                                                  uint32_t version)
{
    if (!data || !interface) {
        return;
    }
    auto* self = static_cast<LiveCaptureCoordinator*>(data);
    if (std::strcmp(interface, wl_output_interface.name) == 0) {
        self->bindOutputGlobal(name, version);
    }
}

void LiveCaptureCoordinator::handleRegistryGlobalRemove(void* data, struct wl_registry*, uint32_t name)
{
    if (!data) {
        return;
    }
    static_cast<LiveCaptureCoordinator*>(data)->removeOutputGlobal(name);
}

void LiveCaptureCoordinator::handleOutputGeometry(void*, struct wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t,
                                                  const char*, const char*, int32_t)
{
}

void LiveCaptureCoordinator::handleOutputMode(void*, struct wl_output*, uint32_t, int32_t, int32_t, int32_t)
{
}

void LiveCaptureCoordinator::handleOutputDone(void* data, struct wl_output*)
{
    if (!data) {
        return;
    }
    auto* entry = static_cast<BoundOutput*>(data);
    if (entry->owner && !entry->name.isEmpty()) {
        const QPointer<LiveCaptureCoordinator> owner(entry->owner);
        Q_EMIT owner->outputsChanged();
        if (owner) {
            Q_EMIT owner->availabilityChanged();
        }
    }
}

void LiveCaptureCoordinator::handleOutputScale(void*, struct wl_output*, int32_t)
{
}

void LiveCaptureCoordinator::handleOutputName(void* data, struct wl_output*, const char* name)
{
    if (!data || !name) {
        return;
    }
    auto* entry = static_cast<BoundOutput*>(data);
    entry->name = QString::fromUtf8(name);
}

void LiveCaptureCoordinator::handleOutputDescription(void*, struct wl_output*, const char*)
{
}
