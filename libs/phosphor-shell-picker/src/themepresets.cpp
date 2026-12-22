// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellPicker/ThemePresets.h>

#include "pickercore.h"

#include <PhosphorPaths/SuiteDirectories.h>

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteStore.h>
#include <PhosphorTheme/ShellPalette.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(lcPresets, "phosphorshellpicker.presets")

namespace PhosphorShellPicker {

namespace {

QVariantMap buildPalette(std::initializer_list<std::pair<const char*, const char*>> entries)
{
    QVariantMap map;
    for (const auto& [key, hex] : entries) {
        map.insert(QString::fromLatin1(key), QColor(QString::fromLatin1(hex)));
    }
    return map;
}

QVariantMap presetEntry(const QString& name, const QVariantMap& tokens, bool builtIn)
{
    return {
        {QStringLiteral("name"), name},
        {QStringLiteral("tokens"), tokens},
        {QStringLiteral("swatches"), ThemePresets::swatchesFor(tokens)},
        {QStringLiteral("builtIn"), builtIn},
    };
}

} // namespace

ThemePresets::ThemePresets(QObject* parent)
    : QObject(parent)
    , m_directory(defaultDirectory())
{
}

ThemePresets::~ThemePresets() = default;

QString ThemePresets::directory() const
{
    return m_directory;
}

void ThemePresets::setDirectory(const QString& directory)
{
    if (m_directory == directory) {
        return;
    }
    m_directory = directory;
    Q_EMIT directoryChanged();
}

QVariantList ThemePresets::presets() const
{
    return m_presets;
}

int ThemePresets::count() const
{
    return static_cast<int>(m_presets.size());
}

QString ThemePresets::defaultDirectory()
{
    return QDir(PhosphorPaths::appDataDir()).filePath(QStringLiteral("palettes"));
}

QVariantMap ThemePresets::darkPalette()
{
    return PhosphorTheme::PaletteStore::defaultPalette();
}

QVariantMap ThemePresets::lightPalette()
{
    using PhosphorTheme::TokenNames;
    // The light variant of the picker mock: the spectrum's light stops
    // (Spectrum.qml's own) on a pale blue ground, navy text. It sets each
    // Material 3 role, so no role of the palette that was active before
    // stays after the preset is applied.
    static const QVariantMap kLightPalette = buildPalette({
        {TokenNames::Background, "#F6F9FF"},
        {TokenNames::OnBackground, "#0B1730"},
        // Format 2: the desktop is surface_dim, the sidebar
        // surface_container_high, the window surface_container, the card
        // surface, the field surface_container_highest and the track
        // surface_variant. Each ground in front is lighter, and the error,
        // the success and the warning keep 4.5:1 on the window and the card.
        {TokenNames::Surface, "#FFFFFF"},
        {TokenNames::SurfaceDim, "#CBD5F0"},
        {TokenNames::SurfaceBright, "#FFFFFF"},
        {TokenNames::SurfaceContainerLowest, "#FFFFFF"},
        {TokenNames::SurfaceContainerLow, "#F7F9FF"},
        {TokenNames::SurfaceContainer, "#EEF3FF"},
        {TokenNames::SurfaceContainerHigh, "#DCE4F8"},
        {TokenNames::SurfaceContainerHighest, "#E8EEFF"},
        {TokenNames::SurfaceVariant, "#CBD5F0"},
        {TokenNames::OnSurface, "#0B1730"},
        {TokenNames::OnSurfaceVariant, "#475569"},
        {TokenNames::SurfaceTint, "#3B82F6"},
        {TokenNames::InverseSurface, "#0B1730"},
        {TokenNames::InverseOnSurface, "#EEF3FF"},
        {TokenNames::Primary, "#3B82F6"},
        {TokenNames::OnPrimary, "#FFFFFF"},
        {TokenNames::PrimaryContainer, "#DBEAFE"},
        {TokenNames::OnPrimaryContainer, "#1E3A8A"},
        {TokenNames::InversePrimary, "#93C5FD"},
        {TokenNames::Secondary, "#7C3AED"},
        {TokenNames::OnSecondary, "#FFFFFF"},
        {TokenNames::SecondaryContainer, "#EDE9FE"},
        {TokenNames::OnSecondaryContainer, "#4C1D95"},
        {TokenNames::Tertiary, "#0EA5E9"},
        {TokenNames::OnTertiary, "#FFFFFF"},
        {TokenNames::TertiaryContainer, "#E0F2FE"},
        {TokenNames::OnTertiaryContainer, "#0C4A6E"},
        // The fixed roles are the matugen 4.2 scheme-fidelity values for
        // each accent above as the seed.
        {TokenNames::PrimaryFixed, "#D8E2FF"},
        {TokenNames::PrimaryFixedDim, "#ADC6FF"},
        {TokenNames::OnPrimaryFixed, "#001A42"},
        {TokenNames::OnPrimaryFixedVariant, "#004395"},
        {TokenNames::SecondaryFixed, "#EADDFF"},
        {TokenNames::SecondaryFixedDim, "#D2BBFF"},
        {TokenNames::OnSecondaryFixed, "#25005A"},
        {TokenNames::OnSecondaryFixedVariant, "#5A00C6"},
        {TokenNames::TertiaryFixed, "#C9E6FF"},
        {TokenNames::TertiaryFixedDim, "#89CEFF"},
        {TokenNames::OnTertiaryFixed, "#001E2F"},
        {TokenNames::OnTertiaryFixedVariant, "#004C6E"},
        {TokenNames::Error, "#D80941"},
        {TokenNames::OnError, "#FFFFFF"},
        {TokenNames::ErrorContainer, "#FFE4E6"},
        {TokenNames::OnErrorContainer, "#881337"},
        {TokenNames::Outline, "#94A3B8"},
        {TokenNames::OutlineVariant, "#CBD5E1"},
        {TokenNames::Shadow, "#000000"},
        {TokenNames::Scrim, "#000000"},
        {TokenNames::SourceColor, "#3B82F6"},
        {TokenNames::Success, "#047D57"},
        {TokenNames::SuccessBright, "#10B981"},
        {TokenNames::Warning, "#A75A04"},
        {TokenNames::WarningBright, "#F59E0B"},
        {TokenNames::ErrorBright, "#F43F5E"},
        {TokenNames::Info, "#0284C7"},
        {TokenNames::InfoBright, "#0EA5E9"},
    });
    return kLightPalette;
}

QVariantList ThemePresets::swatchesFor(const QVariantMap& tokens)
{
    using PhosphorTheme::TokenNames;
    static const std::array<QString, 5> kSwatchKeys{
        QString::fromLatin1(TokenNames::Surface),  QString::fromLatin1(TokenNames::SurfaceContainerHigh),
        QString::fromLatin1(TokenNames::Primary),  QString::fromLatin1(TokenNames::Secondary),
        QString::fromLatin1(TokenNames::Tertiary),
    };
    QVariantList swatches;
    swatches.reserve(static_cast<qsizetype>(kSwatchKeys.size()));
    const QColor transparent(Qt::transparent);
    for (const QString& key : kSwatchKeys) {
        swatches.append(tokens.value(key, transparent));
    }
    return swatches;
}

bool ThemePresets::isCompletePalette(const QVariantMap& tokens) const
{
    // The tokens that a palette must have before Appearance offers it: the
    // 22 Material 3 roles that the shell reads for its own surfaces, and the
    // 7 status colors. The other Material 3 roles are optional in a palette
    // file, and so are the brand stops, which the shell can derive from the
    // accent colors.
    using PhosphorTheme::TokenNames;
    static const std::array<QString, 29> kRequiredKeys{
        QString::fromLatin1(TokenNames::Background),
        QString::fromLatin1(TokenNames::Surface),
        QString::fromLatin1(TokenNames::SurfaceContainer),
        QString::fromLatin1(TokenNames::SurfaceContainerHigh),
        QString::fromLatin1(TokenNames::SurfaceVariant),
        QString::fromLatin1(TokenNames::OnSurface),
        QString::fromLatin1(TokenNames::OnSurfaceVariant),
        QString::fromLatin1(TokenNames::Primary),
        QString::fromLatin1(TokenNames::OnPrimary),
        QString::fromLatin1(TokenNames::PrimaryContainer),
        QString::fromLatin1(TokenNames::OnPrimaryContainer),
        QString::fromLatin1(TokenNames::Secondary),
        QString::fromLatin1(TokenNames::OnSecondary),
        QString::fromLatin1(TokenNames::SecondaryContainer),
        QString::fromLatin1(TokenNames::Tertiary),
        QString::fromLatin1(TokenNames::OnTertiary),
        QString::fromLatin1(TokenNames::TertiaryContainer),
        QString::fromLatin1(TokenNames::Error),
        QString::fromLatin1(TokenNames::OnError),
        QString::fromLatin1(TokenNames::ErrorContainer),
        QString::fromLatin1(TokenNames::Outline),
        QString::fromLatin1(TokenNames::OutlineVariant),
        QString::fromLatin1(TokenNames::Success),
        QString::fromLatin1(TokenNames::SuccessBright),
        QString::fromLatin1(TokenNames::Warning),
        QString::fromLatin1(TokenNames::WarningBright),
        QString::fromLatin1(TokenNames::ErrorBright),
        QString::fromLatin1(TokenNames::Info),
        QString::fromLatin1(TokenNames::InfoBright),
    };
    for (const QString& key : kRequiredKeys) {
        const auto it = tokens.constFind(key);
        if (it == tokens.constEnd() || !it.value().value<QColor>().isValid()) {
            return false;
        }
    }
    return true;
}

QVariantMap ThemePresets::readPaletteFile(const QString& path)
{
    // A palette is a small flat map of token names to colors; a megabyte is
    // already orders of magnitude past any real one. The scan directory is
    // user-writable, so an oversized or non-regular file reached through a
    // symlink with a .json name would otherwise be pulled into memory whole
    // on the GUI thread. isFile() is checked on the RESOLVED target, so a
    // symlink to a fifo or a device node is refused rather than blocking the
    // shell on open.
    static constexpr qint64 MaxPaletteBytes = 1024 * 1024;
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > MaxPaletteBytes) {
        qCWarning(lcPresets) << "ignoring palette" << path << "— not a regular file, or larger than" << MaxPaletteBytes
                             << "bytes";
        return {};
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return {};
    }
    QJsonObject object = doc.object();
    // A file without a number "format" of 2 or more has the light grounds of
    // format 1. The migration keeps the palette within MaxPaletteTokens.
    const bool format1 =
        !PhosphorTheme::ShellPalette::isCurrentLibraryFormat(object.value(QLatin1String("format")).toVariant());
    if (object.contains(QLatin1String("tokens"))) {
        if (!object.value(QLatin1String("tokens")).isObject()) {
            return {};
        }
        object = object.value(QLatin1String("tokens")).toObject();
    }
    QVariantMap tokens;
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (!PickerCore::isValidPaletteTokenName(it.key()) || !it.value().isString()) {
            continue;
        }
        const QColor color(it.value().toString());
        if (color.isValid()) {
            tokens.insert(it.key(), color);
        }
    }
    static const QString kSurfaceKey = QString::fromLatin1(PhosphorTheme::TokenNames::Surface);
    static const QString kPrimaryKey = QString::fromLatin1(PhosphorTheme::TokenNames::Primary);
    if (tokens.size() > PhosphorTheme::MaxPaletteTokens || !tokens.contains(kSurfaceKey)
        || !tokens.contains(kPrimaryKey)) {
        return {};
    }
    return format1 ? PhosphorTheme::ShellPalette::migrateLightLadder(tokens) : tokens;
}

void ThemePresets::rescan()
{
    QVariantList scanned;
    scanned.append(presetEntry(tr("Dark"), darkPalette(), true));
    scanned.append(presetEntry(tr("Light"), lightPalette(), true));

    const QDir dir(m_directory);
    if (dir.exists()) {
        const QFileInfoList files =
            dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo& file : files) {
            if (file.fileName() == QLatin1String("current.json")) {
                continue;
            }
            const QString name = file.completeBaseName();
            if (name.size() > 80 || name.trimmed().isEmpty() || std::any_of(name.cbegin(), name.cend(), [](QChar c) {
                    return !c.isPrint();
                })) {
                continue;
            }
            const QVariantMap tokens = readPaletteFile(file.absoluteFilePath());
            if (tokens.isEmpty()) {
                continue;
            }
            scanned.append(presetEntry(name, tokens, false));
        }
    }

    if (scanned == m_presets) {
        return;
    }
    m_presets = scanned;
    Q_EMIT presetsChanged();
}

QVariantMap ThemePresets::tokensFor(const QString& name) const
{
    for (const QVariant& entry : m_presets) {
        const QVariantMap map = entry.toMap();
        if (map.value(QStringLiteral("name")).toString() == name) {
            return map.value(QStringLiteral("tokens")).toMap();
        }
    }
    return {};
}

} // namespace PhosphorShellPicker
