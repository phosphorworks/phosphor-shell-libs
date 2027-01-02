// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>
#include <PhosphorTheme/AppearanceStore.h>

#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
class QQmlEngine;
class QJSEngine;
namespace PhosphorTheme {
class PaletteGenerator;
}
namespace PhosphorShellPicker {
/// Why a wallpaper choice ended without its picture.
enum class WallpaperProblem {
    NotAnImage, // the library does not take the file
    Replaced, // another wallpaper, the end of a preview or cancel() came first
    NotSaved, // the store refused the settings or could not write them
};
struct WallpaperError
{
    WallpaperProblem problem;
    QString message;
    /// Only for `NotAnImage`: there is no file at the path.
    bool isMissing = false;
    /// Only for `NotSaved`: what the disk said. `NoProblem` when the store refused the settings.
    PhosphorTheme::AppearanceStore::SaveProblem saveProblem = PhosphorTheme::AppearanceStore::SaveProblem::NoProblem;
};
/// Why the library did not change, read or write a look.
enum class PresetProblem {
    NotFound, // no look has the ID
    Included, // the look, or the look with that name, is a part of the program
    NameTaken, // the user has a look with that name
    FileExists, // the file to write exists
    NotValid, // the name, the path or the look in the file is not valid
    NotSaved, // a file could not be written, the saved looks cannot be read, or there are too many
};
struct PresetError
{
    PresetProblem problem;
    QString message;
};
// The wallpaper catalog and portable look recipes. Selection/decoding happens
// off the GUI thread; AppearanceStore owns the single Apply/Revert transaction.
// The library also keeps the wallpaper's own settings up to date: its mean
// luminance (wallpaperTraits) and, for the wallpaper palette, the roles that
// PaletteGenerator makes in the scheme type of the setting (wallpaperPalette).
class AppearanceLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
    Q_PROPERTY(QVariantMap imported READ imported NOTIFY importedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    /// A message that is not an error: the saved looks that were left out or
    /// cleaned at load, and the copy of the file that the next write keeps.
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
public:
    // `directory` holds the library's own files: the bundled artwork, imported
    // images and saved looks. Empty keeps none, so nothing can be saved.
    AppearanceLibrary(PhosphorTheme::AppearanceStore* store, const QString& directory, QObject* parent = nullptr);
    ~AppearanceLibrary() override;
    // The directory of the process-wide instance create() returns, such as
    // `<data>/<app>/appearance`. Set it once at startup, before QML loads.
    static void setSingletonDirectory(const QString& directory);
    static QString singletonDirectory();
    static AppearanceLibrary* create(QQmlEngine*, QJSEngine*);
    QVariantList wallpapers() const
    {
        return m_wallpapers;
    }
    QVariantList presets() const;
    QVariantMap imported() const
    {
        return m_imported;
    }
    QString notice() const;
    QString error() const
    {
        return m_error;
    }
    bool busy() const
    {
        return m_isBusy;
    }
    QStringList fonts() const;
    Q_INVOKABLE void rescan();
    Q_INVOKABLE QVariantMap wallpaper(const QString& path) const;
    // The size of the picture in pixels, as "1920 × 1080", or that it is
    // scalable. It reads the header of the file, so ask only for the picture
    // that shows.
    Q_INVOKABLE QString imageSize(const QString& path) const;
    // Sets the wallpaper of `screen` (all screens when empty) with the colors
    // and the traits of the image, which are read in the background. False,
    // with `error` set, when `path` is not an image that the library takes.
    // The image is read again in the background, so a file that changes
    // meanwhile can still fail later, through `error`. Another wallpaper of
    // the user, or the end of a preview, ends the choice before it lands. A
    // change of another setting does not, and neither does an import.
    // The palette follows the new picture.
    Q_INVOKABLE bool chooseWallpaper(const QString& path, const QString& screen, const QString& fit);
    /// As above, and calls `done` one time with the result, later. It does not come when the library is destroyed
    /// first. The disk is read only in the background. A file that is not an image leaves the choice before it alone.
    using WallpaperDone = std::move_only_function<void(std::expected<void, WallpaperError>)>;
    void chooseWallpaper(const QString& path, const QString& screen, const QString& fit, WallpaperDone done);
    // Goes back to the picture that the shell draws while the user chose none,
    // for `screen`, or for all the displays when it is empty. The wallpaper
    // of all the displays stays on the others of `screens`.
    Q_INVOKABLE bool clearWallpaper(const QString& screen, const QStringList& screens);
    Q_INVOKABLE void importImages(const QList<QUrl>& urls);
    // Ends the wallpaper choice in flight: its result is dropped. An import
    // writes no setting, so it continues and lists its images.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool savePreset(const QString& name, bool wallpaper, bool bar);
    Q_INVOKABLE bool removePreset(const QString& id);
    Q_INVOKABLE bool inspectImport(const QUrl& file);
    Q_INVOKABLE bool previewPreset(const QString& id, bool wallpaper, bool bar);
    Q_INVOKABLE bool saveImported(const QString& name);
    Q_INVOKABLE bool exportPreset(const QString& id, const QUrl& file);
    // The same work for a caller that needs the reason and shows no dialog. These functions leave `imported` alone.
    // Their failures do not set `error`, except for saved looks that cannot be read. A change that is saved clears it.
    // Two names are the same when only their case differs.
    /// Saves the settings as a look and gives its ID. With `replace`, a saved look with that name gets the settings and
    /// keeps its ID.
    std::expected<QString, PresetError> storePreset(const QString& name, bool wallpaper, bool bar, bool replace);
    /// Adds the look in the file under the name that the file has, and gives its ID. `replace` as above.
    std::expected<QString, PresetError> addPresetFile(const QString& path, bool replace);
    /// Writes the look into a file. Only with `replace`, it writes over a file that exists.
    std::expected<void, PresetError> writePresetFile(const QString& id, const QString& path, bool replace);
    std::expected<void, PresetError> deletePreset(const QString& id);
    /// Reads the file of the saved looks again when it is not the one that the library read or wrote last. The
    /// functions that save, remove or write a look do this too. Call it before `presets()` to list the looks of a file
    /// that the user edited. An error tells that the file cannot be read. The library then keeps the looks that it has
    /// and does not write over the file.
    std::expected<void, PresetError> refreshPresets();
    // The colors, the size, the colorfulness and the mean luminance of an
    // image (WallpaperScheme::measure), or an empty map.
    static QVariantMap inspectImage(const QString& path);
    // The in-process generator that makes the wallpaper palette.
    PhosphorTheme::PaletteGenerator& paletteGenerator()
    {
        return *m_generator;
    }
    // Test-only seam to replace the palette generator with a duck-typed fake
    // QObject exposing `type`, `run(QString)`, `cancel()`, `schemeReady`,
    // `paletteReady`, and `failed`. Passing nullptr restores the built-in
    // PaletteGenerator.
    void setSchemeRunnerForTest(QObject* runner);
Q_SIGNALS:
    void wallpapersChanged();
    void presetsChanged();
    void importedChanged();
    void errorChanged();
    void noticeChanged();
    void busyChanged();

private Q_SLOTS:
    void applyWallpaperScheme(const QVariantMap& modes, const QString& path);
    void schemeFailed();
    void onPaletteReadyWithoutScheme();

private:
    explicit AppearanceLibrary(QObject* parent = nullptr);
    void connectSchemeRunner();
    bool fail(const QString& error);
    // Sets the work in flight. `busy` is true while either runs.
    void setWork(bool choosing, bool importing);
    // Sends the result of a function to `error`, for QML.
    template<typename Value>
    bool report(const std::expected<Value, PresetError>& result)
    {
        return fail(result ? QString() : result.error().message) || result.has_value();
    }
    // The request with this number becomes the choice in flight. The one before it and the older checks end as
    // replaced. `path` is a clean path of an image, and `done` can be empty.
    void startChoice(quint64 request, const QString& path, const QString& screen, const QString& fit,
                     WallpaperDone done);
    void updateBusy();
    std::expected<void, PresetError> writePresets(const QVariantList& presets);
    // Adds `recipe` under `name` to the saved looks, or puts it in the place of the look with that name.
    std::expected<QString, PresetError> keepRecipe(const QString& name, QVariantMap recipe, bool replace);
    std::expected<void, PresetError> exportRecipe(const QString& id, const QString& path) const;
    static std::expected<QVariantMap, PresetError> readRecipe(const QString& path);
    QVariantMap recipe(const QString& id) const;
    // The recipe with its name and the settings of the keys that a look
    // applies, or an empty map. A value that is not valid goes to `dropped`
    // and is left out.
    static QVariantMap normalizeRecipe(const QVariantMap& value, QStringList& dropped);
    static QVariantMap scopedSettings(const QVariantMap& values, bool wallpaper, bool bar);
    // Reads presets.json. False, with the error, when it is not a file of
    // looks: then it is not written until it is readable or gone. The looks
    // that it leaves out or cleans go to the notice.
    bool loadPresets();
    // The state of loadPresets, with no noticeChanged or presetsChanged. An
    // unreadable file sets the error, which emits errorChanged.
    bool readPresets();
    QString unreadablePresetsMessage() const;
    QString presetsPath() const;
    // refreshPresets() before a look goes out. An error only when the look is not in memory.
    std::expected<void, PresetError> refreshFor(const QString& id);
    // The file as it is now, up to one byte more than a file of looks can have.
    std::optional<QByteArray> presetsBytes() const;
    // Starts the work that the wallpaper settings need, if any: see the
    // class comment.
    void refreshWallpaperScheme();
    PhosphorTheme::AppearanceStore* m_store;
    QString m_directory;
    QVariantList m_wallpapers;
    QVariantList m_saved;
    bool m_presetsUnreadable = false;
    // The presets.json of the last read or write, and nothing when there was no file that opens.
    std::optional<QByteArray> m_presetsBytes;
    QStringList m_removedLooks;
    QStringList m_cleanedLooks;
    // The copy that the first write after such a load made.
    QString m_presetsCopy;
    // Why the copy failed, for the notice.
    QString m_presetsCopyError;
    // The bytes of a presets.json that had bad looks, until a copy of them
    // (presets.json.<time>-<NNN>.bak) is kept or a save replaces the file.
    QByteArray m_presetsOriginal;
    QVariantMap m_imported;
    // The settings of the last change, without the caches of the app.
    QVariantMap m_userSettings;
    bool m_userEditing = false;
    QString m_error;
    // A wallpaper choice and an import run apart: each has its own count, so
    // the end of one does not drop the other.
    bool m_choosing = false;
    bool m_importing = false;
    quint64 m_choiceGeneration = 0;
    // Waits for the choice in flight, and is empty when nobody asked.
    WallpaperDone m_choiceDone;
    // The requests whose file is not checked yet, by their number.
    std::map<quint64, WallpaperDone> m_checks;
    quint64 m_requestCount = 0;
    bool m_isBusy = false;
    // The store takes the picture of a choice now.
    bool m_isLanding = false;
    quint64 m_importGeneration = 0;
    std::unique_ptr<PhosphorTheme::PaletteGenerator> m_generator;
    QPointer<QObject> m_schemeRunner;
    // The wallpaper and the scheme setting of the work in flight, or of the
    // last work that failed, so a failure does not run again on each change.
    QString m_schemeKey;
    // The key that the generator run in flight started with. Only its result
    // counts, and only while it is still m_schemeKey.
    QString m_runKey;
    quint64 m_schemeGeneration = 0;
    // Ends the work in flight: its decode and its generator run do not count.
    void dropSchemeWork();
};
}
