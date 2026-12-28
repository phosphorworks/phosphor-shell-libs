// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "appcatalog.h"

#include "filecontent.h"
#include "nametext.h"

#include <PhosphorDesktopLaunch/BusStart.h>
#include <PhosphorDesktopLaunch/ExecLine.h>

#include <algorithm>
#include <map>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The deepest subfolder of an application folder that counts.
constexpr int kMaxDepth = 8;
/// The most entries that one refresh looks at.
constexpr int kMaxEntries = 100'000;

struct Found
{
    int depth = 0;
    QByteArray path;
    struct stat info{};
};

/// An id goes into a list of `mimeapps.list`, so it must be one item there.
bool isAppId(const QByteArray& id)
{
    return id.isValidUtf8() && id.trimmed() == id && std::ranges::none_of(id, [](char c) {
               return uchar(c) < 0x20 || c == 0x7F || c == ';' || c == '\\';
           });
}

class Finder
{
public:
    explicit Finder(const std::atomic<bool>& cancel)
        : m_cancel(cancel)
    {
    }

    /// The files of one application folder, with their ids.
    [[nodiscard]] std::map<QByteArray, Found> list(const QByteArray& path)
    {
        m_found.clear();
        const Descriptor folder(::open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        add(folder, path + '/', {}, 0);
        return std::exchange(m_found, {});
    }

private:
    void add(const Descriptor& folder, const QByteArray& path, const QByteArray& idStart, int depth)
    {
        const Listing listing = folder.isValid() ? openListing(folder.get()) : Listing();
        while (const char* const name = listing && m_left > 0 && !m_cancel ? nextName(listing) : nullptr) {
            --m_left;
            Found found{.depth = depth, .path = path + name};
            if (::fstatat(folder.get(), name, &found.info, 0) != 0) {
                continue;
            }
            if (S_ISDIR(found.info.st_mode)) {
                if (depth < kMaxDepth) {
                    add(Descriptor(::openat(folder.get(), name, O_RDONLY | O_DIRECTORY | O_CLOEXEC)), found.path + '/',
                        idStart + name + '-', depth + 1);
                }
                continue;
            }
            const QByteArray id = idStart + name;
            if (!S_ISREG(found.info.st_mode) || !id.endsWith(".desktop") || !isAppId(id)) {
                continue;
            }
            // "a-b.desktop" and "a/b.desktop" have the same id. The
            // specification leaves it open which one counts.
            const auto [place, isNew] = m_found.try_emplace(id, found);
            if (!isNew && depth < place->second.depth) {
                place->second = found;
            }
        }
    }

    const std::atomic<bool>& m_cancel;
    int m_left = kMaxEntries;
    std::map<QByteArray, Found> m_found;
};

/// An app with no command can open documents over D-Bus.
DocumentForm formOf(const AppFile& file, const QByteArray& path)
{
    using namespace PhosphorDesktopLaunch;
    if (file.exec.isEmpty()) {
        return file.isDBusActivatable && !busNameOf(decodeUtf8(path)).isEmpty() ? DocumentForm::Address
                                                                                : DocumentForm::None;
    }
    switch (execDocuments(file.exec).value_or(ExecDocuments::None)) {
    case ExecDocuments::None:
        break;
    case ExecDocuments::Paths:
        return DocumentForm::Path;
    case ExecDocuments::Urls:
        return DocumentForm::Address;
    }
    return DocumentForm::None;
}

} // namespace

void AppCatalog::refresh(const QByteArrayList& folders, const QList<QByteArray>& languages,
                         const std::atomic<bool>& cancel)
{
    if (languages != m_languages) {
        m_records.clear(); // the names are in the language of the user
        m_languages = languages;
    }
    m_folders.clear();
    m_places.clear();
    QHash<QByteArray, Record> records;
    const qint64 settledBefore = settledTime();
    Finder finder(cancel);
    for (const QByteArray& folder : folders) {
        std::vector<InstalledApp>& apps = m_folders.emplace_back();
        for (const auto& [id, found] : finder.list(folder)) {
            if (cancel) {
                return;
            }
            if (m_places.contains(id)) {
                continue;
            }
            Record record{.stamp = stampOf(found.info), .file = {}};
            const auto known = m_records.constFind(found.path);
            if (known != m_records.cend() && known->stamp == record.stamp) {
                record = *known;
            } else if (const auto file = openToRead(AT_FDCWD, found.path)) {
                record.stamp = stampOfDescriptor(*file);
                if (const auto content = readContent(*file, kMaxDesktopFileBytes, Limit::Refuse)) {
                    if (auto app = parseAppFile(*content, languages)) {
                        record.form = formOf(*app, found.path);
                        record.file = std::move(*app);
                    }
                }
            }
            m_places.insert(id, {.folder = m_folders.size() - 1, .index = apps.size()});
            apps.push_back({.id = id, .path = found.path, .file = record.file, .form = record.form});
            if (record.stamp.changed < settledBefore) {
                records.insert(found.path, std::move(record));
            }
        }
    }
    m_records = std::move(records);
}

const InstalledApp* AppCatalog::find(const QByteArray& id) const
{
    const auto place = m_places.constFind(id);
    return place == m_places.cend() ? nullptr : &m_folders[place->folder][place->index];
}

} // namespace PhosphorServiceFiles
