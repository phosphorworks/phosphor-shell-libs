// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

// The QML name of the C++ type of PhosphorShellNotifications. The library has the type and its generated code, and the
// module Phosphor.Notifications only registers it.

#include <PhosphorShellNotifications/NotificationRulesModel.h>

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

struct NotificationRulesModelForeign
{
    Q_GADGET
    QML_FOREIGN(PhosphorShellNotifications::NotificationRulesModel)
    QML_NAMED_ELEMENT(NotificationRulesModel)
};
