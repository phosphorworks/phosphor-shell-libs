// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceFiles.h
 * @brief Umbrella header for the PhosphorServiceFiles library.
 *
 * The library reads the desktop folder of the user (`XDG_DESKTOP_DIR`) and
 * follows the changes of other programs. It has no UI, and it writes nothing.
 *
 *   - `DesktopFolderModel`: a sorted `QAbstractListModel` of the folder.
 *   - `FileEntry`: the plain data of one row.
 *   - `displayText()` and `checkFileName()`: file names as text for the user,
 *     and the check of a new name.
 */

#include <PhosphorServiceFiles/DesktopFolderModel.h>
#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/QmlRegistration.h>
