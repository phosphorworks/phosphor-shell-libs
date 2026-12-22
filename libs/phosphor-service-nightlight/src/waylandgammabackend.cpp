// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "waylandgammabackend.h"

#include "wlr-gamma-control-unstable-v1-client-protocol.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QtGui/qguiapplication_platform.h>

#include <wayland-client.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <span>
#include <sys/mman.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcNightLightWayland, "phosphor.service.nightlight.wayland")

namespace PhosphorServiceNightLight {

namespace {

constexpr uint32_t kMaxGammaSize = 65536u;
constexpr uint32_t kMaxOutputVersion = 4u;

void destroyOutput(wl_output* output, uint32_t boundVersion)
{
    if (!output) {
        return;
    }
    wl_proxy_set_user_data(reinterpret_cast<wl_proxy*>(output), nullptr);
    const uint32_t effectiveVersion = std::min(boundVersion, wl_output_get_version(output));
    if (effectiveVersion >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
        wl_output_release(output);
    } else {
        wl_output_destroy(output);
    }
}

constexpr wl_output_listener makeOutputListener(void (*onGeometry)(void*, wl_output*, int32_t, int32_t, int32_t,
                                                                   int32_t, int32_t, const char*, const char*, int32_t),
                                                void (*onMode)(void*, wl_output*, uint32_t, int32_t, int32_t, int32_t),
                                                void (*onDone)(void*, wl_output*),
                                                void (*onScale)(void*, wl_output*, int32_t),
                                                void (*onName)(void*, wl_output*, const char*),
                                                void (*onDescription)(void*, wl_output*, const char*))
{
    wl_output_listener listener{};
    listener.geometry = onGeometry;
    listener.mode = onMode;
    listener.done = onDone;
    listener.scale = onScale;
    listener.name = onName;
    listener.description = onDescription;
    return listener;
}

// Writes all of @p bytes to a new sealed memfd, rewound to its start. Returns
// -1 on failure.
int tableFile(std::span<const std::byte> bytes)
{
    const int fd = memfd_create("phosphor-night-light-gamma", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
        return -1;
    }
    std::size_t written = 0;
    while (written < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.data() + written, bytes.size() - written);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            const int savedErrno = (n == 0) ? EIO : errno;
            ::close(fd);
            errno = savedErrno;
            return -1;
        }
        written += static_cast<std::size_t>(n);
    }
    // A compositor may read() rather than mmap or pread, so start it at the top.
    if (::lseek(fd, 0, SEEK_SET) != 0) {
        const int savedErrno = errno;
        ::close(fd);
        errno = savedErrno;
        return -1;
    }
    ::fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    return fd;
}

} // namespace

struct WaylandGammaBackend::Listeners
{
    static void global(void* data, wl_registry* registry, uint32_t name, const char* interface, uint32_t version)
    {
        auto* self = static_cast<WaylandGammaBackend*>(data);
        if (!self || version == 0u) {
            return;
        }
        if (std::strcmp(interface, wl_output_interface.name) == 0) {
            for (const auto& existing : self->m_outputs) {
                if (existing->name == name) {
                    return;
                }
            }
            const uint32_t bindVersion = std::min<uint32_t>(version, kMaxOutputVersion);
            auto* wlOutput =
                static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, bindVersion));
            if (!wlOutput) {
                return;
            }
            auto output = std::make_unique<Output>();
            output->backend = self;
            output->name = name;
            output->boundVersion = bindVersion;
            output->output = wlOutput;
            wl_output_add_listener(wlOutput, &Listeners::output, output.get());
            Output& added = *output;
            self->m_outputs.push_back(std::move(output));
            if (self->m_active) {
                self->acquire(added);
            }
            self->flush();
            self->updateAvailable();
        } else if (std::strcmp(interface, zwlr_gamma_control_manager_v1_interface.name) == 0 && !self->m_manager) {
            const uint32_t bindVersion = std::min<uint32_t>(version, 1u);
            self->m_manager = static_cast<zwlr_gamma_control_manager_v1*>(
                wl_registry_bind(registry, name, &zwlr_gamma_control_manager_v1_interface, bindVersion));
            if (!self->m_manager) {
                return;
            }
            self->m_managerName = name;
            if (self->m_active) {
                for (auto& output : self->m_outputs) {
                    self->acquire(*output);
                }
                self->flush();
            }
            self->updateAvailable();
        }
    }

    static void globalRemove(void* data, wl_registry*, uint32_t name)
    {
        auto* self = static_cast<WaylandGammaBackend*>(data);
        if (!self) {
            return;
        }
        if (self->m_manager && name == self->m_managerName) {
            self->releaseManager();
            self->updateAvailable();
            return;
        }
        for (auto it = self->m_outputs.begin(); it != self->m_outputs.end(); ++it) {
            if ((*it)->name != name) {
                continue;
            }
            self->release(**it);
            destroyOutput((*it)->output, (*it)->boundVersion);
            (*it)->output = nullptr;
            self->m_outputs.erase(it);
            self->flush();
            self->updateAvailable();
            return;
        }
    }

    static void outputGeometry(void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*,
                               int32_t)
    {
    }

    static void outputMode(void*, wl_output*, uint32_t, int32_t, int32_t, int32_t)
    {
    }

    static void outputDone(void* data, wl_output* wlOutput)
    {
        auto* output = static_cast<Output*>(data);
        if (!output || output->output != wlOutput) {
            return;
        }
        output->outputName = output->pendingOutputName;
        output->description = output->pendingDescription;
        output->doneReceived = true;
    }

    static void outputScale(void*, wl_output*, int32_t)
    {
    }

    static void outputName(void* data, wl_output* wlOutput, const char* name)
    {
        auto* output = static_cast<Output*>(data);
        if (!output || output->output != wlOutput) {
            return;
        }
        output->pendingOutputName = name ? QString::fromUtf8(name) : QString();
    }

    static void outputDescription(void* data, wl_output* wlOutput, const char* description)
    {
        auto* output = static_cast<Output*>(data);
        if (!output || output->output != wlOutput) {
            return;
        }
        output->pendingDescription = description ? QString::fromUtf8(description) : QString();
    }

    static QString outputLabel(const Output& output)
    {
        if (!output.outputName.isEmpty()) {
            return output.outputName;
        }
        if (!output.pendingOutputName.isEmpty()) {
            return output.pendingOutputName;
        }
        return QString::number(output.name);
    }

    static void gammaSize(void* data, zwlr_gamma_control_v1* control, uint32_t size)
    {
        auto* output = static_cast<Output*>(data);
        if (!output || output->control != control) {
            return;
        }
        qCDebug(lcNightLightWayland) << "Output" << outputLabel(*output) << "has gamma ramps of" << size << "entries";
        if (size < 2 || size > kMaxGammaSize) {
            // Reject outputs without usable ramps or an out-of-range table size.
            output->backend->fail(*output);
            return;
        }
        output->size = size;
        output->backend->apply(*output);
        output->backend->flush();
    }

    static void failed(void* data, zwlr_gamma_control_v1* control)
    {
        auto* output = static_cast<Output*>(data);
        if (!output || output->control != control) {
            return;
        }
        output->backend->fail(*output);
    }

    static constexpr wl_registry_listener registry = {
        .global = global,
        .global_remove = globalRemove,
    };

    static constexpr wl_output_listener output =
        makeOutputListener(&outputGeometry, &outputMode, &outputDone, &outputScale, &outputName, &outputDescription);

    static constexpr zwlr_gamma_control_v1_listener control = {
        .gamma_size = gammaSize,
        .failed = failed,
    };
};

WaylandGammaBackend::WaylandGammaBackend(QObject* parent)
    : GammaBackend(parent)
{
    // qGuiApp is a plain cast; under a QCoreApplication it is not a QGuiApplication.
    auto* gui = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    auto* wayland = gui ? gui->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    wl_display* display = wayland ? wayland->display() : nullptr;
    if (!display) {
        qCDebug(lcNightLightWayland) << "Not a Wayland session; night light has no outputs to control";
        return;
    }
    attachDisplay(display);
    if (!m_display) {
        return;
    }
    // The display goes with the platform integration, which QGuiApplication
    // deletes after it emits destroyed(). A backend that outlives the
    // application lets go of its objects here, while the connection is open.
    connect(gui, &QObject::destroyed, this, [this] {
        teardown();
    });
}

WaylandGammaBackend::WaylandGammaBackend(wl_display* display, QObject* parent)
    : GammaBackend(parent)
{
    attachDisplay(display);
}

void WaylandGammaBackend::attachDisplay(wl_display* display)
{
    if (!display) {
        return;
    }
    m_display = display;
    m_registry = wl_display_get_registry(m_display);
    if (!m_registry) {
        qCWarning(lcNightLightWayland) << "Could not obtain the Wayland registry";
        m_display = nullptr;
        return;
    }
    wl_registry_add_listener(m_registry, &Listeners::registry, this);
    flush();
}

std::vector<WaylandGammaBackend::OutputInfo> WaylandGammaBackend::outputs() const
{
    std::vector<OutputInfo> result;
    result.reserve(m_outputs.size());
    for (const auto& output : m_outputs) {
        result.push_back(OutputInfo{
            .registryName = output->name,
            .boundVersion = output->boundVersion,
            .name = output->outputName,
            .description = output->description,
            .done = output->doneReceived,
        });
    }
    return result;
}

WaylandGammaBackend::~WaylandGammaBackend()
{
    teardown();
}

bool WaylandGammaBackend::isAvailable() const
{
    return m_available;
}

void WaylandGammaBackend::setActive(bool active)
{
    if (active == m_active) {
        return;
    }
    m_active = active;
    for (auto& output : m_outputs) {
        if (active) {
            acquire(*output);
        } else {
            release(*output);
        }
    }
    flush();
}

void WaylandGammaBackend::setWhitePoint(const WhitePoint& white)
{
    if (white == m_white) {
        return;
    }
    m_white = white;
    if (!m_active) {
        return;
    }
    for (auto& output : m_outputs) {
        apply(*output);
    }
    flush();
}

void WaylandGammaBackend::retry()
{
    for (auto& output : m_outputs) {
        output->failed = false;
        if (m_active) {
            acquire(*output);
        }
    }
    flush();
    updateAvailable();
}

void WaylandGammaBackend::acquire(Output& output)
{
    if (!m_manager || output.control || output.failed) {
        return;
    }
    output.size = 0;
    output.control = zwlr_gamma_control_manager_v1_get_gamma_control(m_manager, output.output);
    if (!output.control) {
        return;
    }
    zwlr_gamma_control_v1_add_listener(output.control, &Listeners::control, &output);
}

void WaylandGammaBackend::release(Output& output)
{
    if (!output.control) {
        return;
    }
    wl_proxy_set_user_data(reinterpret_cast<wl_proxy*>(output.control), nullptr);
    // The protocol's destructor: the compositor restores the original ramps.
    zwlr_gamma_control_v1_destroy(output.control);
    output.control = nullptr;
    output.size = 0;
}

void WaylandGammaBackend::apply(Output& output)
{
    if (!output.control || output.size < 2 || output.size > kMaxGammaSize) {
        return;
    }
    const std::size_t entryCount = static_cast<std::size_t>(output.size) * 3;
    if (m_rampBuffer.size() < entryCount) {
        m_rampBuffer.resize(entryCount);
    }
    const std::span<quint16> rampSpan(m_rampBuffer.data(), entryCount);
    if (!writeGammaTable(m_white, output.size, rampSpan)) {
        return;
    }
    const int fd = tableFile(std::as_bytes(rampSpan));
    if (fd < 0) {
        qCWarning(lcNightLightWayland) << "Could not write a gamma table:" << std::strerror(errno);
        return;
    }
    zwlr_gamma_control_v1_set_gamma(output.control, fd);
    // libwayland duplicates the descriptor into the request.
    ::close(fd);
}

void WaylandGammaBackend::fail(Output& output)
{
    qCInfo(lcNightLightWayland) << "The compositor refused gamma control of output" << Listeners::outputLabel(output)
                                << "(another program may hold it, or the output has no gamma ramps)";
    release(output);
    output.failed = true;
    flush();
    updateAvailable();
}

void WaylandGammaBackend::releaseManager()
{
    for (auto& output : m_outputs) {
        release(*output);
        output->failed = false;
    }
    if (m_manager) {
        zwlr_gamma_control_manager_v1_destroy(m_manager);
        m_manager = nullptr;
        m_managerName = 0;
    }
    flush();
}

void WaylandGammaBackend::teardown()
{
    if (!m_display) {
        return;
    }
    releaseManager();
    for (auto& output : m_outputs) {
        destroyOutput(output->output, output->boundVersion);
        output->output = nullptr;
    }
    m_outputs.clear();
    m_rampBuffer.clear();
    if (m_registry) {
        wl_proxy_set_user_data(reinterpret_cast<wl_proxy*>(m_registry), nullptr);
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
    m_available = false;
    flush();
    m_display = nullptr;
}

void WaylandGammaBackend::updateAvailable()
{
    bool available = false;
    if (m_manager) {
        for (const auto& output : m_outputs) {
            if (!output->failed) {
                available = true;
                break;
            }
        }
    }
    if (available == m_available) {
        return;
    }
    m_available = available;
    Q_EMIT availableChanged();
}

void WaylandGammaBackend::flush()
{
    if (m_display) {
        wl_display_flush(m_display);
    }
}

} // namespace PhosphorServiceNightLight
