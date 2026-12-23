// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellPicker {

/**
 * @brief The palettes of the Palettes page.
 *
 * The included palettes come first: the default one, "Phosphor", and the
 * palettes of ShellPalette::includedPalettes(). Any palette JSON in
 * `directory` follows, one for each file, named by its base name.
 * `current.json` is skipped because it is the shell's own committed palette.
 * Files use the `{ "tokens": { ... } }` shape that PaletteStore reads. A
 * flat object is accepted too.
 *
 * Each preset is `{ name, id, tokens, swatches, builtIn }`. `swatches` has
 * six colors: the surface, the card and the four colors of the palette. An
 * included palette has an `id` for AppearanceStore.choosePalette(), and a
 * saved one has `tokens` for AppearanceStore.setLibraryPalette().
 */
class ThemePresets : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    /// Where user palettes live. Defaults to `defaultDirectory()`.
    Q_PROPERTY(QString directory READ directory WRITE setDirectory NOTIFY directoryChanged)
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    Q_PROPERTY(int count READ count NOTIFY presetsChanged)

public:
    explicit ThemePresets(QObject* parent = nullptr);
    ~ThemePresets() override;

    [[nodiscard]] QString directory() const;
    void setDirectory(const QString& directory);

    [[nodiscard]] QVariantList presets() const;
    [[nodiscard]] int count() const;

    /// `palettes` in the app's data folder, PhosphorPaths::appDataDir(),
    /// beside the committed palette.
    [[nodiscard]] static QString defaultDirectory();

    /// The six swatches of a saved palette with `tokens`.
    [[nodiscard]] Q_INVOKABLE static QVariantList swatchesFor(const QVariantMap& tokens);
    /// The six swatches of an included palette, in the mode that it is made
    /// for.
    [[nodiscard]] Q_INVOKABLE static QVariantList includedSwatches(const QString& id);

    /// Whether a palette supplies every standard color used by Appearance.
    [[nodiscard]] Q_INVOKABLE bool isCompletePalette(const QVariantMap& tokens) const;

    /// Parse one palette file into a token map (empty on failure).
    [[nodiscard]] static QVariantMap readPaletteFile(const QString& path);

    /// Rebuild the list: the included palettes, then the directory's files
    /// by name. Emits presetsChanged only when something differs.
    Q_INVOKABLE void rescan();

    /// The tokens of the preset called `name`, or an empty map.
    [[nodiscard]] Q_INVOKABLE QVariantMap tokensFor(const QString& name) const;

Q_SIGNALS:
    void directoryChanged();
    void presetsChanged();

private:
    QString m_directory;
    QVariantList m_presets;
};

} // namespace PhosphorShellPicker
