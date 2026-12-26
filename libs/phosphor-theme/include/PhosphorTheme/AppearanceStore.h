// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorTheme/phosphortheme_export.h>
#include <QColor>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>
#include <expected>
#include <memory>

class QQmlEngine;
class QJSEngine;
class QLockFile;

namespace PhosphorTheme {
class PHOSPHORTHEME_EXPORT AppearanceStore : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    /// A message that is not an error: the saved settings that were not valid
    /// or not known and took their defaults, and the copy of the original
    /// file (`<path>.<time>.bak`) that the first write after such a load
    /// keeps. It clears when the user applies a preview after that write.
    /// Until then `<path>.notice` holds it for the next start. A notice whose
    /// copy is gone does not come back.
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(QString currentPreset READ currentPreset NOTIFY changed)
    Q_PROPERTY(QVariantMap palette READ palette NOTIFY paletteChanged)
    /// The one source of the shell colors: the roles of Material and the
    /// four brand_stop_N (ShellPalette::roles). A host gives this map to
    /// Phosphor.Design's Theme.palette, and `palette` is a view of it.
    /// It changes only when a role changes, so a setting that does not touch
    /// the colors does not make the theme compute them again.
    Q_PROPERTY(QVariantMap roles READ roles NOTIFY rolesChanged)
    /// True when the roles are of the light mode: the opposite of their
    /// "dark" key, which Phosphor.Design's Theme.dark follows too.
    Q_PROPERTY(bool light READ light NOTIFY rolesChanged)
    /// The mean luminance of the wallpaper behind the shell, 0 to 1, or -1
    /// when it is not known or when the palette does not follow the wallpaper:
    /// Phosphor.Design's Theme.backdropLuminance. Glass then keeps its color.
    Q_PROPERTY(double backdropLuminance READ backdropLuminance NOTIFY backdropLuminanceChanged)
    /// The luminance of the darkest and the lightest pixels of the wallpaper
    /// (the 1st and the 99th percentiles), or -1 as above:
    /// Phosphor.Design's Theme.backdropLuminanceLow and High.
    Q_PROPERTY(double backdropLuminanceLow READ backdropLuminanceLow NOTIFY backdropLuminanceChanged)
    Q_PROPERTY(double backdropLuminanceHigh READ backdropLuminanceHigh NOTIFY backdropLuminanceChanged)
    /// The wallpaper that the wallpaper palette follows
    /// (WallpaperScheme::primaryWallpaper), or an empty string.
    Q_PROPERTY(QString primaryWallpaper READ primaryWallpaper NOTIFY primaryWallpaperChanged)
    /// The choices of the wallpaperScheme and surfaceTint settings.
    Q_PROPERTY(QStringList wallpaperSchemes READ wallpaperSchemes CONSTANT)
    Q_PROPERTY(QStringList surfaceTints READ surfaceTints CONSTANT)
    /// ShellPalette::surfaceTintApplies() of the settings.
    Q_PROPERTY(bool surfaceTintApplies READ surfaceTintApplies NOTIFY surfaceTintAppliesChanged)
    /// The settings without the changes of an open preview.
    Q_PROPERTY(QVariantMap savedValues READ savedValues NOTIFY changed)
    Q_PROPERTY(bool editing READ editing NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
public:
    // An empty path keeps the settings in memory: nothing is read or written.
    explicit AppearanceStore(const QString& path, QObject* parent = nullptr);
    ~AppearanceStore() override;
    QVariantMap values() const
    {
        return m_values;
    }
    QString error() const
    {
        return m_error;
    }
    // True while the last read of the file failed: the values are the
    // defaults, and no write replaces the file of the user. A change loads
    // the file again when it is readable again.
    bool unreadable() const
    {
        return m_unreadable;
    }
    QString notice() const;
    // The file the process-wide instance create() returns reads and writes,
    // such as `<config>/<app>/appearance.json`. Set it once at startup,
    // before the first create() (and so before QML loads). Empty, the
    // default, keeps that instance's settings in memory only.
    static void setSingletonPath(const QString& path);
    static QString singletonPath();
    // Process-owned: a geometry reload must not destroy a live preview.
    static AppearanceStore* create(QQmlEngine* engine, QJSEngine* scriptEngine);
    static QVariantMap defaults();
    static bool validate(const QVariantMap& values, QVariantMap& result);
    /// Checks one setting, whose value has a type that JSON gives. The error is
    /// a sentence that names the key and the values that it takes. For what
    /// only the shell writes, such as `wallpapers`, it names only the key. A value that is only wrong beside another
    /// setting passes, such as the palette "library" with no saved palette.
    static std::expected<void, QString> checkSetting(const QString& key, const QVariant& value);
    /// The valid settings of `settings`, with defaults for the rest. A value
    /// that is not valid takes its default, and its key goes to `dropped`.
    /// Values that need other values are checked after them (the palette
    /// after the library palette), and the caches of the app come last.
    static QVariantMap sanitize(const QVariantMap& settings, QStringList* dropped = nullptr);
    /// The name of a setting for a message: "surfaceTint" is "surface tint".
    static QString settingLabel(const QString& key);
    /// About three of `names`, then "and N more": the list of a notice. A
    /// name from a file that is not valid shows as a placeholder, and a long
    /// name is cut at about 40 characters.
    static QString someNames(const QStringList& names);
    /// True when `name`, which comes from a file, can show in a message: not
    /// empty, 60 characters at most, and with no control characters.
    static bool validName(const QString& name);
    /// Writes `bytes` to `<path>.<yyyyMMdd-HHmmss-zzz>-<NNN>.bak`, with the
    /// time in UTC and a counter, and keeps the last three copies with names
    /// of that form. Other `.bak` files stay. The path of the copy, or an
    /// empty string with the reason in `error`.
    static QString keepCopy(const QString& path, const QByteArray& bytes, QString* error = nullptr);
    /// Settings that an earlier version saved, in the current keys. The
    /// accent choice `accentIndex` became the focus choice `focusStop`. The
    /// wallpaperScheme and surfaceTint values become lowercase, without the
    /// "scheme-" prefix of matugen's spelling. A library palette of an older
    /// format moves its light grounds to the roles of the current format
    /// (ShellPalette::migrateLightLadder), and libraryPaletteFormat becomes
    /// the current format.
    static QVariantMap upgrade(QVariantMap settings);
    // Cross-process decoration readers use a draft only while its producer
    // holds the preview lock. A crashed editor cannot leave a saved-looking draft.
    // The file is read with sanitize(), as the store reads it, and a file
    // that cannot be read gives the defaults.
    static QVariantMap effectiveValues(const QString& path, bool* previewActive = nullptr);
    // True when the values are the saved ones, every key included. Always
    // true outside a preview. dirty() covers only the changes of the user,
    // so Apply uses it. matchesSaved() also covers the wallpaper palette and
    // traits that the app derives in the background and the memory of the
    // palettes before the one of the wallpaper, so a reader that must
    // publish only what is saved (the appearance that other programs
    // follow) uses it. It is for publishing only: never use it for Apply or
    // for "Previewing changes", which a new wallpaper palette alone must not
    // turn on.
    bool matchesSaved() const
    {
        return !m_editing || m_values == m_saved;
    }
    bool editing() const
    {
        return m_editing;
    }
    /// True when the preview has a change of the user. The wallpaper palette
    /// and traits that the app makes in the background are not one, nor is the
    /// memory of the palettes before the one of the wallpaper.
    bool dirty() const;
    /// The WCAG contrast of two colors (ShellPalette::contrast), for QML.
    Q_INVOKABLE double contrast(const QColor& a, const QColor& b) const;
    /// True when text on `ground` is dark (ShellPalette::isLightGround).
    Q_INVOKABLE bool isLightGround(const QColor& ground) const;
    Q_INVOKABLE bool beginPreview();
    /// Saves the preview, because the user applied it.
    Q_INVOKABLE bool applyPreview();
    /// Saves the preview as applyPreview() does, after a change that the program made and not the user, such as the
    /// mode of the system. The notice stays, because the user may not have seen it. The whole preview goes to the
    /// file, so call it only for a preview that had no change of the user (`dirty`) before that change.
    bool saveProgramChange();
    Q_INVOKABLE void revertPreview();
    Q_INVOKABLE void endPreview();
    Q_INVOKABLE bool setValues(const QVariantMap& values);
    Q_INVOKABLE bool setWallpaper(const QString& path, const QString& screen, const QString& fit);

    QString currentPreset() const;
    QVariantMap savedValues() const;
    QVariantMap palette() const;
    QVariantMap roles() const;
    bool light() const;
    double backdropLuminance() const;
    double backdropLuminanceLow() const;
    double backdropLuminanceHigh() const;
    QString primaryWallpaper() const;
    bool surfaceTintApplies() const
    {
        return m_surfaceTintApplies;
    }
    static QStringList wallpaperSchemes();
    static QStringList surfaceTints();
    Q_INVOKABLE QVariantMap paletteFor(const QVariantMap& settings) const;
    Q_INVOKABLE bool setValue(const QString& key, const QVariant& value);
    /// Uses the default palette ("spectrum"), the palette of the Ember preset
    /// ("ember") or a palette of
    /// ShellPalette::includedPalettes(). An included palette also sets the
    /// color mode that it is made for.
    Q_INVOKABLE bool choosePalette(const QString& id);
    /// Uses the palette of a source: "library" (the default or an included
    /// palette, the one that the user chose last), "wallpaper", "custom"
    /// (the saved palette that the user chose last), or "previous" (the
    /// palette in use before the one of the wallpaper, with the color mode of
    /// now). False for "custom" with no such palette.
    Q_INVOKABLE bool choosePaletteSource(const QString& source);
    Q_INVOKABLE bool setLibraryPalette(const QString& name, const QVariantMap& tokens);
    bool setColorMode(const QString& mode, bool systemDark);
    bool updateSystemColorScheme(bool dark);
    Q_INVOKABLE bool moveWidget(const QString& id, const QString& region, int index = -1);
    Q_INVOKABLE bool resetBarLayout();
    Q_INVOKABLE bool applyPreset(const QString& preset);
    /// Restores a file that exportPreset() wrote, as a whole: a setting that
    /// the file does not hold takes its default.
    Q_INVOKABLE bool importPreset(const QUrl& file);
    Q_INVOKABLE bool exportPreset(const QUrl& file);
Q_SIGNALS:
    void changed();
    void geometryChanged();
    void rolesChanged();
    void backdropLuminanceChanged();
    void primaryWallpaperChanged();
    void surfaceTintAppliesChanged();
    void errorChanged();
    void noticeChanged();
    void paletteChanged();

private:
    explicit AppearanceStore(QObject* parent = nullptr);
    // Carries the wallpaper palette and traits that came for the saved
    // wallpaper during a preview into the saved values.
    void keepDerivedForSaved();
    static QVariantMap presetValues(const QString& preset);
    // Reads a settings document into `result` with sanitize(). False when
    // the document is not a settings document.
    static bool readDocument(const QByteArray& bytes, QVariantMap& result, QStringList* dropped = nullptr);
    enum class FileState {
        Missing,
        Read,
        Unreadable, // it exists, but it cannot be opened or it is not a settings document
    };
    static FileState readFile(const QString& path, QVariantMap& result, QStringList* dropped = nullptr,
                              QByteArray* original = nullptr);
    enum class Recovery {
        Clean, // the file was readable at load
        Recovered, // the file was unreadable and is readable or gone now: it is loaded
        Unreadable, // it is still unreadable: the error says so
    };
    // Each public mutator runs this first, so that it builds its change from
    // the values of a file that the user fixed, not from the defaults of the
    // failed load.
    Recovery reloadIfRecovered();
    // The warnings, the notice and the copy of a load that dropped values.
    // It sets the state only: the caller emits noticeChanged.
    void adoptLoad(const QStringList& dropped, const QByteArray& bytes);
    // The file that keeps the notice of the copy for the next start, until
    // the user applies.
    QString noticePath() const;
    void keepNotice() const;
    void restoreNotice();
    // Emits noticeChanged when the notice is not `before`.
    void noticeIfChanged(const QString& before);
    QString unreadableMessage() const;
    bool savePreview(bool clearsNotice);
    bool write(const QVariantMap& values);
    bool writeDocument(const QString& path, const QVariantMap& values);
    void publish(const QVariantMap& values);
    // Computes the values that come from the settings, and tells when each
    // one changes.
    void refreshDerived();
    bool commit(const QVariantMap& values);
    // The reason that validate() refused `values`.
    static QString whyInvalid(const QVariantMap& values);
    bool fail(const QString& error);
    QString m_path;
    QString m_error;
    QVariantMap m_values;
    QVariantMap m_saved;
    QVariantMap m_palette;
    QVariantMap m_roles;
    bool m_light = false;
    double m_backdropLuminance = -1;
    double m_backdropLuminanceLow = -1;
    double m_backdropLuminanceHigh = -1;
    QString m_primaryWallpaper;
    bool m_surfaceTintApplies = false;
    bool m_editing = false;
    // keepDerivedForSaved() carried a value that the file does not hold.
    bool m_derivedUnwritten = false;
    // The file exists but is not a settings document: it is not overwritten.
    bool m_unreadable = false;
    // The keys that took their defaults at load, and the bytes of that file
    // until a copy of them is kept or a save replaces the file.
    QStringList m_dropped;
    QByteArray m_original;
    // The copy that the first write made, for the notice, or why it failed.
    QString m_backup;
    QString m_copyError;
    // The copy was made, and no save has worked since: the notice file waits.
    bool m_noticeUnkept = false;
    std::unique_ptr<QLockFile> m_previewLock;
};
}
