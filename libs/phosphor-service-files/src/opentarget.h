// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <PhosphorServiceFiles/FileOpener.h>

#include <QByteArray>
#include <QList>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

struct OpenProblem
{
    FileOpener::Error error = FileOpener::Error::OtherError;
    /// English, for a log.
    QString reason;
    FileNameError nameError = FileNameError::Empty;
    FolderState folderState = FolderState::Ready;
    /// `FileOpenFailure::mimeType`
    QString mimeType = {};
};

/// What the entry of the folder stands for.
struct OpenTarget
{
    enum class Kind : quint8 {
        /// A file or a folder at `path`.
        Document,
        /// `address`, for the app of its scheme.
        Address,
        /// A `.desktop` file of an app at `path`. Only `AppLinks` decides
        /// whether it may start, or go to another app.
        AppLink,
    };
    Kind kind = Kind::Document;
    QString mimeType;
    /// The absolute path, with the exact bytes.
    QByteArray path;
    /// Only ASCII characters.
    QString address;
};

/// Judges an entry of the open folder. `folderPath` is the path of the folder.
///
/// A file is an app link when its name, its type or its content says so. One
/// that `AppLinks` does not take, because its name does not end with
/// ".desktop" or because its content is damaged, gives `RefusedApp`. The same
/// is true for the target of a location link.
[[nodiscard]] std::expected<OpenTarget, OpenProblem> findOpenTarget(const Descriptor& folder, const QString& folderPath,
                                                                    const QByteArray& fileName,
                                                                    const QList<QByteArray>& languages);

/// An entry to show in a file manager.
struct ShownEntry
{
    /// The absolute path, with the exact bytes.
    QByteArray path;
    /// The folder that has it, in the same way.
    QByteArray folder;
};

/// An entry of the open folder, or with `isForOriginal` the file at the end of its link. Nothing opens the file, so its
/// kind does not count.
[[nodiscard]] std::expected<ShownEntry, OpenProblem> findShownEntry(const Descriptor& folder, const QString& folderPath,
                                                                    const QByteArray& fileName, bool isForOriginal);

/// Judges an address that is in no file. A path or a `file` address gives `RefusedAddress`.
[[nodiscard]] std::expected<OpenTarget, OpenProblem> findAddressTarget(const QString& address);

} // namespace PhosphorServiceFiles
