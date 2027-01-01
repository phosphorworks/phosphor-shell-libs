// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QSize>
#include <QString>

#include <functional>

namespace PhosphorShellDesktop {

/// The size of a picture, as the picture shows. Most formats have it in their header, and some need the whole file. It
/// is not valid when there is none, when the reader asks for more than `maxBytes` of the file, when the disk does not
/// give all that it asks for, and after `shouldStop` gives true. No other picture of the program waits for the disk of
/// this one.
[[nodiscard]] QSize sizeOfPicture(const QString& path, qint64 maxBytes, const std::function<bool()>& shouldStop);

} // namespace PhosphorShellDesktop
