// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceBluetooth.h
 * @brief Umbrella header for the PhosphorServiceBluetooth library.
 *
 * Exposes BlueZ (`org.bluez`) adapters, devices, and the pairing agent
 * (`org.bluez.Agent1`) as Qt/QML types backed by the QObject-free
 * `BluetoothStore`. This library has no UI.
 *
 * Shells consume:
 *   - `BluetoothHost`: enumerates adapters and devices, exposes `store()`,
 *     and registers the pairing agent.
 *   - `BluetoothStore`: read-only data-oriented adapter and device tables.
 *   - `BluetoothAdapter` and `BluetoothAdapterModel`: per-adapter state and
 *     write surface.
 *   - `BluetoothDevice` and `BluetoothDeviceModel`: per-device state and
 *     write surface.
 */

#include <PhosphorServiceBluetooth/BluetoothAdapter.h>
#include <PhosphorServiceBluetooth/BluetoothAdapterModel.h>
#include <PhosphorServiceBluetooth/BluetoothAgent.h>
#include <PhosphorServiceBluetooth/BluetoothDevice.h>
#include <PhosphorServiceBluetooth/BluetoothDeviceModel.h>
#include <PhosphorServiceBluetooth/BluetoothHost.h>
#include <PhosphorServiceBluetooth/BluetoothStore.h>
#include <PhosphorServiceBluetooth/QmlRegistration.h>
