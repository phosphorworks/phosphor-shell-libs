// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The lock screen's layout and Caps Lock readout. KeyboardState is checked
// against real keymaps from xkbcommon; LockKeyboard against a seat served
// by a libwayland server display in this process, connected over a socket
// pair, so the keymap and modifiers events take the real wire path.

#include <PhosphorShellLock/LockKeyboard.h>

#include "keyboardstate.h"

#include <QSignalSpy>
#include <QTest>

#include <wayland-client.h>
#include <wayland-server.h>
#include <xkbcommon/xkbcommon.h>

#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <memory>
#include <string_view>

using PhosphorShellLock::KeyboardState;
using PhosphorShellLock::LockKeyboard;

// A two-layout keymap compiled from the system's xkb data, as text, the
// form a compositor sends. Empty when that data is missing.
struct TestKeymap
{
    QByteArray text;
    uint32_t capsMask = 0;
};

namespace {

TestKeymap compileKeymap(const char* layouts = "us,de", const char* variants = "", const char* options = "")
{
    TestKeymap result;
    xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
    const xkb_rule_names names{"evdev", "pc105", layouts, variants, options};
    xkb_keymap* keymap = context ? xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr;
    if (keymap) {
        char* text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
        result.text = QByteArray(text);
        free(text);
        result.capsMask = 1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_CAPS);
        xkb_keymap_unref(keymap);
    }
    xkb_context_unref(context);
    return result;
}

class FakeSeat
{
public:
    FakeSeat()
    {
        display = wl_display_create();
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0) {
            qFatal("socketpair failed");
        }
        client = wl_client_create(display, fds[0]);
        clientDisplay = wl_display_connect_to_fd(fds[1]);
        wl_global_create(display, &wl_seat_interface, 5, this, bind);
        registry = wl_display_get_registry(clientDisplay);
        wl_registry_add_listener(registry, &registryListener, this);
        pump();
    }

    ~FakeSeat()
    {
        if (seat) {
            wl_seat_release(seat);
        }
        wl_registry_destroy(registry);
        wl_display_disconnect(clientDisplay);
        // Frees the server side of the client, which wl_display_destroy() keeps.
        wl_display_destroy_clients(display);
        wl_display_destroy(display);
    }

    void pump()
    {
        for (int round = 0; round < 8; ++round) {
            wl_display_flush(clientDisplay);
            wl_event_loop_dispatch(wl_display_get_event_loop(display), 0);
            wl_display_flush_clients(display);
            while (wl_display_prepare_read(clientDisplay) != 0) {
                wl_display_dispatch_pending(clientDisplay);
            }
            pollfd fd{wl_display_get_fd(clientDisplay), POLLIN, 0};
            if (poll(&fd, 1, 0) > 0) {
                wl_display_read_events(clientDisplay);
            } else {
                wl_display_cancel_read(clientDisplay);
            }
            wl_display_dispatch_pending(clientDisplay);
        }
    }

    void sendKeymap(const QByteArray& text)
    {
        // The keymap travels as a file descriptor, NUL included.
        const int fd = memfd_create("keymap", MFD_CLOEXEC);
        const auto size = size_t(text.size()) + 1;
        if (fd < 0 || write(fd, text.constData(), size) != ssize_t(size)) {
            qFatal("cannot write the keymap");
        }
        wl_keyboard_send_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, uint32_t(size));
        close(fd);
    }

    void sendNoKeymap()
    {
        const int fd = memfd_create("empty-keymap", MFD_CLOEXEC);
        if (fd < 0) {
            qFatal("cannot create empty keymap fd");
        }
        wl_keyboard_send_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, fd, 0);
        close(fd);
    }

    void sendModifiers(uint32_t locked, uint32_t group)
    {
        wl_keyboard_send_modifiers(keyboard, ++serial, 0, 0, locked, group);
    }

    wl_display* display = nullptr;
    wl_client* client = nullptr;
    wl_display* clientDisplay = nullptr;
    wl_registry* registry = nullptr;
    wl_seat* seat = nullptr;
    wl_resource* keyboard = nullptr;
    int keyboardsReleased = 0;
    uint32_t serial = 0;

private:
    static void global(void* data, wl_registry* registry, uint32_t name, const char* interface, uint32_t)
    {
        auto* self = static_cast<FakeSeat*>(data);
        if (std::strcmp(interface, wl_seat_interface.name) == 0) {
            self->seat = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, 5));
        }
    }

    static void globalRemove(void*, wl_registry*, uint32_t)
    {
    }

    static constexpr wl_registry_listener registryListener = {
        .global = global,
        .global_remove = globalRemove,
    };

    static void bind(wl_client* client, void* data, uint32_t version, uint32_t id)
    {
        auto* resource = wl_resource_create(client, &wl_seat_interface, int(version), id);
        wl_resource_set_implementation(resource, &seatImpl, data, nullptr);
    }

    static void getKeyboard(wl_client* client, wl_resource* seatResource, uint32_t id)
    {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(seatResource));
        self->keyboard = wl_resource_create(client, &wl_keyboard_interface, wl_resource_get_version(seatResource), id);
        wl_resource_set_implementation(self->keyboard, &keyboardImpl, self, keyboardDestroyed);
    }

    static void keyboardDestroyed(wl_resource* resource)
    {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(resource));
        ++self->keyboardsReleased;
        self->keyboard = nullptr;
    }

    static void getOther(wl_client*, wl_resource*, uint32_t)
    {
    }

    static void release(wl_client*, wl_resource* resource)
    {
        wl_resource_destroy(resource);
    }

    static constexpr struct wl_seat_interface seatImpl = {
        .get_pointer = getOther,
        .get_keyboard = getKeyboard,
        .get_touch = getOther,
        .release = release,
    };
    static constexpr struct wl_keyboard_interface keyboardImpl = {
        .release = release,
    };
};

} // namespace

class TestLockKeyboard : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        m_keymap = compileKeymap();
        if (m_keymap.text.isEmpty()) {
            QSKIP("no xkb data to compile a keymap from");
        }
    }

    void stateNamesTheEffectiveLayout()
    {
        KeyboardState state;
        QVERIFY(state.layoutName().isEmpty());
        QVERIFY(!state.capsLock());
        QVERIFY(state.setKeymap(m_keymap.text));
        QCOMPARE(state.layoutName(), QStringLiteral("English (US)"));
        state.updateModifiers(0, 0, 0, 1);
        QCOMPARE(state.layoutName(), QStringLiteral("German"));
    }

    void stateGivesTheShortCodeAndTheCount()
    {
        KeyboardState state;
        QVERIFY(state.layoutCode().isEmpty());
        QCOMPARE(state.layoutCount(), 0);
        QVERIFY(state.setKeymap(m_keymap.text));
        QCOMPARE(state.layoutCount(), 2);
        QCOMPARE(state.layoutCode(), QStringLiteral("US"));
        state.updateModifiers(0, 0, 0, 1);
        QCOMPARE(state.layoutCode(), QStringLiteral("DE"));

        // A variant and an option with an underscore are no layouts.
        const TestKeymap variants = compileKeymap("us,ch", "dvorak,fr", "grp:alt_shift_toggle,compose:ralt");
        QVERIFY(state.setKeymap(variants.text));
        QCOMPARE(state.layoutCode(), QStringLiteral("US"));
        state.updateModifiers(0, 0, 0, 1);
        QCOMPARE(state.layoutCode(), QStringLiteral("CH"));

        // Two variants of one layout have only their names to tell them apart.
        const TestKeymap twice = compileKeymap("us,us,de", ",dvorak,");
        QVERIFY(state.setKeymap(twice.text));
        QCOMPARE(state.layoutCount(), 3);
        QVERIFY(state.layoutCode().isEmpty());
        state.updateModifiers(0, 0, 0, 1);
        QVERIFY(state.layoutCode().isEmpty());
        QCOMPARE(state.layoutName(), QStringLiteral("English (Dvorak)"));
        state.updateModifiers(0, 0, 0, 2);
        QCOMPARE(state.layoutCode(), QStringLiteral("DE"));

        const TestKeymap one = compileKeymap("us");
        QVERIFY(state.setKeymap(one.text));
        QCOMPARE(state.layoutCount(), 1);
        QCOMPARE(state.layoutCode(), QStringLiteral("US"));

        // A keymap of another writer, and one that names no layout.
        QByteArray other = m_keymap.text;
        other.replace("pc_us_de_2_inet(evdev)", "pc+us+de:2+inet(evdev)");
        QVERIFY(state.setKeymap(other));
        state.updateModifiers(0, 0, 0, 1);
        QCOMPARE(state.layoutCode(), QStringLiteral("DE"));
        // A file name with an underscore looks like two layouts. No code is
        // better than a wrong one.
        for (const char* section :
             {"pc_nec_vndr/jp_us_2_inet(evdev)", "pc_sun_vndr/us_sun_vndr/de_2_inet(evdev)",
              "pc_sun_vndr/us(sun_type6)_inet(evdev)", "pc_sun_vndr/us(sun_type6)_cn_2_inet(evdev)",
              "nec_vndr/jp(pc98)_us_2_inet(evdev)", "pc_my_layout(v)_inet(evdev)", "pc_us_my_layout_2_inet(evdev)",
              "pc_us_de_0_inet(evdev)", "pc_us_2_de_2_inet(evdev)", "pc_us_custom_2_de_2_inet(evdev)",
              "pc_us_de_3_inet(evdev)", "pc_us(_de_2", "pc_us)_de_2_inet(evdev)", "pc_us_de_2"}) {
            QByteArray unclear = m_keymap.text;
            unclear.replace("pc_us_de_2_inet(evdev)", section);
            QVERIFY(state.setKeymap(unclear));
            for (const uint32_t group : {0u, 1u}) {
                state.updateModifiers(0, 0, 0, group);
                QVERIFY2(state.layoutCode().isEmpty(), section);
            }
        }
        // A number on the first part leaves layout 1 with no code.
        QByteArray second = m_keymap.text;
        second.replace("pc_us_de_2_inet(evdev)", "pc_us_2_inet(evdev)");
        QVERIFY(state.setKeymap(second));
        QVERIFY(state.layoutCode().isEmpty());
        state.updateModifiers(0, 0, 0, 1);
        QCOMPARE(state.layoutCode(), QStringLiteral("US"));

        other.replace("pc+us+de:2+inet(evdev)", "custom");
        QVERIFY(state.setKeymap(other));
        QVERIFY(state.layoutCode().isEmpty());
        QCOMPARE(state.layoutName(), QStringLiteral("English (US)"));
    }

    void stateReadsCapsLockFromTheLockedMask()
    {
        KeyboardState state;
        QVERIFY(state.setKeymap(m_keymap.text));
        state.updateModifiers(0, 0, m_keymap.capsMask, 0);
        QVERIFY(state.capsLock());
        // Held, not locked: Shift-like, not the Caps Lock warning.
        state.updateModifiers(m_keymap.capsMask, 0, 0, 0);
        QVERIFY(!state.capsLock());
    }

    void aBrokenKeymapClearsTheState()
    {
        KeyboardState state;
        QVERIFY(state.setKeymap(m_keymap.text));
        QVERIFY(!state.setKeymap(QByteArrayLiteral("xkb_keymap { not a keymap")));
        QVERIFY(state.layoutName().isEmpty());
        QVERIFY(!state.capsLock());
    }

    void acceptsStringViewKeymapAndCachesLayoutStrings()
    {
        KeyboardState state;
        // Trailing non-NUL garbage proves xkb_keymap_new_from_buffer honors the view length.
        const QByteArray padded = m_keymap.text + QByteArrayLiteral("TRAILING_INVALID");
        const std::string_view view(padded.constData(), static_cast<std::size_t>(m_keymap.text.size()));
        QVERIFY(state.setKeymap(view));
        const QString* firstAddr = &state.layoutName();
        QCOMPARE(*firstAddr, QStringLiteral("English (US)"));

        // Repeated modifier reads return references to the cached layout table.
        state.updateModifiers(0, 0, m_keymap.capsMask, 0);
        QCOMPARE(&state.layoutName(), firstAddr);
        QVERIFY(state.capsLock());

        state.updateModifiers(0, 0, 0, 1);
        const QString* secondAddr = &state.layoutName();
        QCOMPARE(*secondAddr, QStringLiteral("German"));
        QVERIFY(secondAddr != firstAddr);

        // Empty string_view clears state.
        QVERIFY(!state.setKeymap(std::string_view{}));
        QVERIFY(state.layoutName().isEmpty());
        QVERIFY(!state.capsLock());
    }

    void withoutASeatItIsInert()
    {
        LockKeyboard keyboard(static_cast<wl_seat*>(nullptr));
        QVERIFY(keyboard.layoutName().isEmpty());
        QVERIFY(!keyboard.capsLock());
    }

    /// The real path: the seat's keymap and modifiers events, in the order
    /// a compositor sends them when the lock surface takes focus with Caps
    /// Lock already on and the second layout active.
    void followsTheSeatsKeymapAndModifiers()
    {
        FakeSeat seat;
        QVERIFY(seat.seat);
        {
            LockKeyboard keyboard(seat.seat);
            QSignalSpy layout(&keyboard, &LockKeyboard::layoutChanged);
            QSignalSpy caps(&keyboard, &LockKeyboard::capsLockChanged);
            seat.pump();
            QVERIFY(seat.keyboard);

            seat.sendKeymap(m_keymap.text);
            seat.pump();
            QCOMPARE(keyboard.layoutName(), QStringLiteral("English (US)"));
            QCOMPARE(keyboard.layoutCode(), QStringLiteral("US"));
            QCOMPARE(keyboard.layoutCount(), 2);
            QCOMPARE(layout.count(), 1);

            seat.sendModifiers(m_keymap.capsMask, 1);
            seat.pump();
            QCOMPARE(keyboard.layoutName(), QStringLiteral("German"));
            QVERIFY(keyboard.capsLock());
            QCOMPARE(layout.count(), 2);
            QCOMPARE(caps.count(), 1);

            // The same state again announces nothing.
            seat.sendModifiers(m_keymap.capsMask, 1);
            seat.pump();
            QCOMPARE(layout.count(), 2);
            QCOMPARE(caps.count(), 1);

            seat.sendModifiers(0, 1);
            seat.pump();
            QVERIFY(!keyboard.capsLock());
            QCOMPARE(caps.count(), 2);
        }
        // The keyboard is released with the object.
        seat.pump();
        QCOMPARE(seat.keyboardsReleased, 1);
    }

    void publishesConsistentSnapshotAndClearsOnNoKeymap()
    {
        FakeSeat seat;
        QVERIFY(seat.seat);

        LockKeyboard keyboard(seat.seat);
        seat.pump();
        QVERIFY(seat.keyboard);

        seat.sendKeymap(m_keymap.text);
        seat.pump();
        QCOMPARE(keyboard.layoutName(), QStringLiteral("English (US)"));
        QVERIFY(!keyboard.capsLock());

        // When layout and Caps Lock change together, layoutChanged observers
        // already see the updated capsLock value.
        bool sawCapsInsideLayoutSlot = false;
        QObject::connect(&keyboard, &LockKeyboard::layoutChanged, &keyboard, [&]() {
            if (keyboard.layoutName() == QStringLiteral("German")) {
                sawCapsInsideLayoutSlot = keyboard.capsLock();
            }
        });
        seat.sendModifiers(m_keymap.capsMask, 1);
        seat.pump();
        QVERIFY(sawCapsInsideLayoutSlot);

        // Sending WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP clears both layout and Caps Lock.
        QSignalSpy layoutSpy(&keyboard, &LockKeyboard::layoutChanged);
        QSignalSpy capsSpy(&keyboard, &LockKeyboard::capsLockChanged);
        seat.sendNoKeymap();
        seat.pump();
        QVERIFY(keyboard.layoutName().isEmpty());
        QVERIFY(!keyboard.capsLock());
        QCOMPARE(layoutSpy.count(), 1);
        QCOMPARE(capsSpy.count(), 1);
    }

    void survivesDestructionDuringSimultaneousSignalEmission()
    {
        FakeSeat seat;
        QVERIFY(seat.seat);

        auto keyboard = std::make_unique<LockKeyboard>(seat.seat);
        seat.pump();
        QVERIFY(seat.keyboard);

        seat.sendKeymap(m_keymap.text);
        seat.pump();

        int capsEmissions = 0;
        QObject::connect(keyboard.get(), &LockKeyboard::capsLockChanged, this, [&capsEmissions]() {
            ++capsEmissions;
        });
        QObject::connect(keyboard.get(), &LockKeyboard::layoutChanged, this, [&keyboard]() {
            keyboard.reset();
        });

        seat.sendModifiers(m_keymap.capsMask, 1);
        seat.pump();
        QVERIFY(!keyboard);
        QCOMPARE(capsEmissions, 0);
        QCOMPARE(seat.keyboardsReleased, 1);
    }

private:
    TestKeymap m_keymap;
};
QTEST_GUILESS_MAIN(TestLockKeyboard)
#include "test_lockkeyboard.moc"
