// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QString>
#include <QStringList>

#include <expected>

class QObject;

namespace PhosphorDesktopLaunch {

/// The D-Bus name of an app, which is the name of its `.desktop` file. Empty
/// when it is no valid name.
[[nodiscard]] QString busNameOf(const QString& filePath);

/// True when the app runs, or when the session bus can start it. It waits for
/// the bus, so it is not for the thread of an interface.
[[nodiscard]] bool isOnTheBus(const QString& name);

/// Asks the app on the session bus to show itself. The bus starts it when it
/// does not run. The error is an English reason.
///
/// The answer comes when the app runs, so nothing waits for it, and an error in
/// it goes to the log. `owner` lives in the thread of the caller, and holds the
/// call until then.
[[nodiscard]] std::expected<void, QString> activateOverBus(const QString& name, const QString& activationToken,
                                                           QObject* owner);

/// As `activateOverBus()`, but the app opens the documents. They are URLs, also
/// those of files.
[[nodiscard]] std::expected<void, QString> openOverBus(const QString& name, const QStringList& documents,
                                                       const QString& activationToken, QObject* owner);

} // namespace PhosphorDesktopLaunch
