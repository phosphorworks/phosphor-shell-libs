// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellDesktop {

/// What an icon stands for. QML reads the values from `IconKind`, such as
/// `IconKind.Folder`.
namespace IconKind {
Q_NAMESPACE
QML_NAMED_ELEMENT(IconKind)

/// The role `kind` of the source model has one of these numbers. The numbers
/// are a contract with the app, so none of them changes. Another number shows
/// as `File`.
enum Kind : quint8 {
    Folder = 0,
    /// It starts an app.
    AppLink = 1,
    /// It opens a location, such as a web page or a server.
    LocationLink = 2,
    /// Only a file of this kind gets a preview.
    Picture = 3,
    File = 4,
    Archive = 5,
    /// The trash of the user. It is not a file of the folder, so it has no
    /// rename. The gap leaves room for more kinds of files.
    Trash = 100,
};
Q_ENUM_NS(Kind)

} // namespace IconKind

} // namespace PhosphorShellDesktop
