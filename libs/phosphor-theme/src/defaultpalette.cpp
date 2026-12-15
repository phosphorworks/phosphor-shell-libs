// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Canonical Phosphor default palette, dark variant.
//
// Source: https://phosphor-works.org/palette/ (CC-BY-SA 4.0).
// Material 3 + ANSI 16 + brand-gradient extensions on deep navy.
//
// This must compile without runtime dependencies, it's the bootstrap
// the shell falls back to when no palette JSON is on disk.

#include "defaultpalette.h"

#include <PhosphorTheme/IThemeService.h>

#include <QColor>
#include <QLatin1StringView>

#include <array>
#include <cstdint>

namespace PhosphorTheme::detail {

namespace {

struct DefaultTokenEntry
{
    QLatin1StringView name;
    uint32_t argb;
};

// The 50 Material 3 roles, 7 status colors, and 4 brand stops as packed ARGB32
// constants so defaultDarkPalette() never hex-parses strings at runtime.
constexpr std::array<DefaultTokenEntry, 61> kDefaultDarkTokens{{
    // Surfaces, from the back forward: void, abyss, navy, then the lifted steps.
    {QLatin1StringView(TokenNames::Background), 0xFF050916u},
    {QLatin1StringView(TokenNames::OnBackground), 0xFFE6EDFFu},
    {QLatin1StringView(TokenNames::Surface), 0xFF0B1730u},
    {QLatin1StringView(TokenNames::SurfaceDim), 0xFF050916u},
    {QLatin1StringView(TokenNames::SurfaceBright), 0xFF1E293Bu},
    {QLatin1StringView(TokenNames::SurfaceContainerLowest), 0xFF03060Fu},
    {QLatin1StringView(TokenNames::SurfaceContainerLow), 0xFF050916u},
    {QLatin1StringView(TokenNames::SurfaceContainer), 0xFF070F22u},
    {QLatin1StringView(TokenNames::SurfaceContainerHigh), 0xFF101A36u},
    {QLatin1StringView(TokenNames::SurfaceContainerHighest), 0xFF18244Au},
    {QLatin1StringView(TokenNames::SurfaceVariant), 0xFF1E293Bu},
    {QLatin1StringView(TokenNames::OnSurface), 0xFFE6EDFFu},
    {QLatin1StringView(TokenNames::OnSurfaceVariant), 0xFF94A3B8u},
    {QLatin1StringView(TokenNames::SurfaceTint), 0xFF3B82F6u},
    {QLatin1StringView(TokenNames::InverseSurface), 0xFFE6EDFFu},
    {QLatin1StringView(TokenNames::InverseOnSurface), 0xFF0B1730u},

    // Primary (blue-500).
    {QLatin1StringView(TokenNames::Primary), 0xFF3B82F6u},
    {QLatin1StringView(TokenNames::OnPrimary), 0xFFF0F9FFu},
    {QLatin1StringView(TokenNames::PrimaryContainer), 0xFF1E3A8Au},
    {QLatin1StringView(TokenNames::OnPrimaryContainer), 0xFFDBEAFEu},
    {QLatin1StringView(TokenNames::InversePrimary), 0xFF60A5FAu},

    // Secondary (purple-500).
    {QLatin1StringView(TokenNames::Secondary), 0xFFA855F7u},
    {QLatin1StringView(TokenNames::OnSecondary), 0xFFFAF5FFu},
    {QLatin1StringView(TokenNames::SecondaryContainer), 0xFF581C87u},
    {QLatin1StringView(TokenNames::OnSecondaryContainer), 0xFFF3E8FFu},

    // Tertiary (cyan-400).
    {QLatin1StringView(TokenNames::Tertiary), 0xFF22D3EEu},
    {QLatin1StringView(TokenNames::OnTertiary), 0xFFECFEFFu},
    {QLatin1StringView(TokenNames::TertiaryContainer), 0xFF164E63u},
    {QLatin1StringView(TokenNames::OnTertiaryContainer), 0xFFCFFAFEu},

    // Fixed accents (matugen 4.2 scheme-fidelity values).
    {QLatin1StringView(TokenNames::PrimaryFixed), 0xFFD8E2FFu},
    {QLatin1StringView(TokenNames::PrimaryFixedDim), 0xFFADC6FFu},
    {QLatin1StringView(TokenNames::OnPrimaryFixed), 0xFF001A42u},
    {QLatin1StringView(TokenNames::OnPrimaryFixedVariant), 0xFF004395u},
    {QLatin1StringView(TokenNames::SecondaryFixed), 0xFFF0DBFFu},
    {QLatin1StringView(TokenNames::SecondaryFixedDim), 0xFFDDB7FFu},
    {QLatin1StringView(TokenNames::OnSecondaryFixed), 0xFF2C0051u},
    {QLatin1StringView(TokenNames::OnSecondaryFixedVariant), 0xFF6900B3u},
    {QLatin1StringView(TokenNames::TertiaryFixed), 0xFFA2EEFFu},
    {QLatin1StringView(TokenNames::TertiaryFixedDim), 0xFF2FD9F4u},
    {QLatin1StringView(TokenNames::OnTertiaryFixed), 0xFF001F25u},
    {QLatin1StringView(TokenNames::OnTertiaryFixedVariant), 0xFF004E5Au},

    // Error (rose-500).
    {QLatin1StringView(TokenNames::Error), 0xFFF43F5Eu},
    {QLatin1StringView(TokenNames::OnError), 0xFFFFF1F2u},
    {QLatin1StringView(TokenNames::ErrorContainer), 0xFF881337u},
    {QLatin1StringView(TokenNames::OnErrorContainer), 0xFFFFE4E6u},

    // Outline, shadow, and scrim.
    {QLatin1StringView(TokenNames::Outline), 0xFF3B82F6u},
    {QLatin1StringView(TokenNames::OutlineVariant), 0xFF1E3A8Au},
    {QLatin1StringView(TokenNames::Shadow), 0xFF000000u},
    {QLatin1StringView(TokenNames::Scrim), 0xFF000000u},

    // The seed of the scheme, the brand blue.
    {QLatin1StringView(TokenNames::SourceColor), 0xFF3B82F6u},

    // Status, ANSI 16 standard + bright variants.
    {QLatin1StringView(TokenNames::Success), 0xFF10B981u},
    {QLatin1StringView(TokenNames::SuccessBright), 0xFF34D399u},
    {QLatin1StringView(TokenNames::Warning), 0xFFFBBF24u},
    {QLatin1StringView(TokenNames::WarningBright), 0xFFFCD34Du},
    {QLatin1StringView(TokenNames::ErrorBright), 0xFFFB7185u},
    {QLatin1StringView(TokenNames::Info), 0xFF22D3EEu},
    {QLatin1StringView(TokenNames::InfoBright), 0xFF67E8F9u},

    // Brand-gradient stops: cyan -> blue -> purple -> rose.
    {QLatin1StringView(TokenNames::BrandStop0), 0xFF22D3EEu},
    {QLatin1StringView(TokenNames::BrandStop1), 0xFF3B82F6u},
    {QLatin1StringView(TokenNames::BrandStop2), 0xFFA855F7u},
    {QLatin1StringView(TokenNames::BrandStop3), 0xFFF43F5Eu},
}};

} // namespace

QVariantMap defaultDarkPalette()
{
    static const QVariantMap kCached = [] {
        QVariantMap p;
        for (const DefaultTokenEntry& entry : kDefaultDarkTokens) {
            p.insert(QString(entry.name), QColor::fromRgba(entry.argb));
        }
        return p;
    }();
    return kCached;
}

} // namespace PhosphorTheme::detail
