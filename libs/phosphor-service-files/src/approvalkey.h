// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "desktopfile.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

namespace PhosphorServiceFiles {

/// The path of an entry of the folder, with the exact bytes of its name.
[[nodiscard]] QByteArray pathOfEntry(const QString& folder, const QByteArray& fileName);

/// The text for `%k`: the path, or its URL when no text can hold the path.
[[nodiscard]] QString locationOf(const QByteArray& path);

/// The key of the approval of an app link. `app` is what `content` says in the
/// language of the user, and `location` is the text for `%k`.
///
/// The key is the SHA-256 of the content. When a command of the app or of an
/// action uses `%k` or `%c`, the location and the name are parts of the
/// command. The key then covers them too, so another name of the file or
/// another language needs a new approval.
[[nodiscard]] QByteArray approvalKey(QByteArrayView content, const AppFile& app, const QString& location);

} // namespace PhosphorServiceFiles
