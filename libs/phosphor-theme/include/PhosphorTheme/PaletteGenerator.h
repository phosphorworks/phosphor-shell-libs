// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorTheme/phosphortheme_export.h>

#include <QColor>
#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <memory>

namespace PhosphorTheme {

// Generates Phosphor design-language palettes from wallpapers in-process.
// Downsampled images run through a contiguous 3D Wu color quantizer.
// Candidate seed colors are scored in OKLab and OKLCH space.
// Output maps contain all canonical snake_case tokens for dark and light modes.
// Ground luminance ordering and WCAG contrast ratios are enforced mathematically.
//
// Properties and signals match MatugenRunner so callers can drop it in without
// spawning an external subprocess.
class PHOSPHORTHEME_EXPORT PaletteGenerator : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // Target polarity ("dark" or "light"). Default: "dark".
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)

    // Candidate seed preference strategy: "saturation", "darkness",
    // "lightness", "less-saturation", "value", or "closest-to-fallback".
    // Default: "saturation".
    Q_PROPERTY(QString prefer READ prefer WRITE setPrefer NOTIFY preferChanged)

    // Scheme type without prefix: "" / "auto", "tonal-spot", "content",
    // "vibrant", "expressive", "neutral", "monochrome", "rainbow", or
    // "fruit-salad". Empty resolves automatically from wallpaper traits.
    Q_PROPERTY(QString type READ type WRITE setType NOTIFY typeChanged)

    // True while an async run() is in flight on the worker pool.
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)

public:
    explicit PaletteGenerator(QObject* parent = nullptr);
    ~PaletteGenerator() override;
    Q_DISABLE_COPY_MOVE(PaletteGenerator)

    [[nodiscard]] QString mode() const;
    void setMode(const QString& mode);

    [[nodiscard]] QString prefer() const;
    void setPrefer(const QString& prefer);

    [[nodiscard]] QString type() const;
    void setType(const QString& type);

    [[nodiscard]] bool isRunning() const;

    // Decode, downsample (<= 128 px max edge), quantize, and generate both
    // dark and light palettes off the GUI thread. Emits schemeReady followed
    // by paletteReady on success, or failed on error. A new run cancels any
    // in-flight run via a generation counter so only the latest request lands.
    Q_INVOKABLE void run(const QString& wallpaperPath);
    Q_INVOKABLE void run(const QUrl& wallpaperUrl);

    // Cancel any in-flight run. Safe to call when idle.
    Q_INVOKABLE void cancel();

    // Pure synchronous seed extraction from an in-memory QImage using the
    // contiguous 3D Wu quantizer and OKLCH perceptual scorer. Sets
    // `*isAchromatic` to true when the image is gray or near-neutral.
    [[nodiscard]] static QColor extractSeedColor(const QImage& image,
                                                 const QString& prefer = QStringLiteral("saturation"),
                                                 bool* isAchromatic = nullptr);

    // Pure synchronous Phosphor token generation from a seed color for a
    // single mode ("dark" or "light") and scheme type.
    [[nodiscard]] static QVariantMap generateTokensFromColor(const QColor& seed,
                                                             const QString& mode = QStringLiteral("dark"),
                                                             const QString& type = QStringLiteral("tonal-spot"));

    // Pure synchronous single-mode extraction and token generation from an
    // image. Returns an empty map if the image is null or mode/type is invalid.
    [[nodiscard]] static QVariantMap generateFromImage(const QImage& image,
                                                       const QString& mode = QStringLiteral("dark"),
                                                       const QString& prefer = QStringLiteral("saturation"),
                                                       const QString& type = QString());

    // Pure synchronous dual-mode extraction returning {"dark": map, "light": map}.
    // Writes the effective scheme type to `resolvedType` when non-null.
    [[nodiscard]] static QVariantMap generateModesFromImage(const QImage& image,
                                                            const QString& prefer = QStringLiteral("saturation"),
                                                            const QString& type = QString(),
                                                            QString* resolvedType = nullptr);

Q_SIGNALS:
    void modeChanged();
    void preferChanged();
    void typeChanged();
    void runningChanged();

    void schemeReady(const QVariantMap& modes, const QString& wallpaperPath);
    void paletteReady(const QVariantMap& tokens, const QString& wallpaperPath);
    void failed(const QString& wallpaperPath, const QString& reason);

private:
    struct SharedState;

    void setRunning(bool running);

    QString m_mode;
    QString m_prefer;
    QString m_type;
    bool m_running = false;
    std::uint64_t m_generation = 0;
    std::shared_ptr<SharedState> m_state;
};

} // namespace PhosphorTheme
