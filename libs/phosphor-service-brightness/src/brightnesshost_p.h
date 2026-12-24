// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>
#include <PhosphorServiceBrightness/BrightnessStore.h>

#include <QString>

namespace PhosphorServiceBrightness {

class MonitorWorker;

/// Internal observer interface for `BrightnessDeviceModel` instances bound to a
/// `BrightnessHost`. Avoids per-device `QObject::connect` and eager QObject
/// facade materialization.
class BrightnessHostObserver
{
public:
    virtual ~BrightnessHostObserver() = default;
    virtual void onStoreDeviceAdded(BrightnessDeviceHandle handle) = 0;
    virtual void onStoreDeviceRemoved(BrightnessDeviceHandle handle) = 0;
    virtual void onStoreDeviceBrightnessChanged(BrightnessDeviceHandle handle) = 0;
    virtual void onHostDestroyed() = 0;
};

/// Internal bridge used by `BrightnessDevice` facades and `BrightnessDeviceModel`
/// to interact with `BrightnessHost::Private` without widening public headers.
struct BrightnessHostInternal
{
    static bool isTearingDown(const BrightnessHost* host);
    static void addObserver(BrightnessHost* host, BrightnessHostObserver* observer);
    static void removeObserver(BrightnessHost* host, BrightnessHostObserver* observer);
    static BrightnessDevice* ensureFacade(BrightnessHost* host, BrightnessDeviceHandle handle);
    static BrightnessDeviceHandle handleForDevice(const BrightnessHost* host, const BrightnessDevice* device);
    static void setDeviceBrightness(BrightnessHost* host, BrightnessDeviceHandle handle, int value,
                                    const QString* sessionPathOverride);
    /// Take the external monitors from @p worker. The production constructor
    /// passes the shared worker, and a test passes one with a backend of its own.
    static void startMonitors(BrightnessHost* host, MonitorWorker* worker);
    static void refreshDevice(BrightnessHost* host, BrightnessDeviceHandle handle);
    static void applyExternalValue(BrightnessHost* host, BrightnessDeviceHandle handle, int value);
    static BrightnessDevice* createHostFacade(BrightnessHost* host, BrightnessDeviceHandle handle);
    static void detachFacade(BrightnessDevice* device);
    static void emitFacadeBrightnessChanged(BrightnessDevice* device);
    static void emitFacadeWriteFailed(BrightnessDevice* device);
};

} // namespace PhosphorServiceBrightness
