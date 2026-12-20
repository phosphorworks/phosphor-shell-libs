// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorTheme/phosphortheme_export.h>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>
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
    Q_PROPERTY(QString currentPreset READ currentPreset NOTIFY changed)
    Q_PROPERTY(QVariantMap palette READ palette NOTIFY changed)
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
    /// when it is not known: Phosphor.Design's Theme.backdropLuminance.
    Q_PROPERTY(double backdropLuminance READ backdropLuminance NOTIFY backdropLuminanceChanged)
    /// The wallpaper that the wallpaper palette follows
    /// (WallpaperScheme::primaryWallpaper), or an empty string.
    Q_PROPERTY(QString primaryWallpaper READ primaryWallpaper NOTIFY primaryWallpaperChanged)
    /// The choices of the wallpaperScheme and surfaceTint settings.
    Q_PROPERTY(QStringList wallpaperSchemes READ wallpaperSchemes CONSTANT)
    Q_PROPERTY(QStringList surfaceTints READ surfaceTints CONSTANT)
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
    /// Settings that an earlier version saved, in the current keys. The
    /// accent choice `accentIndex` became the focus choice `focusStop`.
    static QVariantMap upgrade(QVariantMap settings);
    // Cross-process decoration readers use a draft only while its producer
    // holds the preview lock. A crashed editor cannot leave a saved-looking draft.
    static QVariantMap effectiveValues(const QString& path, bool* previewActive = nullptr);
    bool editing() const
    {
        return m_editing;
    }
    /// True when the preview has a change of the user. The wallpaper palette
    /// and traits that the app makes in the background are not one.
    bool dirty() const;
    Q_INVOKABLE bool beginPreview();
    Q_INVOKABLE bool applyPreview();
    Q_INVOKABLE void revertPreview();
    Q_INVOKABLE void endPreview();
    Q_INVOKABLE bool setValues(const QVariantMap& values);
    Q_INVOKABLE bool setWallpaper(const QString& path, const QString& screen, const QString& fit);

    QString currentPreset() const;
    QVariantMap palette() const;
    QVariantMap roles() const;
    bool light() const;
    double backdropLuminance() const;
    QString primaryWallpaper() const;
    static QStringList wallpaperSchemes();
    static QStringList surfaceTints();
    Q_INVOKABLE QVariantMap paletteFor(const QVariantMap& settings) const;
    Q_INVOKABLE bool setValue(const QString& key, const QVariant& value);
    Q_INVOKABLE bool setLibraryPalette(const QString& name, const QVariantMap& tokens);
    bool setColorMode(const QString& mode, bool systemDark);
    bool updateSystemColorScheme(bool dark);
    Q_INVOKABLE bool moveWidget(const QString& id, const QString& region, int index = -1);
    Q_INVOKABLE bool resetBarLayout();
    Q_INVOKABLE bool applyPreset(const QString& preset);
    Q_INVOKABLE bool importPreset(const QUrl& file);
    Q_INVOKABLE bool exportPreset(const QUrl& file);
Q_SIGNALS:
    void changed();
    void geometryChanged();
    void rolesChanged();
    void backdropLuminanceChanged();
    void primaryWallpaperChanged();
    void errorChanged();

private:
    explicit AppearanceStore(QObject* parent = nullptr);
    static QVariantMap presetValues(const QString& preset);
    // Reads a settings document into `result`. A value that is not valid
    // takes its default. False when the document is not a settings document.
    static bool readDocument(const QByteArray& bytes, QVariantMap& result);
    bool write(const QVariantMap& values);
    bool writeDocument(const QString& path, const QVariantMap& values);
    void publish(const QVariantMap& values);
    // Computes the values that come from the settings, and tells when each
    // one changes.
    void refreshDerived();
    bool commit(const QVariantMap& values);
    bool fail(const QString& error);
    QString m_path;
    QString m_error;
    QVariantMap m_values;
    QVariantMap m_saved;
    QVariantMap m_roles;
    bool m_light = false;
    double m_backdropLuminance = -1;
    QString m_primaryWallpaper;
    bool m_editing = false;
    // The file exists but is not a settings document: it is not overwritten.
    bool m_unreadable = false;
    std::unique_ptr<QLockFile> m_previewLock;
};
}
