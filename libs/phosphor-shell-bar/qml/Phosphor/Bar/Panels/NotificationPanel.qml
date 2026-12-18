// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
import Phosphor.Notifications

NotificationCenter {
    backend: NotificationRegistry
    rulesModel: typeof NotificationRulesRegistry !== "undefined" ? NotificationRulesRegistry : null
}
