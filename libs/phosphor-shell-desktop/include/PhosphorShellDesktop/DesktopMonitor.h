// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellDesktop {

/// One monitor and its grid of whole cells. QML gives it as an object, such as
/// `{ identity: "ACME 27 1234", name: "DP-1", columns: 20, rows: 10 }`.
struct DesktopMonitor
{
    Q_GADGET
    QML_VALUE_TYPE(desktopMonitor)
    QML_STRUCTURED_VALUE
    /// What names the monitor itself, such as its maker, model and serial
    /// number. It can be empty.
    Q_PROPERTY(QString identity MEMBER identity)
    /// The name of the connector. No two monitors have the same one.
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(int columns MEMBER columns)
    Q_PROPERTY(int rows MEMBER rows)
    /// The monitor for new files, and for the icons of a monitor that went
    /// away. Without one, the monitor with the first name is the primary one.
    Q_PROPERTY(bool primary MEMBER primary)

public:
    QString identity;
    QString name;
    int columns = 0;
    int rows = 0;
    bool primary = false;

    bool operator==(const DesktopMonitor&) const = default;
};

} // namespace PhosphorShellDesktop
