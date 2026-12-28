// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace PhosphorShellLauncher {

// One application from a freedesktop .desktop file: the fields the
// launcher needs to list it, match it and start it. Not a general
// key-file reader; the Desktop Entry group only, Type=Application only.
//
// Hand-parsed rather than through QSettings' IniFormat, which mangles
// exactly the parts of the spec a launcher relies on: it splits
// `;`-separated list values, drops localized `Name[de]` keys, and
// unescapes nothing. KService is not a dependency of this tree.
struct PHOSPHORSHELLLAUNCHER_EXPORT DesktopEntry
{
    // The desktop-file id per the spec: the path relative to the
    // applications directory with '/' replaced by '-' and the .desktop
    // suffix removed. "org.mozilla.firefox", "kde4-konsole".
    QString id;
    // Absolute path of the file this came from.
    QString filePath;
    // Name and the optional secondary lines, already localized for the
    // locale the parser was given.
    QString name;
    QString genericName;
    QString comment;
    // Freedesktop icon name, or an absolute path.
    QString icon;
    // The Exec line as written, field codes intact. Empty only for an entry
    // that starts over D-Bus.
    QString exec;
    // Working directory for the process, if the entry asks for one.
    QString path;
    // Optional StartupWMClass for matching Wayland app_id / X11 WM_CLASS.
    QString startupWMClass;
    // Search terms the entry lists beyond its name.
    QStringList keywords;
    QStringList categories;
    // Runs in a terminal (Terminal=true).
    bool terminal = false;
    // NoDisplay / Hidden. Parsed and reported rather than rejected, so a
    // scanner can decide; the default scan drops both.
    bool noDisplay = false;
    bool hidden = false;
    // OnlyShowIn / NotShowIn desktop-environment lists, verbatim.
    QStringList onlyShowIn;
    QStringList notShowIn;
    // The app takes org.freedesktop.Application on the session bus
    // (DBusActivatable=true). It starts so only when it has no Exec.
    bool dbusActivatable = false;

    // The Exec line turned into an argv, per the spec: %c, %i and %k have
    // their values, and the codes for documents are gone, since a launcher
    // passes none. A line that breaks the spec still gives its words, because
    // many installed files have one. The program is as written. Empty when
    // the line names no program.
    [[nodiscard]] QStringList execArgs() const;

    // Whether this entry should be shown on `currentDesktop` (the
    // `:`-separated XDG_CURRENT_DESKTOP list, e.g. {"KDE"}). Applies
    // OnlyShowIn then NotShowIn per the spec. An empty currentDesktop
    // shows everything that has no OnlyShowIn.
    [[nodiscard]] bool showsOn(const QStringList& currentDesktop) const;

    // Parse one file. `locale` picks the localized Name/GenericName/Comment
    // per the spec's fallback order ("de_DE" → "de" → unlocalized); pass
    // an empty locale for the unlocalized strings. Returns nullopt for a
    // file that is unreadable, has no [Desktop Entry] group, is not
    // Type=Application, has no Name, or names a TryExec that cannot be
    // found on PATH (the spec's "treat as if it did not exist"). The same is
    // true for a file with no Exec, unless it is DBusActivatable and its name
    // is a valid D-Bus name.
    ///
    /// `id` is the entry id to stamp on the result. The DEFAULT derives one
    /// from the file's own name alone, which is NOT what a scan produces: the
    /// scanner folds a vendor subdirectory into the id with a hyphen
    /// ("kde4/foo.desktop" becomes "kde4-foo"), because that is what makes an
    /// id unique across a whole applications tree. A caller parsing one file
    /// out of context gets the simpler form, which is right for that use and
    /// will not match the same file's id from a scan.
    [[nodiscard]] static std::optional<DesktopEntry> parse(const QString& filePath, const QString& locale,
                                                           const QString& id = QString());
};

// Enumerates the applications a launcher should offer.
class PHOSPHORSHELLLAUNCHER_EXPORT DesktopEntryScanner
{
public:
    // Static-only. Instantiating it would suggest there is per-scanner
    // state, and there is none.
    DesktopEntryScanner() = delete;

    // The applications directories in precedence order: the user's own
    // first, then each XDG_DATA_DIRS entry. What QStandardPaths reports
    // for ApplicationsLocation.
    [[nodiscard]] static QStringList defaultDirectories();

    // Scan `directories` in order. The first directory to define an id
    // wins and later definitions of the same id are ignored, which is how
    // a user's ~/.local/share/applications override shadows a system
    // entry. Subdirectories are walked and folded into the id with '-'.
    //
    // Entries with NoDisplay or Hidden, and entries whose OnlyShowIn /
    // NotShowIn exclude `currentDesktop`, are dropped. Files that fail to
    // parse are skipped silently; a launcher should not refuse to list
    // anything because one packager's file is malformed.
    [[nodiscard]] static QList<DesktopEntry> scan(const QStringList& directories, const QString& locale,
                                                  const QStringList& currentDesktop);
};

} // namespace PhosphorShellLauncher
