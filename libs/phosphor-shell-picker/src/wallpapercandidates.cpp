// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellPicker/WallpaperCandidates.h>

#include "pickercore.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSet>
#include <QStandardPaths>
#include <QVariantMap>

#include <utility>

Q_LOGGING_CATEGORY(lcCandidates, "phosphorshellpicker.candidates")

namespace PhosphorShellPicker {

namespace {

QString canonicalOrAbsolute(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

QVariantMap toMap(const Candidate& candidate)
{
    return {
        {QStringLiteral("path"), candidate.path},
        {QStringLiteral("name"), candidate.name},
        {QStringLiteral("source"), candidate.source},
    };
}

} // namespace

WallpaperCandidates::WallpaperCandidates(QObject* parent)
    : QObject(parent)
    , m_directories(defaultDirectories())
{
}

WallpaperCandidates::~WallpaperCandidates() = default;

QStringList WallpaperCandidates::directories() const
{
    return m_directories;
}

void WallpaperCandidates::setDirectories(const QStringList& directories)
{
    if (m_directories == directories) {
        return;
    }
    m_directories = directories;
    Q_EMIT directoriesChanged();
}

QString WallpaperCandidates::currentPath() const
{
    return m_currentPath;
}

void WallpaperCandidates::setCurrentPath(const QString& path)
{
    if (m_currentPath == path) {
        return;
    }
    m_currentPath = path;
    Q_EMIT currentPathChanged();
}

QVariantList WallpaperCandidates::candidates() const
{
    // Built once per scan, not once per read. This is bound as a ListView
    // model and indexed from QML (`model[currentIndex].path`), so every read
    // rebuilt a QVariantMap for every wallpaper on disk, up to the 2000-entry
    // cap. The cache is dropped wherever m_candidates changes.
    if (!m_candidatesCacheValid) {
        m_candidatesCache.clear();
        m_candidatesCache.reserve(m_candidates.size());
        for (const Candidate& candidate : m_candidates) {
            m_candidatesCache.append(toMap(candidate));
        }
        m_candidatesCacheValid = true;
    }
    return m_candidatesCache;
}

int WallpaperCandidates::count() const
{
    return static_cast<int>(m_candidates.size());
}

QStringList WallpaperCandidates::defaultDirectories()
{
    // locateAll returns only directories that exist, user location first,
    // then each $XDG_DATA_DIRS entry in order.
    return QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers"),
                                     QStandardPaths::LocateDirectory);
}

bool WallpaperCandidates::isImageFile(const QString& fileName)
{
    return PickerCore::isImageFileName(fileName);
}

bool WallpaperCandidates::isUsableImage(const QFileInfo& entry)
{
    // QDir::Files admits any non-directory, including fifos, sockets and
    // device nodes. A fifo named `x.png` would reach the QML Image and block
    // its decode on open, hanging the strip. isFile() resolves symlinks and
    // is true only for a regular file.
    return entry.isFile() && PickerCore::isImageFileName(entry.fileName());
}

QList<Candidate> WallpaperCandidates::scanDirectory(const QString& directory)
{
    QList<Candidate> result;
    const QDir dir(directory);
    if (!dir.exists()) {
        return result;
    }
    const QFileInfoList entries = PickerCore::byName(dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Unsorted));
    for (const QFileInfo& entry : entries) {
        if (!isUsableImage(entry)) {
            continue;
        }
        result.append({entry.absoluteFilePath(), entry.completeBaseName(), QStringLiteral("file")});
        // The scan is synchronous and on the GUI thread, and every candidate
        // becomes a QVariantMap the strip reads. A picture folder configured
        // as a wallpaper root would otherwise stall the shell on open.
        if (result.size() >= MaxCandidatesPerDirectory) {
            qCWarning(lcCandidates) << "wallpaper scan of" << directory << "stopped at" << MaxCandidatesPerDirectory
                                    << "entries";
            break;
        }
    }
    return result;
}

void WallpaperCandidates::rescan()
{
    QList<Candidate> scanned;
    QSet<QString> seen;
    const auto add = [&scanned, &seen](Candidate candidate) {
        const QString key = canonicalOrAbsolute(candidate.path);
        if (seen.contains(key)) {
            return;
        }
        seen.insert(key);
        scanned.append(std::move(candidate));
    };

    if (!m_currentPath.isEmpty() && QFileInfo::exists(m_currentPath)) {
        add({m_currentPath, QFileInfo(m_currentPath).completeBaseName(), QStringLiteral("current")});
    }
    for (const QString& directory : std::as_const(m_directories)) {
        QList<Candidate> found = scanDirectory(directory);
        scanned.reserve(scanned.size() + found.size());
        seen.reserve(seen.size() + found.size());
        for (Candidate& candidate : found) {
            add(std::move(candidate));
        }
    }

    if (scanned == m_candidates) {
        return;
    }
    m_candidates = std::move(scanned);
    m_candidatesCache.clear();
    m_candidatesCacheValid = false;
    Q_EMIT candidatesChanged();
}

} // namespace PhosphorShellPicker
