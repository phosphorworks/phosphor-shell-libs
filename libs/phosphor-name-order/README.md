<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-name-order

The order of names that a person reads. The lists of apps, files and devices here use this rule.

## Responsibility

- Compare two names as the locale of the user does, with 2 before 10.
- Give the same order when the user has no locale. The C locale puts each capital letter before each small one, and a
  letter with an accent after z. So it gets the English order.

It is one internal header. It has no package, the header is not installed, and an app must not link it.

## Key types

| Part | Role |
| --- | --- |
| `nameCollator()` | The collator with the rule. Make one and keep it for a sort. |
| `compareNames()` | Compares two names with it. The result is 0 only for equal names. |

## Use

A library of this repository links the target and includes the header in its sources only. A static library links it
with `$<BUILD_INTERFACE:PhosphorNameOrder>`, because the target is not installed.

```cmake
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
target_link_libraries(PhosphorShellLauncher PRIVATE PhosphorNameOrder)
```

QML code uses `NameOrder.compare(a, b)` of `Phosphor.Widgets`.

## Dependencies

- Qt6 >= 6.11 (Core).
