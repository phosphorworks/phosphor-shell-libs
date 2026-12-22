// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// WaylandGammaBackend tests against an in-process libwayland server over a
// socket pair. Covers wl_output v4 binding, metadata and done handling,
// wl_output_release on v3+ teardown, and v1/v2 destroy fallback.

#include "waylandgammabackend.h"

#include "wlr-gamma-control-unstable-v1-server-protocol.h"

#include <QSignalSpy>
#include <QTest>

#include <wayland-client.h>
#include <wayland-server.h>

#include <cstdint>
#include <memory>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <vector>

using PhosphorServiceNightLight::WaylandGammaBackend;
using PhosphorServiceNightLight::WhitePoint;

namespace {

class FakeGammaServer
{
    Q_DISABLE_COPY_MOVE(FakeGammaServer)

public:
    FakeGammaServer()
    {
        display = wl_display_create();
        if (!display) {
            qFatal("wl_display_create failed");
        }
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0) {
            qFatal("socketpair failed");
        }
        client = wl_client_create(display, fds[0]);
        if (!client) {
            qFatal("wl_client_create failed");
        }
        clientDisplay = wl_display_connect_to_fd(fds[1]);
        if (!clientDisplay) {
            qFatal("wl_display_connect_to_fd failed");
        }
    }

    ~FakeGammaServer()
    {
        if (clientDisplay) {
            wl_display_disconnect(clientDisplay);
            clientDisplay = nullptr;
        }
        if (client) {
            wl_client_destroy(client);
            client = nullptr;
        }
        for (wl_global* g : std::exchange(outputGlobals, {})) {
            wl_global_destroy(g);
        }
        if (managerGlobal) {
            wl_global_destroy(managerGlobal);
            managerGlobal = nullptr;
        }
        if (display) {
            wl_event_loop_dispatch(wl_display_get_event_loop(display), 0);
            wl_display_destroy_clients(display);
            wl_display_destroy(display);
            display = nullptr;
        }
    }

    [[nodiscard]] bool pump()
    {
        for (int round = 0; round < 8; ++round) {
            wl_display_flush(clientDisplay);
            wl_event_loop_dispatch(wl_display_get_event_loop(display), 0);
            wl_display_flush_clients(display);
            bool failed = false;
            while (wl_display_prepare_read(clientDisplay) != 0) {
                if (wl_display_dispatch_pending(clientDisplay) < 0) {
                    failed = true;
                    break;
                }
            }
            if (failed) {
                break;
            }
            pollfd fd{wl_display_get_fd(clientDisplay), POLLIN, 0};
            if (poll(&fd, 1, 0) > 0) {
                if (wl_display_read_events(clientDisplay) < 0) {
                    break;
                }
            } else {
                wl_display_cancel_read(clientDisplay);
            }
            if (wl_display_dispatch_pending(clientDisplay) < 0) {
                break;
            }
        }
        return wl_display_get_error(clientDisplay) == 0;
    }

    wl_global* advertiseOutput(uint32_t version)
    {
        auto* global = wl_global_create(display, &wl_output_interface, static_cast<int>(version), this, &bindOutput);
        outputGlobals.push_back(global);
        return global;
    }

    void withdrawOutput(wl_global* global)
    {
        if (std::erase(outputGlobals, global) > 0) {
            wl_global_destroy(global);
        }
    }

    void advertiseGammaManager()
    {
        managerGlobal = wl_global_create(display, &zwlr_gamma_control_manager_v1_interface, 1, this, &bindManager);
    }

    wl_display* display = nullptr;
    wl_client* client = nullptr;
    wl_display* clientDisplay = nullptr;

    std::vector<uint32_t> boundOutputVersions;
    std::vector<wl_resource*> outputResources;
    int outputReleaseCount = 0;
    int outputResourceDestroyedCount = 0;

    std::vector<wl_resource*> controlResources;
    int setGammaCount = 0;
    int controlDestroyedCount = 0;
    uint32_t gammaSizeOnCreate = 256;

private:
    static void bindOutput(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeGammaServer*>(data);
        auto* res = wl_resource_create(wlClient, &wl_output_interface, static_cast<int>(version), id);
        static constexpr struct wl_output_interface kOutputImpl = {
            .release =
                [](wl_client*, wl_resource* resource) {
                    auto* server = static_cast<FakeGammaServer*>(wl_resource_get_user_data(resource));
                    ++server->outputReleaseCount;
                    wl_resource_destroy(resource);
                },
        };
        wl_resource_set_implementation(res, &kOutputImpl, self, [](wl_resource* resource) {
            auto* server = static_cast<FakeGammaServer*>(wl_resource_get_user_data(resource));
            std::erase(server->outputResources, resource);
            ++server->outputResourceDestroyedCount;
        });
        self->boundOutputVersions.push_back(version);
        self->outputResources.push_back(res);
    }

    static void bindManager(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeGammaServer*>(data);
        auto* res =
            wl_resource_create(wlClient, &zwlr_gamma_control_manager_v1_interface, static_cast<int>(version), id);
        static constexpr struct zwlr_gamma_control_manager_v1_interface kManagerImpl = {
            .get_gamma_control =
                [](wl_client* c, wl_resource* resource, uint32_t controlId, wl_resource* outputRes) {
                    Q_UNUSED(outputRes)
                    auto* server = static_cast<FakeGammaServer*>(wl_resource_get_user_data(resource));
                    auto* ctrl = wl_resource_create(c, &zwlr_gamma_control_v1_interface, 1, controlId);
                    static constexpr struct zwlr_gamma_control_v1_interface kCtrlImpl = {
                        .set_gamma =
                            [](wl_client*, wl_resource* ctrlRes, int32_t fd) {
                                auto* s = static_cast<FakeGammaServer*>(wl_resource_get_user_data(ctrlRes));
                                ++s->setGammaCount;
                                ::close(fd);
                            },
                        .destroy =
                            [](wl_client*, wl_resource* ctrlRes) {
                                wl_resource_destroy(ctrlRes);
                            },
                    };
                    wl_resource_set_implementation(ctrl, &kCtrlImpl, server, [](wl_resource* ctrlRes) {
                        auto* s = static_cast<FakeGammaServer*>(wl_resource_get_user_data(ctrlRes));
                        std::erase(s->controlResources, ctrlRes);
                        ++s->controlDestroyedCount;
                    });
                    server->controlResources.push_back(ctrl);
                    if (server->gammaSizeOnCreate > 0) {
                        zwlr_gamma_control_v1_send_gamma_size(ctrl, server->gammaSizeOnCreate);
                    }
                },
            .destroy =
                [](wl_client*, wl_resource* resource) {
                    wl_resource_destroy(resource);
                },
        };
        wl_resource_set_implementation(res, &kManagerImpl, self, nullptr);
    }

    std::vector<wl_global*> outputGlobals;
    wl_global* managerGlobal = nullptr;
};

} // namespace

class TestWaylandGammaBackend : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void inertWithoutDisplay()
    {
        WaylandGammaBackend backend(nullptr, nullptr);
        QCOMPARE(backend.isAvailable(), false);
        QVERIFY(backend.outputs().empty());
    }

    void v4BindsCapturesMetadataAndReleasesOnRemoval()
    {
        FakeGammaServer server;
        wl_global* outputGlobal = server.advertiseOutput(4);
        server.advertiseGammaManager();

        WaylandGammaBackend backend(server.clientDisplay, nullptr);
        QSignalSpy availableSpy(&backend, &WaylandGammaBackend::availableChanged);
        QVERIFY(server.pump());

        QCOMPARE(backend.isAvailable(), true);
        QCOMPARE(availableSpy.count(), 1);
        QCOMPARE(server.boundOutputVersions.size(), std::size_t{1});
        QCOMPARE(server.boundOutputVersions[0], 4u);
        QCOMPARE(server.outputResources.size(), std::size_t{1});

        auto outputs = backend.outputs();
        QCOMPARE(outputs.size(), std::size_t{1});
        QCOMPARE(outputs[0].boundVersion, 4u);
        QCOMPARE(outputs[0].done, false);
        QVERIFY(outputs[0].name.isEmpty());
        QVERIFY(outputs[0].description.isEmpty());

        // Send all v4 wl_output events before done: metadata commits atomically on done.
        wl_resource* outRes = server.outputResources[0];
        wl_output_send_geometry(outRes, 0, 0, 527, 296, WL_OUTPUT_SUBPIXEL_UNKNOWN, "Vendor", "Model",
                                WL_OUTPUT_TRANSFORM_NORMAL);
        wl_output_send_mode(outRes, WL_OUTPUT_MODE_CURRENT, 2560, 1440, 144000);
        wl_output_send_scale(outRes, 2);
        wl_output_send_name(outRes, "DP-1");
        wl_output_send_description(outRes, "Vendor Model 27");
        QVERIFY(server.pump());

        outputs = backend.outputs();
        QCOMPARE(outputs[0].done, false);
        QVERIFY(outputs[0].name.isEmpty());
        QVERIFY(outputs[0].description.isEmpty());

        wl_output_send_done(outRes);
        QVERIFY(server.pump());

        outputs = backend.outputs();
        QCOMPARE(outputs[0].done, true);
        QCOMPARE(outputs[0].name, QStringLiteral("DP-1"));
        QCOMPARE(outputs[0].description, QStringLiteral("Vendor Model 27"));

        // Description update commits on the next done event.
        wl_output_send_description(outRes, "Vendor Model 27 (HDR)");
        wl_output_send_done(outRes);
        QVERIFY(server.pump());
        outputs = backend.outputs();
        QCOMPARE(outputs[0].description, QStringLiteral("Vendor Model 27 (HDR)"));

        // Activate gamma control and verify ramp upload.
        backend.setWhitePoint(WhitePoint{1.0, 0.85, 0.70});
        backend.setActive(true);
        QVERIFY(server.pump());
        QCOMPARE(server.setGammaCount, 1);

        // Removing the wl_output global releases both the gamma control and wl_output via v3+ release.
        server.withdrawOutput(outputGlobal);
        QVERIFY(server.pump());

        QCOMPARE(server.controlDestroyedCount, 1);
        QCOMPARE(server.outputReleaseCount, 1);
        QCOMPARE(server.outputResourceDestroyedCount, 1);
        QVERIFY(backend.outputs().empty());
        QCOMPARE(backend.isAvailable(), false);
        QCOMPARE(availableSpy.count(), 2);
    }

    void teardownReleasesV3AndV4Outputs()
    {
        FakeGammaServer server;
        server.advertiseOutput(3);
        server.advertiseOutput(4);
        server.advertiseGammaManager();

        {
            WaylandGammaBackend backend(server.clientDisplay, nullptr);
            QVERIFY(server.pump());
            QCOMPARE(server.boundOutputVersions.size(), std::size_t{2});
            QCOMPARE(server.boundOutputVersions[0], 3u);
            QCOMPARE(server.boundOutputVersions[1], 4u);
            QCOMPARE(server.outputReleaseCount, 0);
        }
        QVERIFY(server.pump());
        QCOMPARE(server.outputReleaseCount, 2);
        QCOMPARE(server.outputResourceDestroyedCount, 2);
    }

    void v1AndV2FallbackUsesDestroyWithoutRelease()
    {
        FakeGammaServer server;
        wl_global* v1Global = server.advertiseOutput(1);
        wl_global* v2Global = server.advertiseOutput(2);
        server.advertiseGammaManager();

        {
            WaylandGammaBackend backend(server.clientDisplay, nullptr);
            QVERIFY(server.pump());

            QCOMPARE(server.boundOutputVersions.size(), std::size_t{2});
            QCOMPARE(server.boundOutputVersions[0], 1u);
            QCOMPARE(server.boundOutputVersions[1], 2u);
            QCOMPARE(server.outputResources.size(), std::size_t{2});

            // Deliver v1 and v2 events. Neither sends name or description.
            wl_output_send_geometry(server.outputResources[0], 0, 0, 300, 200, WL_OUTPUT_SUBPIXEL_NONE, "A", "B",
                                    WL_OUTPUT_TRANSFORM_NORMAL);
            wl_output_send_mode(server.outputResources[0], WL_OUTPUT_MODE_CURRENT, 1920, 1080, 60000);
            wl_output_send_geometry(server.outputResources[1], 1920, 0, 300, 200, WL_OUTPUT_SUBPIXEL_NONE, "C", "D",
                                    WL_OUTPUT_TRANSFORM_NORMAL);
            wl_output_send_mode(server.outputResources[1], WL_OUTPUT_MODE_CURRENT, 1920, 1080, 60000);
            wl_output_send_scale(server.outputResources[1], 2);
            wl_output_send_done(server.outputResources[1]);
            QVERIFY(server.pump());

            const auto outputs = backend.outputs();
            QCOMPARE(outputs.size(), std::size_t{2});
            QCOMPARE(outputs[0].boundVersion, 1u);
            QCOMPARE(outputs[0].done, false);
            QCOMPARE(outputs[1].boundVersion, 2u);
            QCOMPARE(outputs[1].done, true);

            // Withdraw v1 global: client uses wl_output_destroy (no wire release request).
            server.withdrawOutput(v1Global);
            QVERIFY(server.pump());
            QCOMPARE(server.outputReleaseCount, 0);
            QCOMPARE(backend.outputs().size(), std::size_t{1});

            // Teardown destroys remaining v2 output without sending release.
            Q_UNUSED(v2Global)
        }
        QVERIFY(server.pump());
        QCOMPARE(server.outputReleaseCount, 0);
    }
};

QTEST_GUILESS_MAIN(TestWaylandGammaBackend)
#include "test_waylandgammabackend.moc"
