<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-notifications

The `org.freedesktop.Notifications` (Desktop Notifications Specification 1.3) server for Phosphor-based desktop
shells.

## Responsibility

This library is the notification daemon. It owns the well-known name and answers it. It is not a client of another
daemon. It has no UI. It stores the notifications, manages their lifecycle and gives them to a shell as Qt and QML
types.

- It acquires `org.freedesktop.Notifications` on the session bus. It answers the four methods (`Notify`,
  `CloseNotification`, `GetCapabilities`, `GetServerInformation`) and sends the signals (`NotificationClosed`,
  `ActionInvoked`, `ActivationToken`).
- It owns the notification lifecycle: id allocation, `replaces_id` reuse, expiry for each urgency, user dismissal,
  action invocation and close reasons.
- It decodes the hint set (urgency, category, desktop-entry, image-data / image-path, resident, transient,
  suppress-sound, value) into a typed `Notification`. It shows the live set through a `NotificationModel`.

Toasts, the notification center, rules for each app and markup rendering are not part of this library. A shell
supplies them. `phosphor-shell-notifications` has the notification center, and `phosphor-shell-bar` has the
popup (`ToastDrawerCard`).

## Key types

| Type | Role |
| --- | --- |
| `NotificationStore` | QObject-free state store with a generational slot map (`NotificationHandle`), dense hot/cold arrays, and deterministic expiry queries. |
| `NotificationServer` | Owns the bus name, `NotificationStore`, and one coalesced expiry timer. It is the forwarding target of the `org.freedesktop.Notifications` adaptor. `dismissNotification` and `invokeAction` are `Q_INVOKABLE` for a UI and are never exported on the bus. |
| `Notification` | Thin QObject adapter over one slot in `NotificationStore` (summary, body, actions, urgency, image, hints). Materialized lazily when a QObject consumer binds to it. A `replaces_id` updates the slot in place. |
| `NotificationModel` | `QAbstractListModel` over the live notifications of a server (bind its `server` property). Stores generational handles and reads directly from `NotificationStore`. |

## Use

C++ shell composition root:

```cpp
#include <PhosphorServiceNotifications/QmlRegistration.h>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    PhosphorServiceNotifications::registerQmlTypes();
    // ... load shell.qml
}
```

QML consumer (one toast for each live notification):

```qml
import Phosphor.Service.Notifications 1.0

NotificationServer { id: notifications }
NotificationModel { id: model; server: notifications }

ListView {
    model: model
    delegate: ToastDelegate {
        summary: model.summary
        body: model.body
        critical: model.urgency === Notification.Critical
        onActioned: (key) => notifications.invokeAction(model.id, key, activationToken)
        onDismissed: notifications.dismissNotification(model.id)
    }
}
```

`examples/phosphor-service-notifications-cli` is a command-line demo with the subcommands watch, send, close
and info. It runs as the daemon and logs the notifications that it receives.

## Capabilities

`GetCapabilities` advertises these capabilities:

| Capability | Advertised |
| --- | --- |
| `body` | Yes |
| `actions` | Yes |
| `icon-static` | Yes |
| `persistence` | Yes |
| `body-images` | Yes |
| `inline-reply` | Yes |
| `body-markup` | No. The library has no markup renderer. |

## Tests

Five test binaries cover the store and the D-Bus contract over a private peer bus. They need no session daemon.

| Test | What it covers |
| --- | --- |
| Store harness (`test_store`) | Generational handles, dense swap-and-pop, deterministic batch expiry, pause and replace invariants, two-phase close, and zero steady-state heap allocations. |
| Smoke harness (`test_smoke`) | Id allocation and `replaces_id`, hint decode, the expiry, dismiss and action lifecycle, lazy facade identity, and model add, replace and close under `QAbstractItemModelTester`. |
| QML-engine facade load test (`test_qmlfacade`) | The QML module loads and the types work. |
| Peer-to-peer wire test (`test_wire`) | Real marshalling, including the decode of the `image-data` struct and the rejection of oversized input. |
| Benchmark (`test_benchmark`) | CPU time and heap allocation counts for notify/close churn, in-place replace, pause/resume batches, and model role reads. |

## Design notes

- **Data-oriented core store.** `NotificationStore` holds all live state in a generational slot map (`NotificationHandle`)
  with dense Structure-of-Arrays (SoA) hot/cold tables and a flat ascending-id order index. Hot lifecycle and deadline
  fields stay separate from cold strings, images, and hints.
- **Single coalesced expiry timer.** `NotificationServer` owns one single-shot `QTimer` driven by the earliest active
  deadline in `NotificationStore`, instead of one `QTimer` for each notification.
- **Lazy QObject facades.** `Notification` holds only a generational handle into `NotificationStore` and is created
  only when a consumer connects to `notificationAdded`, calls `notifications()`, or reads `NotificationModel::NotificationRole`.
- **Explicit adaptor, not direct export.** `NotificationsAdaptor` exports the four `org.freedesktop.Notifications`
  methods and records the D-Bus sender for targeted inline replies. All four methods reply synchronously.
- **Name conflict is inert, with opt-in takeover.** Only one process can own the name. When another daemon (such as
  dunst or mako) holds it, the server reports `nameAcquired() == false` and stays inert. `acquireName(true)` (the
  `--replace` of the CLI) takes over an owner that allows replacement. It is never a forced default.
- **Image decode, once.** The `image-data` `(iiibiiay)` hint is demarshalled inline (`QDBusArgument`) into a
  deep-copied `QImage`. If there is no `image-data`, `image-path` loads a file or names an icon-theme icon. This is
  the only `Qt::Gui` use of the library, and it is limited to `QImage`. The raw hint map stays on `Notification` for
  advanced bindings. The `image` property and model role is a `QImage`, not an `Image.source`. To paint it, a QML
  delegate needs a `QQuickImageProvider` keyed on the notification id. A shell toast supplies one.
- **Markup stays raw.** The library stores `body` markup and never renders it.
- **Dependency injection for tests.** `NotificationServer` takes an injectable `(QDBusConnection, serviceName)`. Thus
  the ingest path runs over a private peer bus with no real session daemon and no name conflict. The peer-to-peer
  wire test covers the `image-data` decode, which needs real marshalling.

## Dependencies

- A free `org.freedesktop.Notifications` name on the session bus. If another notification daemon runs, this server
  stays inert. To take over the name, use `--replace`.
- `PhosphorServiceIconTheme` (private link): it resolves an `image-path` that is an icon name.
- Qt6 ≥ 6.6 (Core, Qml, DBus, Gui). The library uses Gui only to decode `QImage`.
