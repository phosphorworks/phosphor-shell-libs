// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QStringView>

namespace PhosphorServiceFiles {

/// True when `mimeType` is the type of an archive, such as `application/zip`. It is the rule for
/// `EntryKind::Archive`. The name must be that of the type, as `QMimeType::name()` gives it, and not
/// an alias. The parents of a type do not count, because a document or a package for an app can have
/// `application/zip` as a parent. A single compressed file, such as `a.txt.gz`, is no archive.
[[nodiscard]] PHOSPHORSERVICEFILES_EXPORT bool isArchiveType(QStringView mimeType);

} // namespace PhosphorServiceFiles
