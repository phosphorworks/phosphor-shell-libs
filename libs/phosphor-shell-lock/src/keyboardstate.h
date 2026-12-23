// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

struct xkb_context;
struct xkb_keymap;
struct xkb_state;

namespace PhosphorShellLock {

// What LockKeyboard reads from a wl_keyboard, without the wire: the keymap
// text from the keymap event and the four masks of the modifiers event,
// answered through xkbcommon. setKeymap() caches layout strings and the
// Caps Lock modifier index so modifier updates allocate nothing.
class KeyboardState
{
public:
    KeyboardState();
    ~KeyboardState();

    KeyboardState(const KeyboardState&) = delete;
    KeyboardState& operator=(const KeyboardState&) = delete;
    KeyboardState(KeyboardState&&) = delete;
    KeyboardState& operator=(KeyboardState&&) = delete;

    // An xkb text keymap (XKB_KEYMAP_FORMAT_TEXT_V1). A keymap that does not
    // compile clears the state, and returns false.
    bool setKeymap(std::string_view text);
    bool setKeymap(const QByteArray& text);

    void updateModifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) noexcept;

    // The effective layout's name, empty without a keymap.
    [[nodiscard]] const QString& layoutName() const noexcept;
    // The short code of the effective layout, such as "US" or "DE". Empty when
    // the keymap does not tell it.
    [[nodiscard]] const QString& layoutCode() const noexcept;
    [[nodiscard]] int layoutCount() const noexcept;
    // Caps Lock locked, as the Caps Lock key toggles it.
    [[nodiscard]] bool capsLock() const noexcept
    {
        return m_capsLock;
    }

private:
    static constexpr uint32_t kInvalidIndex = ~uint32_t{0};

    struct ContextDeleter
    {
        void operator()(xkb_context* context) const noexcept;
    };
    struct KeymapDeleter
    {
        void operator()(xkb_keymap* keymap) const noexcept;
    };
    struct StateDeleter
    {
        void operator()(xkb_state* state) const noexcept;
    };

    void clearState() noexcept;
    void refreshHotState() noexcept;

    // Hot per-event fields kept contiguous ahead of cold metadata.
    uint32_t m_capsModIndex = kInvalidIndex;
    uint32_t m_activeLayout = kInvalidIndex;
    bool m_capsLock = false;

    // Cold xkb handles and pre-decoded layout names.
    std::unique_ptr<xkb_context, ContextDeleter> m_context;
    std::unique_ptr<xkb_keymap, KeymapDeleter> m_keymap;
    std::unique_ptr<xkb_state, StateDeleter> m_state;
    std::vector<QString> m_layoutNames;
    std::vector<QString> m_layoutCodes;
};

} // namespace PhosphorShellLock
