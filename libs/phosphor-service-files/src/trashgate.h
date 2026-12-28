// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "descriptor.h"

#include <QByteArray>

#include <expected>

/// The one place through which each path of a trash goes. No other code of the
/// library opens or makes a folder of a trash by its path.
///
/// Emptying a trash cannot be undone, so a test must never reach the trash of
/// the user. The tests set `PHOSPHOR_SERVICE_FILES_TEST_ROOT`. While it is
/// set, a path or an open folder outside of that folder ends the program with
/// SIGABRT, before a file changes. The variable can only forbid. It never
/// opens another folder. The list of the disks is then a file in that folder.
namespace PhosphorServiceFiles::TrashGate {

/// The folder of the test, or empty when no test runs.
[[nodiscard]] QByteArray testRoot();

/// Ends a test when the path, as text, is not in its folder.
void check(const QByteArray& path);
/// Ends a test when the open folder is not in its folder, also when a link led
/// there.
void check(const Descriptor& folder);

/// Opens a folder by its absolute path. Links in the path are followed. The
/// error is an `errno` value.
[[nodiscard]] std::expected<Descriptor, int> openPath(const QByteArray& path);
/// Opens a folder in an open one. A link is no folder.
[[nodiscard]] std::expected<Descriptor, int> openIn(const Descriptor& parent, const QByteArray& name);
/// Makes a folder that only the user can read. It is no error when the name is
/// taken.
[[nodiscard]] std::expected<void, int> makeIn(const Descriptor& parent, const QByteArray& name);

} // namespace PhosphorServiceFiles::TrashGate
