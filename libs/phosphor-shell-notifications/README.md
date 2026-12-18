<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# PhosphorShellNotifications

The `Phosphor.Notifications` notification framework: the transient notification popups, inbox center, and per-app
rules editor that a shell displays when an app posts a notification. It combines QML surfaces with the C++
`NotificationRulesModel` store, themed through [`phosphor-theme`](../phosphor-theme/README.md) and built on
`phosphor-components` (`Phosphor.Design`) and [`phosphor-shell-widgets`](../phosphor-shell-widgets/README.md).

## Responsibility

The framework owns the lifecycle and layout of toasts:

- It stacks toasts at the top edge of the screen (newest on top), or anchors them to the window that they concern.
- It shows up to `maxVisible` toasts at once in the screen stack, and queues the rest.
- It dismisses each toast automatically after a timeout. The timeout starts again when the pointer leaves.
- It animates the entry, the exit and the reflow.
- It gives a seam where a rules service can suppress toasts or change their timing.

The framework owns presentation, queueing and timing only. Notification *ingest* (the
`org.freedesktop.Notifications` server) is a separate concern. The host feeds toasts in with calls to `show()`. The
toast demo connects `phosphor-service-notifications` to that call.

## Key types

| Component | Role |
| --- | --- |
| `ToastHost` | The toast stack: screen-edge placement, a queue beyond `maxVisible`, dismiss and promote, reveal transitions, and a rules seam per app. |
| `Toast` | One toast card: optional image, app name, summary, body, close button, urgency accent, and auto-dismiss that pauses on hover. |
| `NotificationCenter` | The inbox drawer: Do Not Disturb toggle, unread filter, grouped history, undo clear, and a sub-view toggle to `NotificationRulesPanel`. |
| `NotificationRulesModel` | C++ list model and JSON store for per-app popup suppression and popup duration. Implements `ToastHost.rules.evaluate(toast)` and collects recent apps. |
| `NotificationRulesPanel` | Rules editor for each app: quick silent switch, inline delivery and duration controls, recent-app picker, and custom desktop ID entry. |

## Use

```qml
import Phosphor.Notifications

ToastHost {
    id: toasts
    anchors.fill: parent
    maxVisible: 4
    rules: dndRules   // optional, see below
}

// when a notification arrives:
toasts.show({
    appName: "Mail",
    summary: "New message",
    body: "From <b>Ada</b>",          // StyledText markup
    imageSource: "file:///.../avatar.png",
    urgency: 1,                        // 0 low, 1 normal, 2 critical
    timeout: 5000                      // 0 = sticky
})
```

`show()` returns the toast id, or `-1` if a rule suppressed the toast. `dismiss(id)` dismisses one toast. `clear()`
removes all toasts, for example before a session lock. `toastDismissed(id)` fires each time a toast leaves, if it
was visible or still in the queue.

## Tests

A QtQuickTest suite tests `ToastHost`, `Toast`, `NotificationCard`, `NotificationCenter`, and `NotificationRulesPanel`. A C++ QtTest suite (`test_notificationrules`) tests `NotificationRulesModel` matching, CRUD operations, recent-app collection, and atomic JSON persistence. The acceptance demo is `../../examples/phosphor-toast-demo/`. `phosphor-service-notifications` feeds it, so `notify-send` shows a toast.

## Design notes

- **Queue, do not flood.** The host shows at most `maxVisible` toasts. The rest wait in the queue and move up when
  a slot is free. The newest toast is on top.
- **Pause on hover.** Each `Toast` owns its auto-dismiss timer. The timer stops while the pointer is over the toast,
  so a toast that you read stays open.
- **Motion through the view.** `ToastHost` uses a `ListView`. Its `add` / `remove` / `displaced` transitions draw
  the band out and back and reflow the stack, all with the Motion tokens of `phosphor-theme`. Nothing slides in from
  the side.
- **Rich text and image.** `Toast.body` is `StyledText` (the body markup subset of freedesktop notifications).
  If `imageSource` is set, the toast shows an image or avatar.
- **Seam for rules for each app.** Assign `ToastHost.rules`, an object that has
  `evaluate(toast) -> { suppress: bool, timeout: int } | null`. ToastHost calls it before it shows each toast.
  `suppress` drops the toast, and `timeout` replaces the auto-dismiss time. A rules editor connects to this seam
  without a change to ToastHost.

## Dependencies

- Qt6 ≥ 6.11 Core, Gui, Qml, Quick, `QuickShapes` (`Qt6::QuickShapes`), and `QuickControls2` (`Qt6::QuickControls2`).
- `phosphor-components` (`Phosphor.Design`) for the rules editor primitives, icons, and tokens.
- `phosphor-theme` (`Phosphor.Theme`) for the theme tokens, Motion, and `StateLayer`.
- `phosphor-shell-widgets` (`Phosphor.Widgets`) for `ShellSurface`, `ShellButton`, `ShellIcon`, and `DecorationSlot`.
- In-tree and installed builds link the static QML plugins through the `PhosphorShellNotifications` CMake package.
