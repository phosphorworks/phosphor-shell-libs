// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <QObject>
#include <QVariantMap>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
class QQmlEngine;
class QJSEngine;
namespace PhosphorTheme {
class AppearanceStore;
class MatugenRunner;
}
namespace PhosphorShellPicker {
// The wallpaper catalog and portable look recipes. Selection/decoding happens
// off the GUI thread; AppearanceStore owns the single Apply/Revert transaction.
// The library also keeps the wallpaper's own settings up to date: its mean
// luminance (wallpaperTraits) and, for the wallpaper palette, the roles that
// matugen makes in the scheme type of the setting (wallpaperPalette).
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
        return m_busy;
    }
    QStringList fonts() const;
    Q_INVOKABLE void rescan();
    Q_INVOKABLE QVariantMap wallpaper(const QString& path) const;
    Q_INVOKABLE void chooseWallpaper(const QString& path, const QString& screen, const QString& fit);
    Q_INVOKABLE void importImages(const QList<QUrl>& urls);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool savePreset(const QString& name, bool wallpaper, bool bar);
    Q_INVOKABLE bool removePreset(const QString& id);
    Q_INVOKABLE bool inspectImport(const QUrl& file);
    Q_INVOKABLE bool previewPreset(const QString& id, bool wallpaper, bool bar);
    Q_INVOKABLE bool saveImported(const QString& name);
    Q_INVOKABLE bool exportPreset(const QString& id, const QUrl& file);
    // The colors, the size, the colorfulness and the mean luminance of an
    // image (WallpaperScheme::measure), or an empty map.
    static QVariantMap inspectImage(const QString& path);
    // The runner that makes the wallpaper palette. A host or a test can set
    // its binary.
    PhosphorTheme::MatugenRunner& matugen()
    {
        return *m_matugen;
    }
Q_SIGNALS:
    void wallpapersChanged();
    void presetsChanged();
    void importedChanged();
    void errorChanged();
    void noticeChanged();
    void busyChanged();

private:
    explicit AppearanceLibrary(QObject* parent = nullptr);
    bool fail(const QString& error);
    void setBusy(bool busy);
    bool writePresets(const QVariantList& presets);
    QVariantMap recipe(const QString& id) const;
    // The recipe with its name and the settings of the keys that a look
    // applies, or an empty map. A value that is not valid goes to `dropped`
    // and is left out.
    static QVariantMap normalizeRecipe(const QVariantMap& value, QStringList& dropped);
    static QVariantMap scopedSettings(const QVariantMap& values, bool wallpaper, bool bar);
    QString uniqueName(const QString& name) const;
    // Reads presets.json. False, with the error, when it is not a file of
    // looks: then it is not written until it is readable or gone. The looks
    // that it leaves out or cleans go to the notice.
    bool loadPresets();
    // The state of loadPresets, with no noticeChanged or presetsChanged. An
    // unreadable file sets the error, which emits errorChanged.
    bool readPresets();
    bool presetsWritable();
    QString presetsPath() const;
    // Starts the work that the wallpaper settings need, if any: see the
    // class comment.
    void refreshWallpaperScheme();
    void applyWallpaperScheme(const QVariantMap& modes, const QString& path);
    void schemeFailed();
    PhosphorTheme::AppearanceStore* m_store;
    QString m_directory;
    QVariantList m_wallpapers;
    QVariantList m_saved;
    bool m_presetsUnreadable = false;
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
    bool m_busy = false;
    quint64 m_generation = 0;
    std::unique_ptr<PhosphorTheme::MatugenRunner> m_matugen;
    // The wallpaper and the scheme setting of the work in flight, or of the
    // last work that failed, so a failure does not run again on each change.
    QString m_schemeKey;
    // The key that the matugen run in flight started with. Only its result
    // counts, and only while it is still m_schemeKey.
    QString m_runKey;
    quint64 m_schemeGeneration = 0;
    // Ends the work in flight: its decode and its matugen run do not count.
    void dropSchemeWork();
};
}
