<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-brightness

This library gives Phosphor-based desktop shells the brightness of display backlights, keyboard backlights and
external monitors.

## Responsibility

The library exposes the backlights that have a brightness control as Qt and QML types. These are display panels
under `/sys/class/backlight`, keyboard backlights under `/sys/class/leds`, and external monitors over DDC/CI. It has
no UI. The shell decides how to show a brightness slider or an OSD.

For internal panels and keyboard backlights, the library reads from sysfs. A file watcher tracks external changes.
The library writes through logind's `org.freedesktop.login1.Session.SetBrightness`, so it needs no root and no udev
rule. The library shows only display and keyboard backlights. It skips the other `/sys/class/leds` entries
(capslock, power, RGB and trigger indicators), because they are not brightness controls.

External monitors have no `/sys/class/backlight` entry. The library reads them over DDC/CI on I2C, as a second
source in the same host, next to the sysfs devices. This source is optional at compile time (see "Design notes").

## Key types

| Type | Role |
| --- | --- |
| `BrightnessStore` | QObject-free, D-Bus-free generational slot map with dense hot and cold arrays for brightness devices and zero-allocation sysfs integer reads. `BrightnessHost::store()` exposes read-only access. |
| `BrightnessDevice` | One backlight or external monitor facade. `id` is a stable unique key: the sysfs name for a backlight, the I2C bus (for example `i2c-7`) for an external display. `name` is for people and is not unique: identical monitors share it. Also `handle()`, `kind` (Display / Keyboard / ExternalDisplay), `brightness`, `maxBrightness`, `percentage`. `setBrightness()` and `setPercentage()` write through logind for a sysfs device, and go to the DDC worker for an external display. They do not wait for the answer. `writeFailed()` tells that the device did not confirm the value. |
| `BrightnessHost` | Finds the brightness devices under a sysfs root, tracks them with one shared file watcher, and resolves the logind session for sysfs writes. When built with libddcutil, it also finds external monitors over DDC/CI. Materializes `BrightnessDevice` facades lazily on demand. |
| `BrightnessDeviceModel` | `QAbstractListModel` over the devices of the host. Reads store-backed rows directly from `BrightnessStore` through generational handles and caches `roleNames()`. Roles `device`, `id`, `name`, `kind`, `brightness`, `maxBrightness`, `percentage`. |

## Use

In the C++ composition root of the shell:

```cpp
#include <PhosphorServiceBrightness/QmlRegistration.h>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    PhosphorServiceBrightness::registerQmlTypes();
    // ... load shell.qml
}
```

A QML consumer with one brightness slider for each device:

```qml
import Phosphor.Service.Brightness 1.0

BrightnessHost { id: bright }
BrightnessDeviceModel { id: devices; host: bright }

Repeater {
    model: devices
    delegate: Slider {
        from: 0; to: maxBrightness; value: brightness
        onMoved: device.setBrightness(value)
    }
}
```

## Tests and demo

| Item | What it covers |
| --- | --- |
| `test_phosphorservicebrightness_smoke` | Enumeration, the `kbd_backlight` filter, percentage math, divide-by-zero safety, live watcher updates, model roles, async add and remove, and host destruction. Also exercises the logind write path and `ExternalDisplay` routing against a fake sysfs tree and a fake logind over the session bus. |
| `test_phosphorservicebrightness_store` | Generational handles, dense order preservation, symlink-aware sysfs enumeration, stack integer parsing, zero-allocation steady-state refreshes and model scans, and reentrant teardown safety. |
| `test_phosphorservicebrightness_benchmark` | CPU and allocation benchmarks for sysfs enumeration, sysfs refresh bursts, model scans, and external display read-back bursts. |
| `test_phosphorservicebrightness_monitorworker` | The worker of the external monitors with a fake backend: calls that hang, the search after a change of the screens, monitors that come, go or answer late, and the end of the application. Opens no real monitor. |
| `examples/phosphor-service-brightness-cli` | A command-line demo with the commands list, get and set. The live DDC/CI worker needs hardware, so this CLI checks it against real monitors. |

## Design notes

- **sysfs read, logind write.** The current value comes from the sysfs `brightness` attribute, and the range from
  `max_brightness`. A write goes through logind `Session.SetBrightness(subsystem, name, value)` with the matching
  subsystem: `backlight` for a display, `leds` for a keyboard. Thus the library needs no root and no udev rules. If
  no logind session is bound, a write does nothing and the library is read-only.
- **No optimistic writes.** `setBrightness` / `setPercentage` send the logind call. The file watcher then reads the
  applied value. The cached `brightness` and its NOTIFY change only after sysfs changes. External displays work the
  same way: the write goes to the DDC worker, and the cached value changes only when the worker reads it back.
- **External displays (DDC/CI), optional.** When the build finds `libddcutil` (ddcutil 2.x, through pkg-config), the
  host also finds external monitors over DDC/CI on I2C (VCP feature `0x10`). It shows them as `ExternalDisplay`
  devices. Without the dependency, the library builds the same way and shows no external displays. The sysfs and
  logind path does not change.
- **DDC/CI runs on one worker thread.** libddcutil I2C calls block and are slow, and a call can hang. Enumeration and
  get/set therefore run on a worker `QThread`, which sends results back through queued signals. All hosts of a process
  share this thread, and it lives until the process ends. A host never waits for it. When a host goes away, a
  brightness that it asked for before still reaches the monitor. Only the end of the application drops a request that
  still waits.
- **One initialization for each process.** The state of libddcutil belongs to the process, so the worker initializes it
  one time. While the process can open none of the I2C devices of the monitors, the worker does not start libddcutil. It
  tries again when a new host opens or the screens change. A start of libddcutil that failed is not repeated, for
  example when the process has access to only some of the monitor buses. After most failures, each new try of ddcutil 3
  would start one more watch thread on the same bus connection, and libddcutil has no function that ends it. The process
  then shows no external displays until it starts again.
- **A new search when the screens change.** The worker searches for the monitors again 1 s after the last
  `QGuiApplication::screenAdded` or `screenRemoved`. It also does so when a new host opens, if the connected outputs in
  `/sys/class/drm` or the I2C devices changed, or if a monitor that answered before is silent. After such a change, the
  worker searches at most 2 more times for a monitor that does not answer yet. A start for a new host has no retry. The
  host removes a monitor that is gone and sends `deviceRemoved`. A monitor that is connected but does not answer stays.
  Each new host makes the worker read the brightness of the monitors again.
- **The end of the application.** The worker gets 1 s to end a monitor call, and 10 s to end a search. libddcutil cannot
  cancel a search, and its exit handler waits until the search ends. Thus a search that hangs also holds the exit of
  the process. ddcutil 2.1.0 and 2.1.1 end the process in a second search, so the worker makes none with them.
- **DDC/CI access and refresh.** DDC/CI has no change notification, and logind does not mediate it. External
  displays therefore need `/dev/i2c-*` access (the `i2c` group and a udev rule), and the library polls them instead
  of watching them. Without I2C access, the library shows no external displays.
- **Brightness only, not LEDs.** The library covers display backlights and the `kbd_backlight` entries under
  `/sys/class/leds`. It skips every other LED (indicator, RGB, trigger). A general LED control is a different
  concern.
- **Divide-by-zero safe.** If a device has a `max_brightness` of 0 or none, the library shows a 0 percentage and
  ignores writes. It does not crash.
- **Injectable for testing.** The constructor takes the sysfs root and the `(connection, service, sessionPath)`.
  Thus tests run the full read and write path against a fake sysfs tree and a fake logind, with no root and no
  daemon.

## Dependencies

- Linux sysfs (`/sys/class/backlight`, `/sys/class/leds`).
- A running `org.freedesktop.login1` (logind) on the system bus, for the sysfs write path. Without it the library
  loads read-only and inert.
- `PhosphorDBus` (private link: the logind `SetBrightness` call).
- Qt6 ≥ 6.11 (Core, Qml, DBus). No QtGui.
- `libddcutil` (ddcutil 2.x), optional. If present, it enables the brightness of external monitors (DDC/CI). If
  absent, the build does not change.
