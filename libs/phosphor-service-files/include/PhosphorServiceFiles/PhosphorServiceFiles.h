// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceFiles.h
 * @brief Umbrella header for the PhosphorServiceFiles library.
 *
 * The library reads the desktop folder of the user (`XDG_DESKTOP_DIR`),
 * follows the changes of other programs, and does the file actions of the
 * user. It has no UI.
 *
 *   - `DesktopFolderModel`: a sorted `QAbstractListModel` of the folder.
 *   - `FileActions`: new folder, new text file, rename, link, copy, trash and
 *     undo.
 *   - `FileConflict` and `FileTransferProgress`: the question and the progress of
 *     a copy.
 *   - `FileClipboard`: cut, copy and paste of files.
 *   - `readClipboardFiles()` and `writeClipboardFiles()`: the formats of the
 *     file managers for files on a clipboard.
 *   - `SameDiskFolders`: the folder icons on the disk of the desktop, for a
 *     drag.
 *   - `TemplateList`: the templates of the user, for new files.
 *   - `TrashState`: how many entries the trash has.
 *   - `AppLinks`: the start of the app links that the user allowed, and new
 *     links to apps and to locations.
 *   - `FileOpener`: opens the files with the installed apps, lists these apps,
 *     and changes the default app of a type.
 *   - `FileProperties`: the type, the rights and the size of entries, for a
 *     dialog.
 *   - `FileShare`: lets browsers in a sandbox read the files of a drag.
 *   - `FileEntry`: the plain data of one row.
 *   - `NodeId`: which file a row shows, for the actions.
 *   - `displayText()` and `checkFileName()`: file names as text for the user,
 *     and the check of a new name.
 *   - `isArchiveType()`: the rule which files are archives.
 */

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/ClipboardFiles.h>
#include <PhosphorServiceFiles/DesktopFolderModel.h>
#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileClipboard.h>
#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/FileOpener.h>
#include <PhosphorServiceFiles/FileProperties.h>
#include <PhosphorServiceFiles/FileShare.h>
#include <PhosphorServiceFiles/FileTransfer.h>
#include <PhosphorServiceFiles/FileType.h>
#include <PhosphorServiceFiles/NodeId.h>
#include <PhosphorServiceFiles/QmlRegistration.h>
#include <PhosphorServiceFiles/SameDiskFolders.h>
#include <PhosphorServiceFiles/TemplateList.h>
#include <PhosphorServiceFiles/TrashState.h>
