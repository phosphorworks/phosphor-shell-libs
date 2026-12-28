// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "desktopfile.h"
#include "folderscan.h"
#include "systemapps.h"

#include <QByteArray>
#include <QHash>
#include <QList>

#include <atomic>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// What a command of an app takes for `%f`, `%F`, `%u` or `%U`.
enum class DocumentForm : quint8 {
    /// It has none of these codes, or it breaks the rules.
    None,
    /// Only paths of files.
    Path,
    /// Addresses, also those of files.
    Address,
};

/// One `.desktop` file of an application folder.
struct InstalledApp
{
    /// The id of the Desktop Entry Specification, such as "org.example.a.desktop".
    QByteArray id;
    QByteArray path;
    /// Empty for a file that is no app. It still hides an app with the same id
    /// in a less important folder.
    std::optional<AppFile> file;
    DocumentForm form = DocumentForm::None;
};

/// The apps of the application folders.
///
/// It keeps what it read. Each `refresh()` lists the folders and looks at the
/// stamp of each file, and it opens only the files that changed.
class AppCatalog
{
public:
    /// `folders` has the most important one first. It ends early when `cancel`
    /// is true, and the catalog then has no meaning.
    void refresh(const QByteArrayList& folders, const QList<QByteArray>& languages, const std::atomic<bool>& cancel);

    /// The app with this id in the most important folder that has one, or null.
    /// The pointer is good until the next `refresh()`.
    [[nodiscard]] const InstalledApp* find(const QByteArray& id) const;

    /// The apps of each folder in the order of their ids. An id that a more
    /// important folder has is left out.
    [[nodiscard]] const std::vector<std::vector<InstalledApp>>& folders() const
    {
        return m_folders;
    }

private:
    struct Record
    {
        NodeStamp stamp;
        std::optional<AppFile> file;
        DocumentForm form = DocumentForm::None;
    };
    struct Place
    {
        std::size_t folder;
        std::size_t index;
    };

    std::vector<std::vector<InstalledApp>> m_folders;
    QHash<QByteArray, Place> m_places;
    /// The key is the path.
    QHash<QByteArray, Record> m_records;
    QList<QByteArray> m_languages;
};

} // namespace PhosphorServiceFiles
