// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QFileInfo>
#include <QStringView>

#include <array>
#include <cstdint>

namespace PhosphorShellPicker::PickerCore {

// Extracts four representative ARGB32 colors from an ARGB32 image buffer using
// a fixed stack-allocated 8x8x8 RGB histogram with zero heap allocations.
[[nodiscard]] std::array<uint32_t, 4> quantizeArgb32(const uint8_t* data, int width, int height,
                                                     int bytesPerLine) noexcept;

// Checks whether fileName has a supported wallpaper image extension without
// constructing a QFileInfo or allocating on the heap.
[[nodiscard]] bool isImageFileName(QStringView fileName) noexcept;

// Checks whether name matches ^[a-z][a-z0-9_]{0,63}$ without a regex engine.
[[nodiscard]] bool isValidPaletteTokenName(QStringView name) noexcept;

// Strips a leading 12-lowercase-hex-digit hash prefix ("<12hex>-") if present.
[[nodiscard]] QStringView stripContentHashPrefix(QStringView baseName) noexcept;

// The files in the order of their names, as a person expects it. The lists show
// no suffix, so it counts only for two files with one name.
[[nodiscard]] QFileInfoList byName(QFileInfoList files);

} // namespace PhosphorShellPicker::PickerCore
