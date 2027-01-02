// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QObject>
#include <QString>

namespace PhosphorServiceFiles {

// What a copy, a move, a `pack()` or a `makeFromTemplate()` of `FileActions` tells while it runs, as plain data.

/// One of the two files of a question about a name.
struct PHOSPHORSERVICEFILES_EXPORT FileFacts
{
    Q_GADGET
    Q_PROPERTY(QByteArray folder MEMBER folder)
    Q_PROPERTY(QString place MEMBER place)
    Q_PROPERTY(PhosphorServiceFiles::EntryKind kind MEMBER kind)
    Q_PROPERTY(QString mimeType MEMBER mimeType)
    Q_PROPERTY(bool isSymlink MEMBER isSymlink)
    Q_PROPERTY(qint64 size MEMBER size)
    Q_PROPERTY(qint64 modified MEMBER modified)
    Q_PROPERTY(bool isNewer MEMBER isNewer)

public:
    /// The exact bytes of the path of its folder.
    QByteArray folder;
    /// The name of that folder, safe to show.
    QString place;
    /// `Folder`, `Picture`, `Archive` or `File`, by the name of the file only. A `.desktop`
    /// file and a link are `File`.
    EntryKind kind = EntryKind::File;
    QString mimeType;
    bool isSymlink = false;
    /// In bytes. The size of a folder is 0.
    qint64 size = 0;
    /// In nanoseconds since 1970.
    qint64 modified = 0;
    /// It changed after the other one. When both have the same time, none is
    /// newer.
    bool isNewer = false;

    [[nodiscard]] bool operator==(const FileFacts&) const = default;
};

/// The question what to do with a file whose name is taken.
struct PHOSPHORSERVICEFILES_EXPORT FileConflict
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(quint64 question MEMBER question)
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(QString label MEMBER label)
    Q_PROPERTY(PhosphorServiceFiles::FileFacts existing MEMBER existing)
    Q_PROPERTY(PhosphorServiceFiles::FileFacts incoming MEMBER incoming)
    Q_PROPERTY(quint64 others MEMBER others)
    Q_PROPERTY(bool canReplace MEMBER canReplace)

public:
    /// What the call returned.
    quint64 id = 0;
    /// The number for `FileActions::answer()`. Each question has a new one.
    quint64 question = 0;
    /// The exact bytes of the name that is taken.
    QByteArray fileName;
    /// The name, safe to show.
    QString label;
    /// The file that has the name.
    FileFacts existing;
    /// The file to copy.
    FileFacts incoming;
    /// How many files of the same call come later and have a name that is taken
    /// now.
    quint64 others = 0;
    /// False when the place has no trash, or when its disk has no rename that never
    /// replaces a file. Do not offer "Replace" then, because it only gives a failure.
    /// With true, "Replace" can still fail. `FileActionFailure` then tells where the files
    /// are.
    bool canReplace = false;

    [[nodiscard]] bool operator==(const FileConflict&) const = default;
};

/// How far a copy, a move, a `pack()` or a `makeFromTemplate()` is.
struct PHOSPHORSERVICEFILES_EXPORT FileTransferProgress
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(bool isTotalKnown MEMBER isTotalKnown)
    Q_PROPERTY(quint64 bytesDone MEMBER bytesDone)
    Q_PROPERTY(quint64 bytesTotal MEMBER bytesTotal)
    Q_PROPERTY(quint64 bytesCopied MEMBER bytesCopied)
    Q_PROPERTY(quint64 entriesDone MEMBER entriesDone)
    Q_PROPERTY(quint64 entriesTotal MEMBER entriesTotal)
    Q_PROPERTY(QByteArray fileName MEMBER fileName)
    Q_PROPERTY(QString label MEMBER label)
    Q_PROPERTY(QByteArray firstNewName MEMBER firstNewName)

public:
    /// What the call returned.
    quint64 id = 0;
    /// False while the files are counted, and when some of them cannot be
    /// counted. The totals then have what is known so far.
    bool isTotalKnown = false;
    /// For a bar. The bytes of a skipped or failed entry count as done.
    quint64 bytesDone = 0;
    quint64 bytesTotal = 0;
    /// For a rate. Only the bytes that the work copied, so it never goes back.
    /// Blocks that the disk shares count. A copy does not count the holes of a
    /// file, but `pack()` reads them, so they count there.
    quint64 bytesCopied = 0;
    /// Files, links and folders, also those in a folder. A skipped or failed one
    /// counts as done.
    quint64 entriesDone = 0;
    quint64 entriesTotal = 0;
    /// The exact bytes of the name of the entry that the work is at.
    QByteArray fileName;
    /// The same name, safe to show.
    QString label;
    /// Only for a copy and a move: the exact bytes of the name that the first finished entry has in the target folder.
    /// It can have a number. It is empty until then. An entry that replaced another one does not count, because its
    /// name was there before. When more entries come, a signal tells it at once.
    QByteArray firstNewName;

    [[nodiscard]] bool operator==(const FileTransferProgress&) const = default;
};

} // namespace PhosphorServiceFiles
