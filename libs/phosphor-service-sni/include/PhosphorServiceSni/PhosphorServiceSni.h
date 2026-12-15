// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceSni.h
 * @brief Umbrella header for the PhosphorServiceSni library.
 *
 * PhosphorServiceSni implements the `org.kde.StatusNotifierItem` and
 * `org.kde.StatusNotifierWatcher` system-tray protocol plus the
 * `com.canonical.dbusmenu` context-menu model. `SniItemStore`,
 * `DBusMenuStore`, and `TrayPolicyTable` keep core state in QObject-free
 * data-oriented tables behind `StatusNotifierHost`, `StatusNotifierItemModel`,
 * `DBusMenuModel`, and `TrayItems`.
 *
 * Icon resolution + the `image://phosphor-service-icontheme/` provider
 * are provided by the sibling `phosphor-service-icontheme` library.
 */

#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>
#include <PhosphorServiceSni/TrayItems.h>
#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/DBusMenuModel.h>
#include <PhosphorServiceSni/QmlRegistration.h>
