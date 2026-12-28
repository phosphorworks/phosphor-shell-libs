// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "appcatalog.h"
#include "mimeappsfile.h"

#include <QByteArrayList>
#include <QList>
#include <QProcessEnvironment>
#include <QString>

namespace PhosphorServiceFiles {

/// The type, then each of its parents, the most special one first. A type that
/// the MIME database does not know, such as `x-scheme-handler/https`, has no
/// parent.
[[nodiscard]] QList<TypeNames> typesToAsk(const QString& mimeType);

/// All that the choice of an app needs. The functions read no file but the
/// programs of `TryExec`.
struct AppChoice
{
    const AppCatalog& catalog;
    const MimeAppsFiles& files;
    /// The names of `$XDG_CURRENT_DESKTOP`.
    const QByteArrayList& desktops;
    const QProcessEnvironment& variables;

    /// The app exists, is not `Hidden`, and has the program of its `TryExec`.
    [[nodiscard]] bool isInstalled(const InstalledApp* app) const;
    /// The app is installed and takes documents.
    [[nodiscard]] bool isUsable(const InstalledApp* app) const;
    /// `OnlyShowIn` and `NotShowIn` allow the app in this desktop.
    [[nodiscard]] bool isForThisDesktop(const InstalledApp& app) const;
    /// The app can be in a list for the user.
    [[nodiscard]] bool isShown(const InstalledApp& app) const;

    /// The usable apps that are associated with one type, without its parents,
    /// in the order of the MIME applications specification 1.0.1, section 3.
    [[nodiscard]] QList<const InstalledApp*> associatedApps(const TypeNames& type) const;
    /// The usable apps that a file names as a default of the type, the best one
    /// first. Such an app needs no association, as in KDE and GLib. When a file
    /// with more weight removed the association, the default does not count.
    [[nodiscard]] QList<const InstalledApp*> namedDefaults(const TypeNames& type) const;
    /// The associated apps, and then each other one that is a named default.
    [[nodiscard]] QList<const InstalledApp*> appsOf(const TypeNames& type) const;
    /// The usable apps for the types, each one once.
    [[nodiscard]] QList<const InstalledApp*> appsOf(const QList<TypeNames>& types) const;
    /// The default app, as section 4 says, or null. A file can name an app that
    /// is not for this desktop. Without a file that names one, such an app does
    /// not count.
    [[nodiscard]] const InstalledApp* defaultApp(const QList<TypeNames>& types) const;
};

} // namespace PhosphorServiceFiles
