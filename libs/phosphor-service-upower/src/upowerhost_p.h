// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceUPower/UPowerDevice.h>
#include <PhosphorServiceUPower/UPowerHost.h>
#include <PhosphorServiceUPower/UPowerStore.h>

namespace PhosphorServiceUPower {

/// Internal observer interface for `UPowerDeviceModel` instances bound to a
/// `UPowerHost`. Avoids per-device `QObject::connect` and eager `UPowerDevice`
/// QObject creation.
class UPowerHostObserver
{
public:
    virtual ~UPowerHostObserver() = default;
    virtual void onStoreDeviceAdded(UPowerDeviceHandle handle) = 0;
    virtual void onStoreDeviceRemoved(UPowerDeviceHandle handle) = 0;
    virtual void onStoreDeviceChanged(UPowerDeviceHandle handle, UPowerDeviceChangeMask changes) = 0;
    virtual void onHostDestroyed() = 0;
};

/// Internal bridge between `UPowerHost`, `UPowerDevice` facades, and
/// `UPowerDeviceModel`.
struct UPowerHostInternal
{
    static bool isTearingDown(const UPowerHost* host);
    static void addObserver(UPowerHost* host, UPowerHostObserver* observer);
    static void removeObserver(UPowerHost* host, UPowerHostObserver* observer);
    static UPowerDevice* ensureFacade(UPowerHost* host, UPowerDeviceHandle handle);
    static UPowerDeviceHandle handleForDevice(const UPowerHost* host, const UPowerDevice* device);
    static UPowerDevice* createHostFacade(UPowerHost* host, UPowerDeviceHandle handle);
    static void detachFacade(UPowerDevice* device, const UPowerDeviceHot* hotSnapshot = nullptr,
                             const UPowerDeviceCold* coldSnapshot = nullptr);
    static void emitFacadeChanges(UPowerDevice* device, UPowerDeviceChangeMask changes);
};

} // namespace PhosphorServiceUPower
