// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "filefacts.h"

#include "nametext.h"

#include <PhosphorServiceFiles/FileType.h>

#include <QMimeDatabase>

#include <sys/stat.h>

namespace PhosphorServiceFiles {

FileFacts factsOf(const QByteArray& folder, const QByteArray& name, const Node& node)
{
    FileFacts facts;
    facts.folder = folder;
    const QByteArray place = folder.sliced(folder.lastIndexOf('/') + 1);
    facts.place = displayText(decodeUtf8(place.isEmpty() ? folder : place));
    facts.modified = node.modified;
    facts.isSymlink = S_ISLNK(node.mode);
    if (S_ISDIR(node.mode)) {
        facts.kind = EntryKind::Folder;
        facts.mimeType = QStringLiteral("inode/directory");
        return facts;
    }
    facts.size = qint64(node.size);
    if (facts.isSymlink) {
        facts.mimeType = QStringLiteral("inode/symlink");
        return facts;
    }
    const QList<QMimeType> types = QMimeDatabase().mimeTypesForFileName(decodeUtf8(name));
    facts.mimeType = types.isEmpty() ? QStringLiteral("application/octet-stream") : types.constFirst().name();
    facts.kind = facts.mimeType.startsWith(QLatin1String("image/")) ? EntryKind::Picture
        : isArchiveType(facts.mimeType)                             ? EntryKind::Archive
                                                                    : EntryKind::File;
    return facts;
}

} // namespace PhosphorServiceFiles
