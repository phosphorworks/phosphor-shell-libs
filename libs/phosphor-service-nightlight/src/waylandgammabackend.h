// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed): the wlr-gamma-control-unstable-v1 client.

#include <PhosphorServiceNightLight/GammaBackend.h>

#include <QString>

#include <cstdint>
#include <memory>
#include <vector>

struct wl_display;
struct wl_registry;
struct wl_output;
struct zwlr_gamma_control_manager_v1;
struct zwlr_gamma_control_v1;

namespace PhosphorServiceNightLight {

/// Binds zwlr_gamma_control_manager_v1 and every wl_output (up to v4) on the
/// session's Wayland display (Qt's, through QNativeInterface::QWaylandApplication,
/// or an explicit wl_display for tests), and while active holds one
/// zwlr_gamma_control_v1 per output, setting its ramps from a sealed memfd.
/// Destroying a control (on deactivation, output removal or destruction of the
/// backend) makes the compositor restore that output's original ramps.
///
/// Without a Wayland platform it stays empty and unavailable. Events arrive on
/// the display's default queue, which Qt dispatches on the GUI thread.
class WaylandGammaBackend : public GammaBackend
{
    Q_OBJECT

public:
    struct OutputInfo
    {
        uint32_t registryName = 0;
        uint32_t boundVersion = 0;
        QString name;
        QString description;
        bool done = false;
    };

    explicit WaylandGammaBackend(QObject* parent = nullptr);

    /// Bind against an explicit Wayland display (null stays inert). Intended for
    /// unit tests and callers that own a wl_display directly.
    explicit WaylandGammaBackend(wl_display* display, QObject* parent);

    ~WaylandGammaBackend() override;

    bool isAvailable() const override;
    void setActive(bool active) override;
    void setWhitePoint(const WhitePoint& white) override;
    void retry() override;

    /// Snapshot of currently bound outputs and their committed wl_output metadata.
    [[nodiscard]] std::vector<OutputInfo> outputs() const;

private:
    struct Output
    {
        WaylandGammaBackend* backend = nullptr;
        uint32_t name = 0;
        uint32_t boundVersion = 0;
        wl_output* output = nullptr;
        zwlr_gamma_control_v1* control = nullptr;
        uint32_t size = 0;
        bool failed = false;
        QString pendingOutputName;
        QString pendingDescription;
        QString outputName;
        QString description;
        bool doneReceived = false;
    };
    struct Listeners;
    friend struct Listeners;

    void attachDisplay(wl_display* display);
    void acquire(Output& output);
    void release(Output& output);
    void apply(Output& output);
    void fail(Output& output);
    void releaseManager();
    void teardown();
    void updateAvailable();
    void flush();

    wl_display* m_display = nullptr;
    wl_registry* m_registry = nullptr;
    zwlr_gamma_control_manager_v1* m_manager = nullptr;
    uint32_t m_managerName = 0;
    std::vector<std::unique_ptr<Output>> m_outputs;
    std::vector<quint16> m_rampBuffer;
    WhitePoint m_white;
    bool m_active = false;
    bool m_available = false;
};

} // namespace PhosphorServiceNightLight
