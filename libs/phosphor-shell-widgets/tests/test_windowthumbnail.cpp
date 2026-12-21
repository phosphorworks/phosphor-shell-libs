// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../src/LiveCaptureCoordinator.h"
#include "../src/WindowThumbnail.h"

#include "FakeWaylandServer.h"
#include "ext-foreign-toplevel-list-v1-server-protocol.h"
#include "ext-image-capture-source-v1-server-protocol.h"
#include "ext-image-copy-capture-v1-server-protocol.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRect>
#include <QSignalSpy>
#include <QSize>
#include <QtTest>

#include <wayland-client-protocol.h>
#include <wayland-server-protocol.h>
#include <wayland-server.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace {

class FakeCaptureCompositor : public FakeWaylandServer
{
public:
    struct SourceRecord
    {
        FakeCaptureCompositor* comp = nullptr;
        wl_resource* resource = nullptr;
        bool isOutput = false;
        wl_resource* targetRes = nullptr;
    };

    struct SessionRecord
    {
        FakeCaptureCompositor* comp = nullptr;
        wl_resource* resource = nullptr;
        wl_resource* sourceRes = nullptr;
        uint32_t options = 0;
        wl_resource* activeFrame = nullptr;
    };

    struct FrameRecord
    {
        FakeCaptureCompositor* comp = nullptr;
        SessionRecord* session = nullptr;
        wl_resource* resource = nullptr;
        wl_resource* attachedBuffer = nullptr;
        QList<QRect> clientDamage;
        bool captured = false;
    };

    FakeCaptureCompositor()
    {
        wl_display_init_shm(display);
        wl_display_add_shm_format(display, WL_SHM_FORMAT_ABGR8888);
        wl_display_add_shm_format(display, WL_SHM_FORMAT_XBGR8888);
    }

    ~FakeCaptureCompositor()
    {
        shutdown();
        withdrawAllGlobals();
    }

    void advertiseAllGlobals()
    {
        outputGlobal = wl_global_create(display, &wl_output_interface, 4, this, &FakeCaptureCompositor::bindOutput);
        toplevelListGlobal = wl_global_create(display, &ext_foreign_toplevel_list_v1_interface, 1, this,
                                              &FakeCaptureCompositor::bindToplevelList);
        outputSourceGlobal = wl_global_create(display, &ext_output_image_capture_source_manager_v1_interface, 1, this,
                                              &FakeCaptureCompositor::bindOutputSourceMgr);
        toplevelSourceGlobal =
            wl_global_create(display, &ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1, this,
                             &FakeCaptureCompositor::bindToplevelSourceMgr);
        captureManagerGlobal = wl_global_create(display, &ext_image_copy_capture_manager_v1_interface, 1, this,
                                                &FakeCaptureCompositor::bindCaptureMgr);
    }

    void withdrawOutputGlobal()
    {
        if (outputGlobal) {
            wl_global_destroy(outputGlobal);
            outputGlobal = nullptr;
        }
    }

    void withdrawAllGlobals()
    {
        if (captureManagerGlobal) {
            wl_global_destroy(captureManagerGlobal);
            captureManagerGlobal = nullptr;
        }
        if (toplevelSourceGlobal) {
            wl_global_destroy(toplevelSourceGlobal);
            toplevelSourceGlobal = nullptr;
        }
        if (outputSourceGlobal) {
            wl_global_destroy(outputSourceGlobal);
            outputSourceGlobal = nullptr;
        }
        if (toplevelListGlobal) {
            wl_global_destroy(toplevelListGlobal);
            toplevelListGlobal = nullptr;
        }
        if (outputGlobal) {
            wl_global_destroy(outputGlobal);
            outputGlobal = nullptr;
        }
    }

    wl_resource* sendToplevel(const char* id, const char* title, const char* appId)
    {
        if (!toplevelListRes) {
            return nullptr;
        }
        wl_resource* hres = wl_resource_create(client, &ext_foreign_toplevel_handle_v1_interface, 1, 0);
        static constexpr struct ext_foreign_toplevel_handle_v1_interface kHandleImpl = {
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(hres, &kHandleImpl, this, nullptr);
        ext_foreign_toplevel_list_v1_send_toplevel(toplevelListRes, hres);
        ext_foreign_toplevel_handle_v1_send_identifier(hres, id);
        ext_foreign_toplevel_handle_v1_send_title(hres, title);
        ext_foreign_toplevel_handle_v1_send_app_id(hres, appId);
        ext_foreign_toplevel_handle_v1_send_done(hres);
        return hres;
    }

    void closeToplevel(wl_resource* handleRes)
    {
        if (handleRes) {
            ext_foreign_toplevel_handle_v1_send_closed(handleRes);
        }
    }

    void sendConstraints(SessionRecord* session, uint32_t width, uint32_t height, const QList<uint32_t>& shmFormats)
    {
        if (!session || !session->resource) {
            return;
        }
        ext_image_copy_capture_session_v1_send_buffer_size(session->resource, width, height);
        for (const uint32_t fmt : shmFormats) {
            ext_image_copy_capture_session_v1_send_shm_format(session->resource, fmt);
        }
        ext_image_copy_capture_session_v1_send_done(session->resource);
    }

    void fillFrameAndReady(FrameRecord* frame, const std::function<uint32_t(int32_t, int32_t)>& pixelFn,
                           uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL)
    {
        if (!frame || !frame->resource) {
            return;
        }
        if (frame->attachedBuffer) {
            if (wl_shm_buffer* shmBuf = wl_shm_buffer_get(frame->attachedBuffer)) {
                wl_shm_buffer_begin_access(shmBuf);
                const int32_t w = wl_shm_buffer_get_width(shmBuf);
                const int32_t h = wl_shm_buffer_get_height(shmBuf);
                const int32_t stride = wl_shm_buffer_get_stride(shmBuf);
                auto* base = static_cast<uint8_t*>(wl_shm_buffer_get_data(shmBuf));
                for (int32_t y = 0; y < h; ++y) {
                    auto* row = reinterpret_cast<uint32_t*>(base + static_cast<std::size_t>(y) * stride);
                    for (int32_t x = 0; x < w; ++x) {
                        row[x] = pixelFn(x, y);
                    }
                }
                wl_shm_buffer_end_access(shmBuf);
            }
        }
        ext_image_copy_capture_frame_v1_send_transform(frame->resource, transform);
        ext_image_copy_capture_frame_v1_send_ready(frame->resource);
    }

    void failFrame(FrameRecord* frame, uint32_t reason)
    {
        if (frame && frame->resource) {
            ext_image_copy_capture_frame_v1_send_failed(frame->resource, reason);
        }
    }

    void stopSession(SessionRecord* session)
    {
        if (session && session->resource) {
            ext_image_copy_capture_session_v1_send_stopped(session->resource);
        }
    }

    wl_global* outputGlobal = nullptr;
    wl_global* toplevelListGlobal = nullptr;
    wl_global* outputSourceGlobal = nullptr;
    wl_global* toplevelSourceGlobal = nullptr;
    wl_global* captureManagerGlobal = nullptr;
    wl_resource* toplevelListRes = nullptr;

    std::vector<std::unique_ptr<SourceRecord>> sources;
    std::vector<std::unique_ptr<SessionRecord>> sessions;
    std::vector<std::unique_ptr<FrameRecord>> frames;

    int sessionsCreated = 0;
    int sessionsDestroyed = 0;
    int captureRequests = 0;

private:
    static void bindOutput(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        wl_resource* res = wl_resource_create(wlClient, &wl_output_interface, static_cast<int>(version), id);
        static constexpr struct wl_output_interface kOutputImpl = {
            .release =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(res, &kOutputImpl, data, nullptr);
        wl_output_send_name(res, "DP-1");
        wl_output_send_done(res);
    }

    static void bindToplevelList(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(data);
        wl_resource* res =
            wl_resource_create(wlClient, &ext_foreign_toplevel_list_v1_interface, static_cast<int>(version), id);
        static constexpr struct ext_foreign_toplevel_list_v1_interface kListImpl = {
            .stop =
                [](wl_client*, wl_resource* r) {
                    ext_foreign_toplevel_list_v1_send_finished(r);
                },
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(res, &kListImpl, self, [](wl_resource* r) {
            auto* comp = static_cast<FakeCaptureCompositor*>(wl_resource_get_user_data(r));
            if (comp && comp->toplevelListRes == r) {
                comp->toplevelListRes = nullptr;
            }
        });
        self->toplevelListRes = res;
    }

    static void bindOutputSourceMgr(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(data);
        wl_resource* res = wl_resource_create(wlClient, &ext_output_image_capture_source_manager_v1_interface,
                                              static_cast<int>(version), id);
        static constexpr struct ext_output_image_capture_source_manager_v1_interface kImpl = {
            .create_source = &FakeCaptureCompositor::handleCreateOutputSource,
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(res, &kImpl, self, nullptr);
    }

    static void bindToplevelSourceMgr(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(data);
        wl_resource* res = wl_resource_create(wlClient, &ext_foreign_toplevel_image_capture_source_manager_v1_interface,
                                              static_cast<int>(version), id);
        static constexpr struct ext_foreign_toplevel_image_capture_source_manager_v1_interface kImpl = {
            .create_source = &FakeCaptureCompositor::handleCreateToplevelSource,
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(res, &kImpl, self, nullptr);
    }

    static void createSourceCommon(FakeCaptureCompositor* self, wl_client* wlClient, uint32_t sourceId, bool isOutput,
                                   wl_resource* targetRes)
    {
        wl_resource* srcRes = wl_resource_create(wlClient, &ext_image_capture_source_v1_interface, 1, sourceId);
        auto rec = std::make_unique<SourceRecord>(SourceRecord{self, srcRes, isOutput, targetRes});
        SourceRecord* raw = rec.get();
        self->sources.push_back(std::move(rec));
        static constexpr struct ext_image_capture_source_v1_interface kSrcImpl = {
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(srcRes, &kSrcImpl, raw, [](wl_resource* r) {
            auto* sr = static_cast<SourceRecord*>(wl_resource_get_user_data(r));
            if (sr) {
                sr->resource = nullptr;
            }
        });
    }

    static void handleCreateOutputSource(wl_client* wlClient, wl_resource* mgrRes, uint32_t sourceId,
                                         wl_resource* outputRes)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(wl_resource_get_user_data(mgrRes));
        createSourceCommon(self, wlClient, sourceId, true, outputRes);
    }

    static void handleCreateToplevelSource(wl_client* wlClient, wl_resource* mgrRes, uint32_t sourceId,
                                           wl_resource* handleRes)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(wl_resource_get_user_data(mgrRes));
        createSourceCommon(self, wlClient, sourceId, false, handleRes);
    }

    static void bindCaptureMgr(wl_client* wlClient, void* data, uint32_t version, uint32_t id)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(data);
        wl_resource* res =
            wl_resource_create(wlClient, &ext_image_copy_capture_manager_v1_interface, static_cast<int>(version), id);
        static constexpr struct ext_image_copy_capture_manager_v1_interface kImpl = {
            .create_session = &FakeCaptureCompositor::handleCreateSession,
            .create_pointer_cursor_session = [](wl_client*, wl_resource*, uint32_t, wl_resource*, wl_resource*) { },
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(res, &kImpl, self, nullptr);
    }

    static void handleCreateSession(wl_client* wlClient, wl_resource* mgrRes, uint32_t sessionId,
                                    wl_resource* sourceRes, uint32_t options)
    {
        auto* self = static_cast<FakeCaptureCompositor*>(wl_resource_get_user_data(mgrRes));
        wl_resource* sesRes = wl_resource_create(wlClient, &ext_image_copy_capture_session_v1_interface, 1, sessionId);
        auto rec = std::make_unique<SessionRecord>(SessionRecord{self, sesRes, sourceRes, options, nullptr});
        SessionRecord* raw = rec.get();
        self->sessions.push_back(std::move(rec));
        static constexpr struct ext_image_copy_capture_session_v1_interface kSesImpl = {
            .create_frame = &FakeCaptureCompositor::handleCreateFrame,
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
        };
        wl_resource_set_implementation(sesRes, &kSesImpl, raw, [](wl_resource* r) {
            auto* sr = static_cast<SessionRecord*>(wl_resource_get_user_data(r));
            if (sr && sr->comp) {
                sr->resource = nullptr;
                ++sr->comp->sessionsDestroyed;
            }
        });
        ++self->sessionsCreated;
    }

    static void handleCreateFrame(wl_client* wlClient, wl_resource* sesRes, uint32_t frameId)
    {
        auto* session = static_cast<SessionRecord*>(wl_resource_get_user_data(sesRes));
        FakeCaptureCompositor* self = session->comp;
        wl_resource* fRes = wl_resource_create(wlClient, &ext_image_copy_capture_frame_v1_interface, 1, frameId);
        auto rec = std::make_unique<FrameRecord>(FrameRecord{self, session, fRes, nullptr, {}, false});
        FrameRecord* raw = rec.get();
        session->activeFrame = fRes;
        self->frames.push_back(std::move(rec));
        static constexpr struct ext_image_copy_capture_frame_v1_interface kFrameImpl = {
            .destroy =
                [](wl_client*, wl_resource* r) {
                    wl_resource_destroy(r);
                },
            .attach_buffer =
                [](wl_client*, wl_resource* r, wl_resource* buffer) {
                    auto* fr = static_cast<FrameRecord*>(wl_resource_get_user_data(r));
                    fr->attachedBuffer = buffer;
                },
            .damage_buffer =
                [](wl_client*, wl_resource* r, int32_t x, int32_t y, int32_t width, int32_t height) {
                    auto* fr = static_cast<FrameRecord*>(wl_resource_get_user_data(r));
                    fr->clientDamage.append(QRect(x, y, width, height));
                },
            .capture =
                [](wl_client*, wl_resource* r) {
                    auto* fr = static_cast<FrameRecord*>(wl_resource_get_user_data(r));
                    fr->captured = true;
                    ++fr->comp->captureRequests;
                },
        };
        wl_resource_set_implementation(fRes, &kFrameImpl, raw, [](wl_resource* r) {
            auto* fr = static_cast<FrameRecord*>(wl_resource_get_user_data(r));
            if (fr) {
                fr->resource = nullptr;
                if (fr->session && fr->session->activeFrame == r) {
                    fr->session->activeFrame = nullptr;
                }
            }
        });
    }
};

struct CoordinatorOverrideGuard
{
    explicit CoordinatorOverrideGuard(LiveCaptureCoordinator* coord)
    {
        LiveCaptureCoordinator::setTestOverride(coord);
    }
    ~CoordinatorOverrideGuard()
    {
        LiveCaptureCoordinator::setTestOverride(nullptr);
    }
};

template<typename T>
T* findVisualChild(QQuickItem* root, const QString& name)
{
    if (!root) {
        return nullptr;
    }
    if (root->objectName() == name) {
        if (auto* matched = qobject_cast<T*>(root)) {
            return matched;
        }
    }
    for (QQuickItem* child : root->childItems()) {
        if (auto* found = findVisualChild<T>(child, name)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

class TestWindowThumbnail : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void offscreenIdleFallbackStaysInert()
    {
        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        QCOMPARE(thumb.status(), WindowThumbnail::Null);
        QVERIFY(!thumb.hasFrame());
        QVERIFY(!thumb.hasActiveSession());
        QCOMPARE(thumb.sourceSize(), QSize());
        QCOMPARE(thumb.refreshIntervalMs(), 200);
        QCOMPARE(thumb.fillMode(), WindowThumbnail::PreserveAspectFit);

        thumb.setSize(QSizeF(200, 120));
        thumb.setWindowId(QStringLiteral("view-1"));
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasFrame());
        QVERIFY(!thumb.hasActiveSession());

        thumb.setWindowId(QString());
        thumb.setScreenName(QStringLiteral("DP-1"));
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasFrame());

        thumb.setActive(false);
        QCOMPARE(thumb.status(), WindowThumbnail::Null);
    }

    void windowIdResolutionAcceptsBareAndCompositeIds()
    {
        QCOMPARE(LiveCaptureCoordinator::resolveToplevelIdentifier(QStringLiteral("view-42")),
                 QStringLiteral("view-42"));
        QCOMPARE(LiveCaptureCoordinator::resolveToplevelIdentifier(QStringLiteral("org.example.editor|view-42")),
                 QStringLiteral("view-42"));
        QCOMPARE(LiveCaptureCoordinator::resolveToplevelIdentifier(QStringLiteral("org.example.app|x11-7")),
                 QStringLiteral("x11-7"));
        QCOMPARE(LiveCaptureCoordinator::resolveToplevelIdentifier(QStringLiteral("org.example.editor|")), QString());
        QCOMPARE(LiveCaptureCoordinator::resolveToplevelIdentifier(QString()), QString());

        QVERIFY(LiveCaptureCoordinator::matchesToplevelIdentifier(QStringLiteral("org.example.editor|view-42"),
                                                                  QStringLiteral("view-42")));
        QVERIFY(
            LiveCaptureCoordinator::matchesToplevelIdentifier(QStringLiteral("view-42"), QStringLiteral("view-42")));
        QVERIFY(!LiveCaptureCoordinator::matchesToplevelIdentifier(QStringLiteral("org.example.editor|view-42"),
                                                                   QStringLiteral("view-99")));
        QVERIFY(!LiveCaptureCoordinator::matchesToplevelIdentifier(QStringLiteral("org.example.editor|"),
                                                                   QStringLiteral("org.example.editor")));
    }

    void inverseTransformRestoresAllWaylandOrientations()
    {
        using Transform = PhosphorWayland::ExtImageCopyCaptureFrame::BufferTransform;

        // Reference upright 2x2 image:
        //   (0,0)=R  (1,0)=G
        //   (0,1)=B  (1,1)=Y
        const QRgb R = qRgba(255, 0, 0, 255);
        const QRgb G = qRgba(0, 255, 0, 255);
        const QRgb B = qRgba(0, 0, 255, 255);
        const QRgb Y = qRgba(255, 255, 0, 255);

        auto make2x2 = [](QRgb tl, QRgb tr, QRgb bl, QRgb br) {
            QImage img(2, 2, QImage::Format_ARGB32);
            img.setPixel(0, 0, tl);
            img.setPixel(1, 0, tr);
            img.setPixel(0, 1, bl);
            img.setPixel(1, 1, br);
            return img;
        };

        auto checkUpright = [&](const QImage& got, const char* label) {
            QVERIFY2(got.size() == QSize(2, 2), label);
            QCOMPARE(got.pixel(0, 0), R);
            QCOMPARE(got.pixel(1, 0), G);
            QCOMPARE(got.pixel(0, 1), B);
            QCOMPARE(got.pixel(1, 1), Y);
        };

        // Normal: R G / B Y
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(R, G, B, Y), Transform::Normal), "Normal");
        // Rotated90 (90 CCW): G Y / R B
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(G, Y, R, B), Transform::Rotated90), "Rotated90");
        // Rotated180: Y B / G R
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(Y, B, G, R), Transform::Rotated180), "Rotated180");
        // Rotated270 (90 CW): B R / Y G
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(B, R, Y, G), Transform::Rotated270), "Rotated270");
        // Flipped (horizontal): G R / Y B
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(G, R, Y, B), Transform::Flipped), "Flipped");
        // Flipped90 (FlipH then 90 CCW): R B / G Y
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(R, B, G, Y), Transform::Flipped90), "Flipped90");
        // Flipped180 (FlipH then 180 = FlipV): B Y / R G
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(B, Y, R, G), Transform::Flipped180), "Flipped180");
        // Flipped270 (FlipH then 90 CW): Y G / B R
        checkUpright(WindowThumbnail::applyInverseTransform(make2x2(Y, G, B, R), Transform::Flipped270), "Flipped270");
    }

    void activeVisibleSizeAndWindowGatingZeroCostWhenHidden()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-10", "Notes", "org.example.notes") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        // Window starts hidden: must not open a session.
        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setSize(QSizeF(160, 100));
        thumb.setWindowId(QStringLiteral("org.example.notes|view-10"));
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsCreated, 0);
        QCOMPARE(thumb.status(), WindowThumbnail::Null);

        // Show window, but item inactive: still zero sessions.
        thumb.setActive(false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsCreated, 0);

        // Active, but invisible: still zero sessions.
        thumb.setVisible(false);
        thumb.setActive(true);
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsCreated, 0);

        // Visible, but zero size: still zero sessions.
        thumb.setSize(QSizeF(0, 100));
        thumb.setVisible(true);
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsCreated, 0);

        // Positive size: session opens immediately.
        thumb.setSize(QSizeF(160, 100));
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsCreated, 1);
        QVERIFY(thumb.hasActiveSession());
        QCOMPARE(thumb.status(), WindowThumbnail::Loading);

        // Hiding the item tears down the session immediately.
        thumb.setVisible(false);
        QVERIFY(server.pump());
        QCOMPARE(server.sessionsDestroyed, 1);
        QVERIFY(!thumb.hasActiveSession());
        QCOMPARE(thumb.status(), WindowThumbnail::Null);
    }

    void endToEndToplevelCaptureWithCompositeIdAndTransform()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-42", "Editor", "org.example.editor") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(200, 120));
        thumb.setWindowId(QStringLiteral("org.example.editor|view-42"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        server.sendConstraints(server.sessions[0].get(), 4, 2, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());

        QCOMPARE(server.captureRequests, 1);
        QCOMPARE(server.frames.size(), std::size_t{1});
        QCOMPARE(server.frames[0]->clientDamage, QList<QRect>{QRect(0, 0, 4, 2)});

        // Fill a 4x2 buffer rotated 90 degrees counter-clockwise.
        // Buffer pixel (0, 0) maps to top-right (1, 0), and (0, 1) maps to top-left (0, 0).
        constexpr uint32_t kCyan = 0xFF00E5FFu;
        constexpr uint32_t kAmber = 0xFFFFAA00u;
        server.fillFrameAndReady(
            server.frames[0].get(),
            [](int32_t x, int32_t y) {
                return (x == 0 && y == 1) ? kAmber : kCyan;
            },
            WL_OUTPUT_TRANSFORM_90);
        QVERIFY(server.pump());

        QVERIFY(thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Ready);
        QCOMPARE(thumb.sourceSize(), QSize(2, 4));
        const QImage frame = thumb.latestFrame();
        QCOMPARE(frame.size(), QSize(2, 4));
        QCOMPARE(frame.pixel(0, 0), kAmber);
        QCOMPARE(frame.pixel(1, 0), kCyan);

        // Switching to an unknown window clears the previous frame immediately.
        thumb.setWindowId(QStringLiteral("view-missing"));
        QVERIFY(server.pump());
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(thumb.latestFrame().isNull());
    }

    void bufferConstraintsRenegotiationReallocatesAndRecovers()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-7", "Terminal", "org.example.term") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(10);
        thumb.setSize(QSizeF(200, 120));
        thumb.setWindowId(QStringLiteral("view-7"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        server.sendConstraints(server.sessions[0].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{1});

        // First frame fails with BufferConstraints before new constraints arrive.
        server.failFrame(server.frames[0].get(), EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
        QVERIFY(server.pump());
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(server.frames.size(), std::size_t{1});

        // Compositor sends updated constraints: client allocates new 8x6 buffer and captures.
        server.sendConstraints(server.sessions[0].get(), 8, 6, {WL_SHM_FORMAT_XRGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{2});
        QVERIFY(server.frames[1]->captured);

        constexpr uint32_t kGreen = 0xFF22CC66u;
        server.fillFrameAndReady(server.frames[1].get(), [](int32_t, int32_t) {
            return kGreen;
        });
        QVERIFY(server.pump());

        QVERIFY(thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Ready);
        QCOMPARE(thumb.sourceSize(), QSize(8, 6));
        QCOMPARE(thumb.latestFrame().pixel(3, 3), kGreen);
    }

    void constraintsArrivingBeforeFailedAndBackoffRecoverCleanly()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-retry", "Retry", "org.example.retry") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(0);
        thumb.setSize(QSizeF(160, 100));
        thumb.setWindowId(QStringLiteral("view-retry"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        server.sendConstraints(server.sessions[0].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{1});

        // Repeatedly send new constraints BEFORE failing the in-flight frame,
        // exceeding kMaxImmediateConstraintRetries (4) so backoff triggers instead
        // of wedging permanently.
        for (int i = 0; i < 5; ++i) {
            const uint32_t dim = static_cast<uint32_t>(6 + i * 2);
            auto* currentFrame = server.frames.back().get();
            server.sendConstraints(server.sessions[0].get(), dim, dim, {WL_SHM_FORMAT_ARGB8888});
            QVERIFY(server.pump());
            server.failFrame(currentFrame, EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS);
            QVERIFY(server.pump());
            if (i < 4) {
                QCOMPARE(server.frames.size(), static_cast<std::size_t>(i + 2));
            }
        }

        // On the 5th consecutive failure, client backed off to the timer (not wedged).
        QCOMPARE(server.frames.size(), std::size_t{5});
        QTRY_VERIFY_WITH_TIMEOUT(server.pump() && server.frames.size() == std::size_t{6}, 500);
        QVERIFY(server.frames.back()->captured);

        constexpr uint32_t kPurple = 0xFFAA44EEu;
        server.fillFrameAndReady(server.frames.back().get(), [](int32_t, int32_t) {
            return kPurple;
        });
        QVERIFY(server.pump());
        QVERIFY(thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Ready);
        QCOMPARE(thumb.sourceSize(), QSize(14, 14));
        QCOMPARE(thumb.latestFrame().pixel(0, 0), kPurple);
    }

    void inFlightZeroAndDmabufOnlyConstraintsKeepBufferUntilFrameEnds()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-dmabuf", "Gpu", "org.example.gpu") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(10);
        thumb.setSize(QSizeF(160, 100));
        thumb.setWindowId(QStringLiteral("view-dmabuf"));
        QVERIFY(server.pump());

        server.sendConstraints(server.sessions[0].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{1});

        // While frame 0 is in flight, compositor sends 0x0 and then DMA-BUF-only
        // (empty SHM formats). The in-flight buffer must stay intact so frame 0
        // can still finish cleanly if the compositor completes it.
        server.sendConstraints(server.sessions[0].get(), 0, 0, {});
        QVERIFY(server.pump());
        server.sendConstraints(server.sessions[0].get(), 8, 8, {});
        QVERIFY(server.pump());

        server.fillFrameAndReady(server.frames[0].get(), [](int32_t, int32_t) {
            return 0xFF112233u;
        });
        QVERIFY(server.pump());
        QVERIFY(thumb.hasFrame());
        QCOMPARE(thumb.latestFrame().pixel(0, 0), 0xFF112233u);

        // Next capture sees DMA-BUF-only (no SHM formats) and transitions cleanly
        // to Unavailable with hasFrame == false.
        QTRY_COMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasFrame());
        QVERIFY(thumb.latestFrame().isNull());
    }

    void frameFailedStoppedTearsDownSessionCleanly()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-stop-frame", "StopFrame", "org.example.stop") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(160, 100));
        thumb.setWindowId(QStringLiteral("view-stop-frame"));
        QVERIFY(server.pump());

        server.sendConstraints(server.sessions[0].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{1});

        server.failFrame(server.frames[0].get(), EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_STOPPED);
        QVERIFY(server.pump());
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasActiveSession());
        QCOMPARE(server.sessionsDestroyed, 1);
    }

    void outputGlobalRemoveInvalidatesOutputSession()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(coord.hasOutput(QStringLiteral("DP-1")));

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(160, 90));
        thumb.setScreenName(QStringLiteral("DP-1"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        server.sendConstraints(server.sessions[0].get(), 6, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        server.fillFrameAndReady(server.frames[0].get(), [](int32_t, int32_t) {
            return 0xFF3388CCu;
        });
        QVERIFY(server.pump());
        QVERIFY(thumb.hasFrame());

        // Compositor withdraws wl_output global -> session tears down and falls back.
        server.withdrawOutputGlobal();
        QVERIFY(server.pump());
        QVERIFY(!coord.hasOutput(QStringLiteral("DP-1")));
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasActiveSession());
    }

    void coordinatorShutdownStopsActiveThumbnailsAndSupportsReinit()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-sd", "Shutdown", "org.example.sd") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail toplevelThumb(window.contentItem());
        toplevelThumb.setCoordinator(&coord);
        toplevelThumb.setRefreshIntervalMs(5000);
        toplevelThumb.setSize(QSizeF(120, 80));
        toplevelThumb.setWindowId(QStringLiteral("view-sd"));

        WindowThumbnail outputThumb(window.contentItem());
        outputThumb.setCoordinator(&coord);
        outputThumb.setRefreshIntervalMs(5000);
        outputThumb.setSize(QSizeF(120, 80));
        outputThumb.setScreenName(QStringLiteral("DP-1"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{2});
        for (const auto& ses : server.sessions) {
            server.sendConstraints(ses.get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        }
        QVERIFY(server.pump());
        for (const auto& fr : server.frames) {
            server.fillFrameAndReady(fr.get(), [](int32_t, int32_t) {
                return 0xFF55AA77u;
            });
        }
        QVERIFY(server.pump());
        QVERIFY(toplevelThumb.hasFrame());
        QVERIFY(outputThumb.hasFrame());

        QSignalSpy shuttingDownSpy(&coord, &LiveCaptureCoordinator::shuttingDown);
        coord.shutdown();
        QVERIFY(server.pump());
        QCOMPARE(shuttingDownSpy.count(), 1);
        QVERIFY(!coord.isInitialized());
        QVERIFY(!toplevelThumb.hasActiveSession());
        QVERIFY(!outputThumb.hasActiveSession());
        QVERIFY(!toplevelThumb.hasFrame());
        QVERIFY(!outputThumb.hasFrame());
        QCOMPARE(toplevelThumb.status(), WindowThumbnail::Unavailable);
        QCOMPARE(outputThumb.status(), WindowThumbnail::Unavailable);

        // Re-initialization binds cleanly and re-opens the output session.
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(coord.isInitialized());
        QVERIFY(outputThumb.hasActiveSession());
    }

    void paintCursorsRestartsSessionWithPaintCursorsOption()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        QVERIFY(server.sendToplevel("view-cur", "Cursor", "org.example.cur") != nullptr);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(120, 80));
        thumb.setWindowId(QStringLiteral("view-cur"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        QCOMPARE(server.sessions[0]->options, 0u);

        thumb.setPaintCursors(true);
        QVERIFY(server.pump());
        QCOMPARE(server.sessions.size(), std::size_t{2});
        QCOMPARE(server.sessions[1]->options,
                 static_cast<uint32_t>(EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS));
    }

    void sessionStoppedAndToplevelCloseFallBackToUnavailable()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        wl_resource* h1 = server.sendToplevel("view-a", "A", "org.example.a");
        wl_resource* h2 = server.sendToplevel("view-b", "B", "org.example.b");
        QVERIFY(h1 && h2);
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(160, 100));
        thumb.setWindowId(QStringLiteral("view-a"));
        QVERIFY(server.pump());

        server.sendConstraints(server.sessions[0].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        server.fillFrameAndReady(server.frames[0].get(), [](int32_t, int32_t) {
            return 0xFF336699u;
        });
        QVERIFY(server.pump());
        QVERIFY(thumb.hasFrame());

        // Compositor stops the session -> clean fallback to Unavailable.
        server.stopSession(server.sessions[0].get());
        QVERIFY(server.pump());
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasActiveSession());

        // Switch to view-b, capture a frame, then close the toplevel.
        thumb.setWindowId(QStringLiteral("view-b"));
        QVERIFY(server.pump());
        QCOMPARE(server.sessions.size(), std::size_t{2});
        server.sendConstraints(server.sessions[1].get(), 4, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        server.fillFrameAndReady(server.frames.back().get(), [](int32_t, int32_t) {
            return 0xFF996633u;
        });
        QVERIFY(server.pump());
        QVERIFY(thumb.hasFrame());

        server.closeToplevel(h2);
        QVERIFY(server.pump());
        QVERIFY(!thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Unavailable);
        QVERIFY(!thumb.hasActiveSession());
    }

    void endToEndOutputCaptureByScreenName()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());

        QQuickWindow window;
        window.resize(320, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        WindowThumbnail thumb(window.contentItem());
        thumb.setCoordinator(&coord);
        thumb.setRefreshIntervalMs(5000);
        thumb.setSize(QSizeF(160, 90));
        thumb.setScreenName(QStringLiteral("DP-1"));
        QVERIFY(server.pump());

        QCOMPARE(server.sessions.size(), std::size_t{1});
        QVERIFY(server.sources[0]->isOutput);
        server.sendConstraints(server.sessions[0].get(), 6, 4, {WL_SHM_FORMAT_ARGB8888});
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{1});

        constexpr uint32_t kBlue = 0xFF1144CCu;
        server.fillFrameAndReady(server.frames[0].get(), [](int32_t, int32_t) {
            return kBlue;
        });
        QVERIFY(server.pump());

        QVERIFY(thumb.hasFrame());
        QCOMPARE(thumb.status(), WindowThumbnail::Ready);
        QCOMPARE(thumb.sourceSize(), QSize(6, 4));
        QCOMPARE(thumb.latestFrame().pixel(0, 0), kBlue);
    }

    void qmlWindowMapCardAndMiniatureReceiveLiveFramesAndFallBack()
    {
        FakeCaptureCompositor server;
        server.advertiseAllGlobals();

        LiveCaptureCoordinator coord(server.clientDisplay);
        coord.ensureInitialized();
        QVERIFY(server.pump());
        wl_resource* h1 = server.sendToplevel("view-99", "Document", "org.example.writer");
        QVERIFY(h1 != nullptr);
        QVERIFY(server.pump());

        CoordinatorOverrideGuard guard(&coord);

        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(QByteArrayLiteral(R"(
            import QtQuick
            import Phosphor.Widgets

            Item {
                width: 320
                height: 220

                WindowMapCard {
                    id: card
                    objectName: "test-card"
                    width: 180
                    height: 120
                    windowInfo: ({
                        windowId: "org.example.writer|view-99",
                        appId: "org.example.writer",
                        iconName: "document-edit",
                        title: "Draft.md",
                        occupied: true
                    })
                }

                PlacementMiniature {
                    id: mini
                    objectName: "test-mini"
                    y: 130
                    width: 160
                    height: 80
                    livePreviews: true
                    model: QtObject {
                        property int mode: 1
                        property real aspect: 2.0
                        property var cells: [{
                            id: "org.example.writer|view-99",
                            windowId: "org.example.writer|view-99",
                            appId: "org.example.writer",
                            iconName: "document-edit",
                            title: "Draft.md",
                            x: 0,
                            y: 0,
                            w: 1,
                            h: 1,
                            t: 0.5,
                            occupied: true,
                            focused: true,
                            urgent: false
                        }]
                        property var lens: ({})
                        property int overflowLeft: 0
                        property int overflowRight: 0
                        property int stripExtentPx: 0
                        signal changed()
                    }
                }
            }
        )"),
                          QUrl(QStringLiteral("qrc:/test_windowthumbnail.qml")));

        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        QQuickWindow window;
        window.resize(320, 220);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY(rootObj != nullptr);
        auto* rootItem = qobject_cast<QQuickItem*>(rootObj.get());
        QVERIFY(rootItem != nullptr);
        rootItem->setParentItem(window.contentItem());

        QVERIFY(server.pump());
        // Both WindowMapCard and PlacementMiniature opened capture sessions.
        QCOMPARE(server.sessions.size(), std::size_t{2});

        auto* card = rootItem->findChild<QQuickItem*>(QStringLiteral("test-card"));
        QVERIFY(card != nullptr);
        QCOMPARE(card->property("appIcon").toString(), QStringLiteral("document-edit"));
        QVERIFY(!card->property("hasLiveFrame").toBool());

        // Deliver a frame to every open session.
        for (const auto& ses : server.sessions) {
            server.sendConstraints(ses.get(), 8, 6, {WL_SHM_FORMAT_ARGB8888});
        }
        QVERIFY(server.pump());
        QCOMPARE(server.frames.size(), std::size_t{2});
        for (const auto& fr : server.frames) {
            server.fillFrameAndReady(fr.get(), [](int32_t, int32_t) {
                return 0xFF4488EEu;
            });
        }
        QVERIFY(server.pump());

        QVERIFY(card->property("hasLiveFrame").toBool());
        auto* miniThumb = findVisualChild<WindowThumbnail>(rootItem, QStringLiteral("miniature-cell-thumbnail"));
        QVERIFY(miniThumb != nullptr);
        QVERIFY(miniThumb->hasFrame());

        // Closing the toplevel cleanly drops live frames back to schematic fallback.
        server.closeToplevel(h1);
        QVERIFY(server.pump());
        QVERIFY(!card->property("hasLiveFrame").toBool());
        QVERIFY(!miniThumb->hasFrame());

        // Destroy QML tree before stack-allocated coordinator/server tear down.
        rootObj.reset();
        QVERIFY(server.pump());
    }
};

QTEST_MAIN(TestWindowThumbnail)
#include "test_windowthumbnail.moc"
