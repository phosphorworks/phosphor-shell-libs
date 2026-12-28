// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "appchoice.h"

#include "launchplan.h"

#include <QMimeDatabase>
#include <QSet>

#include <algorithm>
#include <iterator>

namespace PhosphorServiceFiles {

namespace {

TypeNames namesOf(const QMimeType& type)
{
    TypeNames names{type.name().toUtf8()};
    const QStringList aliases = type.aliases();
    for (const QString& alias : aliases) {
        names.append(alias.toUtf8());
    }
    return names;
}

/// The apps of a file for the type. An alias counts too.
QByteArrayList idsOf(const QHash<QByteArray, QByteArrayList>& group, const TypeNames& type)
{
    QByteArrayList ids;
    for (const QByteArray& name : type) {
        ids += group.value(name);
    }
    return ids;
}

} // namespace

QList<TypeNames> typesToAsk(const QString& mimeType)
{
    const QMimeDatabase database;
    const QMimeType type = database.mimeTypeForName(mimeType);
    if (!type.isValid()) {
        return {{mimeType.toUtf8()}};
    }
    QList<TypeNames> types{namesOf(type)};
    const QStringList parents = type.allAncestors();
    for (const QString& parent : parents) {
        if (const QMimeType known = database.mimeTypeForName(parent); known.isValid()) {
            types.append(namesOf(known));
        }
    }
    return types;
}

bool AppChoice::isInstalled(const InstalledApp* app) const
{
    return app && app->file && !app->file->isHidden && hasTryExec(*app->file, variables);
}

bool AppChoice::isUsable(const InstalledApp* app) const
{
    return isInstalled(app) && app->form != DocumentForm::None;
}

bool AppChoice::isForThisDesktop(const InstalledApp& app) const
{
    for (const QByteArray& desktop : desktops) {
        if (app.file->onlyShowIn.contains(desktop)) {
            return true;
        }
        if (app.file->notShowIn.contains(desktop)) {
            return false;
        }
    }
    return app.file->onlyShowIn.isEmpty();
}

bool AppChoice::isShown(const InstalledApp& app) const
{
    return !app.file->hasNoDisplay && isForThisDesktop(app);
}

QList<const InstalledApp*> AppChoice::associatedApps(const TypeNames& type) const
{
    QList<const InstalledApp*> apps;
    // The apps that no later folder can add.
    QSet<QByteArray> closed;
    const auto add = [&](const InstalledApp* app) {
        if (app && !closed.contains(app->id) && !apps.contains(app)) {
            apps.append(app);
        }
    };
    for (const MimeAppsLevel& level : files.levels) {
        const QByteArrayList added = idsOf(level.main.added, type);
        for (const QByteArray& id : added) {
            add(catalog.find(id));
        }
        const QByteArrayList removed = idsOf(level.main.removed, type);
        closed.unite(QSet<QByteArray>(removed.cbegin(), removed.cend()));
        if (level.appFolder < 0) {
            continue;
        }
        const std::vector<InstalledApp>& folder = catalog.folders()[std::size_t(level.appFolder)];
        for (const InstalledApp& app : folder) {
            if (app.file && std::ranges::any_of(type, [&app](const QByteArray& name) {
                    return app.file->mimeTypes.contains(name);
                })) {
                add(&app);
            }
        }
        for (const InstalledApp& app : folder) {
            closed.insert(app.id);
        }
    }
    apps.removeIf([this](const InstalledApp* app) {
        return !isUsable(app);
    });
    return apps;
}

QList<const InstalledApp*> AppChoice::namedDefaults(const TypeNames& type) const
{
    QList<const InstalledApp*> apps;
    QSet<QByteArray> removedBefore;
    for (const MimeAppsLevel& level : files.levels) {
        for (const MimeAppsList& list : QList<MimeAppsList>(level.desktops) << level.main) {
            const QByteArrayList ids = idsOf(list.defaults, type);
            for (const QByteArray& id : ids) {
                const InstalledApp* const app = removedBefore.contains(id) ? nullptr : catalog.find(id);
                if (isUsable(app) && !apps.contains(app)) {
                    apps.append(app);
                }
            }
        }
        const QByteArrayList removed = idsOf(level.main.removed, type);
        removedBefore.unite(QSet<QByteArray>(removed.cbegin(), removed.cend()));
    }
    return apps;
}

QList<const InstalledApp*> AppChoice::appsOf(const TypeNames& type) const
{
    QList<const InstalledApp*> apps = associatedApps(type);
    const QList<const InstalledApp*> defaults = namedDefaults(type);
    std::ranges::copy_if(defaults, std::back_inserter(apps), [&apps](const InstalledApp* app) {
        return !apps.contains(app);
    });
    return apps;
}

QList<const InstalledApp*> AppChoice::appsOf(const QList<TypeNames>& types) const
{
    QList<const InstalledApp*> all;
    for (const TypeNames& type : types) {
        const QList<const InstalledApp*> apps = appsOf(type);
        for (const InstalledApp* app : apps) {
            if (!all.contains(app)) {
                all.append(app);
            }
        }
    }
    return all;
}

const InstalledApp* AppChoice::defaultApp(const QList<TypeNames>& types) const
{
    for (const TypeNames& type : types) {
        if (const QList<const InstalledApp*> named = namedDefaults(type); !named.isEmpty()) {
            return named.constFirst();
        }
        const QList<const InstalledApp*> apps = associatedApps(type);
        const auto best = std::ranges::find_if(apps, [this](const InstalledApp* app) {
            return isForThisDesktop(*app);
        });
        if (best != apps.cend()) {
            return *best;
        }
    }
    return nullptr;
}

} // namespace PhosphorServiceFiles
