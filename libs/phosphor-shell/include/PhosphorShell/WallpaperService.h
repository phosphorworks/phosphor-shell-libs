// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace PhosphorShell {

/**
 * @brief The shell's own wallpaper: which image each output shows.
 *
 * The shell owns the wallpaper surface, so this service is the store the
 * surface reads and the picker writes. It is not a view onto another
 * desktop's configuration. The store is a per-screen map keyed by output
 * name, where the empty key is the wallpaper every output without an
 * entry of its own shows, persisted at the store path the app hands the
 * constructor (ShellEngine passes `wallpaper.json` in PhosphorPaths::appConfigDir(),
 * beside the shell file the loader discovers).
 *
 * Two layers sit on top of the configured map, both per screen and both
 * keyed the same way:
 *
 *  - the configured path: what `setPath()` wrote and what survives a
 *    restart;
 *  - a transient preview: `setPreview()` / `clearPreview()`, which the
 *    picker uses to paint a hovered candidate under the windows without
 *    committing it. Never persisted.
 *
 * `effectivePath(screen)` is what a surface on that output should draw:
 * the preview if one is set (for that screen, else for all screens),
 * otherwise the configured path (for that screen, else for all screens).
 * `effectivePathChanged(screen)` fires whenever that answer may have
 * changed for `screen`, with the empty name meaning every output.
 *
 * `image` is the decoded `path` (the shell-wide wallpaper), decoded on a
 * worker thread via QThreadPool because a 4 K PNG decode would visibly
 * stutter the shell, and pre-converted to RGBA8888 for ShaderBackground:
 *
 *     ShaderBackground {
 *         useWallpaper: PhosphorShell.wallpaper.available
 *         wallpaperTexture: PhosphorShell.wallpaper.image
 *     }
 *
 * Threading: every public method MUST be called from the GUI thread.
 * The decode worker marshals back via QMetaObject::invokeMethod, so
 * consumers never see the worker's QImage directly.
 */
class PHOSPHORSHELL_EXPORT WallpaperService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WallpaperService)

    Q_PROPERTY(QImage image READ image NOTIFY imageChanged)
    /// The shell-wide configured wallpaper: the all-screens entry, or
    /// when only per-screen entries exist, the first of those by name.
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(bool available READ isAvailable NOTIFY imageChanged)

public:
    /// `storePath` is the JSON file the configured map is read from and
    /// saved to. Empty keeps the map in memory only.
    explicit WallpaperService(const QString& storePath, QObject* parent = nullptr);
    ~WallpaperService() override;

    /// Where the store lives, as the constructor was given it.
    [[nodiscard]] QString storePath() const;

    [[nodiscard]] QImage image() const;
    [[nodiscard]] QString path() const;
    [[nodiscard]] bool isAvailable() const;

    /// The persisted wallpaper for `screenName`: its own entry, else the
    /// all-screens entry, else empty. The empty name reads the
    /// all-screens entry itself.
    Q_INVOKABLE [[nodiscard]] QString configuredPath(const QString& screenName = QString()) const;
    /// The transient preview for `screenName`, resolved the same way.
    /// Empty when nothing is being previewed there.
    Q_INVOKABLE [[nodiscard]] QString previewPath(const QString& screenName = QString()) const;
    /// What a surface on `screenName` should draw: the preview when one
    /// is set, otherwise the configured path.
    Q_INVOKABLE [[nodiscard]] QString effectivePath(const QString& screenName = QString()) const;

    /// Persist `path` as the wallpaper for `screenName`, or for every
    /// screen when the name is empty (which also drops the per-screen
    /// entries, since "all screens" means all of them). Returns false,
    /// and changes nothing, when `path` is not a readable image.
    Q_INVOKABLE bool setPath(const QString& path, const QString& screenName = QString());

    /// Show `path` on `screenName` (every screen when empty) without
    /// persisting it. Returns false when `path` is not a readable image.
    Q_INVOKABLE bool setPreview(const QString& path, const QString& screenName = QString());
    /// Drop the preview for `screenName`, or every preview when the name
    /// is empty.
    Q_INVOKABLE void clearPreview(const QString& screenName = QString());

    // Appearance owns the complete, atomically saved look. This live layer
    // also receives drafts, without writing the old standalone wallpaper file.
    /// `source` is the screen whose wallpaper is `path`. When it is empty, that
    /// is the wallpaper of every screen, else the first one by name.
    Q_INVOKABLE void setAppearance(const QVariantMap& wallpapers, const QString& source = QString());
    Q_INVOKABLE QVariantMap appearanceSeed() const;
    /// Drop the wallpapers of the old standalone file, also in the file. A host
    /// calls it after the appearance has them, so that a user who then removes
    /// a wallpaper does not get the old one.
    Q_INVOKABLE void dropAppearanceSeed();
    Q_INVOKABLE QString effectiveFit(const QString& screenName = QString()) const;

    /// Re-decode `path` into `image`, for a consumer that knows the file
    /// changed on disk under the same name.
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void imageChanged();
    void pathChanged();
    /// The answer to `effectivePath(screenName)` may have changed. An
    /// empty name means every screen.
    void effectivePathChanged(const QString& screenName);

private:
    void load();
    bool save() const;
    void scheduleLoad(const QString& path);
    void installImage(QImage image, const QString& path);

    // QImageReader::setAllocationLimit unit is MiB. 512 MiB covers a
    // ~16K × 16K RGBA8888 wallpaper while rejecting decompression
    // bombs.
    static constexpr int kMaxImageBytesMib = 512;
    // Pixel-count cap: reject before decode runs, so a small-header
    // image with huge declared dimensions can't make it to allocation.
    static constexpr qint64 kMaxPixelCount = qint64(16384) * 16384;

    const QString m_storePath;
    // Output name → absolute path. The empty key is the all-screens entry.
    QHash<QString, QString> m_configured;
    QHash<QString, QString> m_preview;
    QVariantMap m_appearance;
    QString m_appearanceSource;
    // The old file still has the wallpapers that dropAppearanceSeed() removed.
    bool m_seedUnwritten = false;
    // The path `m_image` was decoded from.
    QString m_imagePath;
    QImage m_image;
    // Generation counter discards out-of-order async-load results: a
    // rapid wallpaper-change sequence could queue multiple decode
    // tasks; only the most recently scheduled one's result is
    // installed. Incremented on every scheduleLoad.
    quint64 m_loadGeneration = 0;
};

} // namespace PhosphorShell
