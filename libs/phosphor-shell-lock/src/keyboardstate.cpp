// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "keyboardstate.h"

#include <xkbcommon/xkbcommon.h>

#include <cstddef>

namespace PhosphorShellLock {

void KeyboardState::ContextDeleter::operator()(xkb_context* context) const noexcept
{
    xkb_context_unref(context);
}

void KeyboardState::KeymapDeleter::operator()(xkb_keymap* keymap) const noexcept
{
    xkb_keymap_unref(keymap);
}

void KeyboardState::StateDeleter::operator()(xkb_state* state) const noexcept
{
    xkb_state_unref(state);
}

KeyboardState::KeyboardState()
    // No include paths or environment: a keymap from the compositor is
    // complete, nothing is looked up.
    : m_context(xkb_context_new(xkb_context_flags(XKB_CONTEXT_NO_DEFAULT_INCLUDES | XKB_CONTEXT_NO_ENVIRONMENT_NAMES)))
{
}

KeyboardState::~KeyboardState() = default;

void KeyboardState::clearState() noexcept
{
    m_state.reset();
    m_keymap.reset();
    m_layoutNames.clear();
    m_capsModIndex = kInvalidIndex;
    m_activeLayout = kInvalidIndex;
    m_capsLock = false;
}

void KeyboardState::refreshHotState() noexcept
{
    if (!m_state) {
        m_activeLayout = kInvalidIndex;
        m_capsLock = false;
        return;
    }

    const xkb_layout_index_t layout = xkb_state_serialize_layout(m_state.get(), XKB_STATE_LAYOUT_EFFECTIVE);
    m_activeLayout = (layout != XKB_LAYOUT_INVALID && layout < m_layoutNames.size()) ? layout : kInvalidIndex;
    m_capsLock = (m_capsModIndex != kInvalidIndex)
        && (xkb_state_mod_index_is_active(m_state.get(), m_capsModIndex, XKB_STATE_MODS_LOCKED) > 0);
}

bool KeyboardState::setKeymap(std::string_view text)
{
    clearState();
    if (!m_context || text.empty()) {
        return false;
    }
    m_keymap.reset(xkb_keymap_new_from_buffer(m_context.get(), text.data(), text.size(), XKB_KEYMAP_FORMAT_TEXT_V1,
                                              XKB_KEYMAP_COMPILE_NO_FLAGS));
    if (!m_keymap) {
        return false;
    }
    m_state.reset(xkb_state_new(m_keymap.get()));
    if (!m_state) {
        clearState();
        return false;
    }

    const xkb_mod_index_t capsIdx = xkb_keymap_mod_get_index(m_keymap.get(), XKB_MOD_NAME_CAPS);
    m_capsModIndex = (capsIdx != XKB_MOD_INVALID) ? capsIdx : kInvalidIndex;

    const xkb_layout_index_t numLayouts = xkb_keymap_num_layouts(m_keymap.get());
    m_layoutNames.reserve(numLayouts);
    for (xkb_layout_index_t i = 0; i < numLayouts; ++i) {
        const char* name = xkb_keymap_layout_get_name(m_keymap.get(), i);
        m_layoutNames.push_back(name ? QString::fromUtf8(name) : QString{});
    }

    refreshHotState();
    return true;
}

bool KeyboardState::setKeymap(const QByteArray& text)
{
    return setKeymap(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
}

void KeyboardState::updateModifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) noexcept
{
    if (!m_state) {
        return;
    }
    xkb_state_update_mask(m_state.get(), depressed, latched, locked, 0, 0, group);
    refreshHotState();
}

const QString& KeyboardState::layoutName() const noexcept
{
    if (m_activeLayout < m_layoutNames.size()) {
        return m_layoutNames[m_activeLayout];
    }
    static const QString kEmpty;
    return kEmpty;
}

} // namespace PhosphorShellLock
