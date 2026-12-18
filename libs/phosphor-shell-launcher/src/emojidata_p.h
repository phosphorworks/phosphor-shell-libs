// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace PhosphorShellLauncher::Detail {

struct RawEmojiEntry
{
    uint32_t glyphOffset = 0;
    uint32_t nameOffset = 0;
    uint32_t shortcodeOffset = 0;
    uint32_t keywordsOffset = 0;
    uint8_t glyphLength = 0;
    uint8_t nameLength = 0;
    uint8_t shortcodeLength = 0;
    uint8_t category = 0;
    uint16_t keywordsLength = 0;
    uint8_t toneMode = 0;
};

extern const char kEmojiStringPool[];
extern const std::size_t kEmojiStringPoolSize;
extern const RawEmojiEntry kEmojiEntries[];
extern const std::size_t kEmojiEntryCount;

[[nodiscard]] inline std::string_view emojiPoolSlice(uint32_t offset, std::size_t length) noexcept
{
    return std::string_view(kEmojiStringPool + offset, length);
}

} // namespace PhosphorShellLauncher::Detail
