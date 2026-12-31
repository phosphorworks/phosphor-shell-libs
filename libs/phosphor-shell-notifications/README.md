<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# PhosphorShellNotifications

The `Phosphor.Notifications` notification framework: the notification center and the rules editor for each app. It
combines QML surfaces with the shared library `PhosphorShellNotifications`, which has the C++ `NotificationRulesModel`
store. The surfaces are themed through [`phosphor-theme`](../phosphor-theme/README.md) and built on
`phosphor-components` (`Phosphor.Design`) and [`phosphor-shell-widgets`](../phosphor-shell-widgets/README.md).

## Responsibility

The framework owns the presentation of the notifications that the user did not close:

- It shows the history as one stack for each app, with an undo for Clear. A notification has no read state here: when the
  center shows, it calls `markAllRead()` of the backend.
- It opens a card to its full text, its picture, its buttons and its reply field.
- It holds the rules for each app: no popup, or a popup with a different time.

The popup of a new notification is `ToastDrawerCard` of `phosphor-shell-bar`, in
the drawer of the bar. Notification *ingest* (the `org.freedesktop.Notifications` server) is a separate concern. The
host gives a `backend` object to the center.

## Key types

| Component | Role |
| --- | --- |
| `NotificationCenter` | The inbox drawer: the stacks of cards, clear and undo, and a button that opens `NotificationRulesPanel`. |
| `NotificationCard` | One notification of the inbox: icon, title, text, time, picture, actions and reply. |
| `NotificationRulesModel` | C++ list model and JSON store for per-app popup suppression and popup duration. `evaluate(notification)` gives the rule, and the model collects recent apps. With `followFile()`, it takes the edits of the user in the file, and `fileMistake` has the text for each save with a mistake. `setFileHeld(true)` makes the edits wait. |
| `NotificationRulesPanel` | Rules editor for each app: quick silent switch, inline delivery and duration controls, recent-app picker, and custom desktop ID entry. |

## Use

```qml
import Phosphor.Notifications

NotificationRulesModel {
    id: rules
    stateFilePath: root.rulesFile
}

// Before the host shows the popup of a notification:
const rule = rules.evaluate({ desktopEntry: "org.example.Mail", appName: "Mail" });
if (!rule.suppress)
    showPopup(rule.timeout ?? -1);   // -1 = the default time, 0 = the popup stays
```

`evaluate()` returns an empty object when no rule fits.

## Tests

A QtQuickTest suite tests `NotificationCard`, `NotificationCenter` and `NotificationRulesPanel`. A C++ QtTest suite
(`test_notificationrules`) tests `NotificationRulesModel` matching, CRUD operations, recent-app collection, and atomic
JSON persistence. The demo `../../examples/phosphor-toast-demo/` uses the rules with the popup of the bar.
`phosphor-service-notifications` feeds it, so `notify-send` shows a popup.

## Design notes

- **Pause while you read.** A card with the pointer or the focus asks the backend to pause the expiry. The pause has
  the holder key `center`, so it does not end the pause of a popup. An open reply has a pause with the key `reply`.
- **An open reply keeps its place.** No new card comes above a card with an open reply, and no closed stack takes it in.
  The usual order comes back when the field closes. The center holds the texts by the ID of the message, and only while
  the center exists.
- **Hidden previews hide everything.** With `previews: false`, a card shows the app only. It also closes an open reply.

## Dependencies

- Qt6 ≥ 6.11 Core, Gui, Qml, Quick, `QuickShapes` (`Qt6::QuickShapes`), and `QuickControls2` (`Qt6::QuickControls2`).
- `phosphor-components` (`Phosphor.Design`) for the rules editor primitives, icons, and tokens.
- `phosphor-fsloader` for the watch of the rules file and the texts of its mistakes.
- `phosphor-theme` (`Phosphor.Theme`) for the appearance and the theme tokens.
- `phosphor-shell-widgets` (`Phosphor.Widgets`) for `ShellSurface`, `ShellIcon` and `RoundClip`.
- The shared library links only Qt6 Core and `phosphor-fsloader`. A program that needs the rules and no surface links
  `PhosphorShellNotifications::PhosphorShellNotifications`.
- In-tree and installed builds link the static QML plugins through the `PhosphorShellNotifications` CMake package.
