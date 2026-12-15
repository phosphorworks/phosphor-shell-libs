// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "dbustypes.h"

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>

namespace PhosphorServiceSni {

/// Returns the dbusmenu spec timestamp as 32-bit Unix epoch milliseconds.
uint dbusmenuTimestamp();

/// Unpacks one child variant under a dbusmenu layout struct into a
/// DBusMenuLayoutItem.
DBusMenuLayoutItem unpackLayoutVariant(const QVariant& v);

/// Encodes a QImage as a data:image/png;base64 URL. Returns an empty string
/// when the input image is null.
QString iconToDataUrl(const QImage& img);

/// Resolves a menu row icon from iconName (themed lookup) or iconData (PNG
/// bytes). Caps inline decoding at 4 MiB and 4096 pixels per side.
QImage resolveMenuIcon(const QString& iconName, const QByteArray& iconData, int size, const QStringList& themePaths);

} // namespace PhosphorServiceSni
