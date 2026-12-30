// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellPicker/ThemePresets.h>

#include "pickercore.h"

#include <PhosphorPaths/SuiteDirectories.h>

#include <PhosphorTheme/IThemeService.h>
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

// `id` is the palette for AppearanceStore::choosePalette(), and empty for a
// saved palette, which has its own tokens.
QVariantMap presetEntry(const QString& name, const QString& id, const QVariantMap& tokens, const QVariantList& swatches)
{
    return {
        {QStringLiteral("name"), name},
        {QStringLiteral("id"), id},
        {QStringLiteral("tokens"), tokens},
        {QStringLiteral("swatches"), swatches},
        {QStringLiteral("builtIn"), !id.isEmpty()},
    };
}

// The surface, the card and the four colors of a palette.
QVariantList swatchesOf(const PhosphorTheme::ShellPalette& view, const QVariantMap& roles)
{
    QVariantList swatches{view.surface, view.card};
    for (int i = 0; i < 4; ++i) {
        const QVariant stop = roles.value(PhosphorTheme::ShellPalette::brandStopName(i));
        swatches.append(stop.isValid() ? stop : QVariant(view.accent));
    }
    return swatches;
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

QVariantList ThemePresets::swatchesFor(const QVariantMap& tokens)
{
    using PhosphorTheme::ShellPalette;
    const QVariantMap roles = ShellPalette::roles(
        {{QStringLiteral("palette"), QStringLiteral("library")}, {QStringLiteral("libraryPalette"), tokens}});
    return swatchesOf(ShellPalette::fromRoles(roles, QStringLiteral("library"), {}), roles);
}

QVariantList ThemePresets::includedSwatches(const QString& id)
{
    using PhosphorTheme::ShellPalette;
    const QString mode = ShellPalette::isLightPalette(id) ? QStringLiteral("light") : QStringLiteral("dark");
    const QVariantMap roles =
        ShellPalette::roles({{QStringLiteral("palette"), id}, {QStringLiteral("colorMode"), mode}});
    return swatchesOf(ShellPalette::fromRoles(roles, id, {}), roles);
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
    const std::array<std::pair<QString, QString>, 5> included{{
        {QStringLiteral("spectrum"), tr("Phosphor")},
        {QStringLiteral("midnight"), tr("Midnight")},
        {QStringLiteral("ember-bright"), tr("Ember")},
        {QStringLiteral("paper"), tr("Paper")},
        {QStringLiteral("fjord"), tr("Fjord")},
    }};
    for (const auto& [id, name] : included) {
        scanned.append(presetEntry(name, id, {}, includedSwatches(id)));
    }

    const QDir dir(m_directory);
    if (dir.exists()) {
        const QFileInfoList files = PickerCore::byName(
            dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Unsorted));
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
            scanned.append(presetEntry(name, {}, tokens, swatchesFor(tokens)));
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
        // An included palette has no tokens, and a saved one can have its name.
        if (map.value(QStringLiteral("name")).toString() == name && !map.value(QStringLiteral("builtIn")).toBool()) {
            return map.value(QStringLiteral("tokens")).toMap();
        }
    }
    return {};
}

} // namespace PhosphorShellPicker
