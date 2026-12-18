// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceNetwork.h
 * @brief Umbrella header for the PhosphorServiceNetwork library.
 *
 * PhosphorServiceNetwork exposes `org.freedesktop.NetworkManager` (system
 * bus) as Qt and QML types for desktop shells. The library has no UI:
 *   - `NetworkStore`: QObject-free store of manager, device, access point,
 *     and saved connection state with generational handles.
 *   - `NetworkHost`: manager state (`connectivity`, `networkingEnabled`,
 *     `wirelessEnabled`) and write operations (`scanWifi()`,
 *     `activateConnection()`, `connectToAccessPoint()`,
 *     `connectToHiddenNetwork()`).
 *   - `NetworkDevice` and `NetworkDeviceModel`: per-device rows and facades.
 *   - `AccessPoint` and `AccessPointModel`: scanned Wi-Fi networks.
 *   - `NetworkConnection` and `NetworkConnectionModel`: saved profiles.
 *
 * Built on the generic `PhosphorDBus::Client` async helper.
 */

#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/AccessPointModel.h>
#include <PhosphorServiceNetwork/NetworkConnection.h>
#include <PhosphorServiceNetwork/NetworkConnectionModel.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkDeviceModel.h>
#include <PhosphorServiceNetwork/NetworkHost.h>
#include <PhosphorServiceNetwork/NetworkStore.h>
#include <PhosphorServiceNetwork/QmlRegistration.h>
