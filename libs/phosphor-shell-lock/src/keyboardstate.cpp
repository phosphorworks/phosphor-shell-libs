// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "keyboardstate.h"

#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <system_error>

namespace PhosphorShellLock {
namespace {

// The code of each layout, from the name of the symbols section. xkbcommon
// writes the layouts of the user into it: "pc_us(dvorak)_de_2_inet(evdev)" is
// "US" and "DE". A number after a part is the number of its layout, and the
// first part can have none. The layouts end at "inet(". xkbcommon writes a "+"
// and a ":" as an "_", so the file name "sun_vndr/us" has the same look as two
// parts. A name that is not clear gives empty codes, because a wrong code is
// worse than the name.
std::vector<QString> layoutCodes(std::string_view keymap, std::size_t count)
{
    const std::vector<QString> none(count);
    constexpr std::string_view kSection = "xkb_symbols \"";
    const std::size_t start = keymap.find(kSection);
    if (start == std::string_view::npos) {
        return none;
    }
    std::string_view name = keymap.substr(start + kSection.size());
    name = name.substr(0, name.find('"'));

    // A variant or an option is in parentheses and can contain an "_".
    std::vector<std::string_view> parts;
    int depth = 0;
    std::size_t from = 0;
    for (std::size_t i = 0; i <= name.size(); ++i) {
        const char c = i < name.size() ? name[i] : '_';
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (i == name.size() || (depth == 0 && (c == '_' || c == '+' || c == ':'))) {
            parts.push_back(name.substr(from, i - from));
            from = i + 1;
        }
    }
    if (parts.size() < 2 || parts.front() != "pc") {
        return none;
    }

    // The number of a layout, or 0 when the part is not a number.
    const auto layoutNumber = [&parts](std::size_t part) {
        std::size_t number = 0;
        if (part < parts.size()) {
            const std::string_view text = parts[part];
            const auto [last, error] = std::from_chars(text.data(), text.data() + text.size(), number);
            if (error != std::errc{} || last != text.data() + text.size()) {
                return std::size_t{0};
            }
        }
        return number;
    };
    std::vector<QString> codes(count);
    bool ended = false;
    std::size_t previous = 1;
    for (std::size_t part = 1; part < parts.size(); ++part) {
        if (parts[part].starts_with("inet(")) {
            ended = true;
            break;
        }
        const std::size_t number = layoutNumber(part + 1);
        if (number == 0 && part > 1) {
            return none;
        }
        // The numbers go up to the last layout. Another number belongs to a
        // file name, such as "us_2".
        if (number != 0 && (number <= previous || number > count)) {
            return none;
        }
        const std::size_t layout = number == 0 ? 1 : number;
        if (layout <= codes.size()) {
            const std::string_view code = parts[part].substr(0, parts[part].find('('));
            codes[layout - 1] = QString::fromUtf8(code.data(), static_cast<qsizetype>(code.size())).toUpper();
        }
        previous = layout;
        if (number != 0) {
            ++part;
        }
    }
    if (!ended) {
        return none;
    }

    // Two variants of one layout, such as US and US with Dvorak, have the same
    // code. Only their names tell them apart.
    const std::vector<QString> all = codes;
    for (QString& code : codes) {
        if (std::count(all.begin(), all.end(), code) > 1) {
            code.clear();
        }
    }
    return codes;
}

} // namespace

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
    m_layoutCodes.clear();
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
    m_layoutCodes = layoutCodes(text, numLayouts);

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

const QString& KeyboardState::layoutCode() const noexcept
{
    if (m_activeLayout < m_layoutCodes.size()) {
        return m_layoutCodes[m_activeLayout];
    }
    static const QString kEmpty;
    return kEmpty;
}

int KeyboardState::layoutCount() const noexcept
{
    return static_cast<int>(m_layoutNames.size());
}

} // namespace PhosphorShellLock
