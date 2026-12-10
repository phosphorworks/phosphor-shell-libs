// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellPicker/ThemePresets.h>

#include <PhosphorPaths/SuiteDirectories.h>

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteStore.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>

#include <algorithm>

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
    return buildPalette({
        {TokenNames::Background, "#F6F9FF"},
        {TokenNames::OnBackground, "#0B1730"},
        {TokenNames::Surface, "#EEF3FF"},
        {TokenNames::SurfaceDim, "#CBD5F0"},
        {TokenNames::SurfaceBright, "#FFFFFF"},
        {TokenNames::SurfaceContainerLowest, "#FFFFFF"},
        {TokenNames::SurfaceContainerLow, "#F2F6FF"},
        {TokenNames::SurfaceContainer, "#E8EEFF"},
        {TokenNames::SurfaceContainerHigh, "#DCE5FB"},
        {TokenNames::SurfaceContainerHighest, "#D0DAF4"},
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
        {TokenNames::Error, "#E11D48"},
        {TokenNames::OnError, "#FFFFFF"},
        {TokenNames::ErrorContainer, "#FFE4E6"},
        {TokenNames::OnErrorContainer, "#881337"},
        {TokenNames::Outline, "#94A3B8"},
        {TokenNames::OutlineVariant, "#CBD5E1"},
        {TokenNames::Shadow, "#000000"},
        {TokenNames::Scrim, "#000000"},
        {TokenNames::SourceColor, "#3B82F6"},
        {TokenNames::Success, "#059669"},
        {TokenNames::SuccessBright, "#10B981"},
        {TokenNames::Warning, "#D97706"},
        {TokenNames::WarningBright, "#F59E0B"},
        {TokenNames::ErrorBright, "#F43F5E"},
        {TokenNames::Info, "#0284C7"},
        {TokenNames::InfoBright, "#0EA5E9"},
    });
}

QVariantList ThemePresets::swatchesFor(const QVariantMap& tokens)
{
    using PhosphorTheme::TokenNames;
    static const char* const keys[] = {
        TokenNames::Surface,  TokenNames::SurfaceContainerHigh, TokenNames::Primary, TokenNames::Secondary,
        TokenNames::Tertiary,
    };
    QVariantList swatches;
    for (const char* key : keys) {
        swatches.append(tokens.value(QString::fromLatin1(key), QColor(Qt::transparent)));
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
    static constexpr const char* required[] = {
        TokenNames::Background,
        TokenNames::Surface,
        TokenNames::SurfaceContainer,
        TokenNames::SurfaceContainerHigh,
        TokenNames::SurfaceVariant,
        TokenNames::OnSurface,
        TokenNames::OnSurfaceVariant,
        TokenNames::Primary,
        TokenNames::OnPrimary,
        TokenNames::PrimaryContainer,
        TokenNames::OnPrimaryContainer,
        TokenNames::Secondary,
        TokenNames::OnSecondary,
        TokenNames::SecondaryContainer,
        TokenNames::Tertiary,
        TokenNames::OnTertiary,
        TokenNames::TertiaryContainer,
        TokenNames::Error,
        TokenNames::OnError,
        TokenNames::ErrorContainer,
        TokenNames::Outline,
        TokenNames::OutlineVariant,
        TokenNames::Success,
        TokenNames::SuccessBright,
        TokenNames::Warning,
        TokenNames::WarningBright,
        TokenNames::ErrorBright,
        TokenNames::Info,
        TokenNames::InfoBright,
    };
    for (const char* name : required) {
        if (!tokens.value(QString::fromLatin1(name)).value<QColor>().isValid()) {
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
    if (object.contains(QLatin1String("tokens"))) {
        if (!object.value(QLatin1String("tokens")).isObject()) {
            return {};
        }
        object = object.value(QLatin1String("tokens")).toObject();
    }
    QVariantMap tokens;
    static const QRegularExpression tokenName(QStringLiteral("^[a-z][a-z0-9_]{0,63}$"));
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (!tokenName.match(it.key()).hasMatch() || !it.value().isString()) {
            continue;
        }
        const QColor color(it.value().toString());
        if (color.isValid()) {
            tokens.insert(it.key(), color);
        }
    }
    if (tokens.size() > PhosphorTheme::MaxPaletteTokens
        || !tokens.contains(QString::fromLatin1(PhosphorTheme::TokenNames::Surface))
        || !tokens.contains(QString::fromLatin1(PhosphorTheme::TokenNames::Primary))) {
        return {};
    }
    return tokens;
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
