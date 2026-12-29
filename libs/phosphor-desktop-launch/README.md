<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-desktop-launch

The reader of the `Exec` line of a `.desktop` file and the start of an app. The libraries here that start apps share
this code.

## Responsibility

- Read an `Exec` line, first strictly, and then with patience for a line that breaks the rules.
- Find the program, the terminal and the working folder, and start the program with no shell.
- Show a command to the user as one safe line.

It is an internal object library. `phosphor-shell-launcher` and `phosphor-service-files` each compile it into
themselves. It has no package, its headers are not installed, and an app must not link it. Thus the launcher and the
files service do not link each other.

## Key types

| Part | Role |
| --- | --- |
| `parseExec()` | Reads a line exactly as the Desktop Entry Specification says. Each fault is an error. |
| `readExec()` | Reads the line of an app for the launcher. A line that breaks the rules still gives a command, and the fault as a text. |
| `readExecValue()` | `readExec()` for the bytes of a file that can come from anywhere. It refuses more, but it never gives other words. |
| `readExecDocuments()`, `execDocuments()` | The commands that open documents, one for each start, and which documents a line takes. |
| `activateOverBus()`, `openOverBus()` | Start an app that has only a D-Bus name, also with documents. |
| `commandText()` | A command as one safe line for the user. |
| `LetterStack`, `movesTextBack()` | The letters and marks that would cover or move the text around them. The files service uses them for names too. |
| `makePlan()` | Looks up the program, the terminal and the working folder. `Origin` tells whether the file can come from anywhere or is installed. |
| `startPlan()` | Starts the program with no shell. |

## Use

A library of this repository links the target and includes the headers in its sources only:

```cmake
if(NOT TARGET PhosphorDesktopLaunch)
    add_subdirectory(../phosphor-desktop-launch phosphor-desktop-launch)
endif()
target_link_libraries(PhosphorShellLauncher PRIVATE PhosphorDesktopLaunch)
```

## Design notes

- **One reader.** The launcher and the links of the desktop get their words from `readExec()`. So the same line gives
  the same words. A valid line gives the words of `parseExec()`, unless its program has a blank that is no space.
- **Two origins.** `phosphor-service-files` reads files that can come from anywhere. The user allows the exact command,
  so a terminal that can change the command is an error. The launcher starts only installed apps and asks nothing.
- **Lines that break the rules.** Many installed files have one. Its words never go to a shell, and no word is divided
  again. In such a line, `%c`, `%i` and `%k` have their values only as arguments of their own. A longer word can be a
  script for a shell.
- **Documents.** `%f`, `%F`, `%u` and `%U` count also in a line that breaks the rules, but only as arguments of their
  own. A command that has them inside a longer word, or has none, is an error with a reason.
- **D-Bus.** Nothing waits for the answer of the app, so an error in it goes only to the log. `isOnTheBus()` tells
  before the call whether the bus knows the app. The first use of the session bus connects to it, and that waits for the
  bus. When the bus hangs then, the exit of the process can hang too. So a shell connects with
  `QDBusConnection::sessionBus()` at its start.
- **Links of Wine.** Wine writes lines such as `env WINEPREFIX="/home/a/.wine" wine C:\\\\Start\\ Menu\\\\a.lnk`. They
  break the rules, because a quote starts inside an argument and the backslashes are not in quotes. The second reading
  resolves a backslash before a space and before each special character. A line with another backslash outside quotes,
  such as `C:\\Games\\(new)\\a.exe`, has plain ones, and they all stay.
- **Terminals.** Some terminals of `$TERMINAL` give their words to a shell. With a terminal that the library does not
  know, an installed app gets only plain values of `%c`, `%i` and `%k`, and the program has the name of the line.
- **Tests.** The tests are in the two libraries. `tests/launchedapp.cpp` is the only app that they start.

## Dependencies

- Qt6 >= 6.11 (Core, DBus).
