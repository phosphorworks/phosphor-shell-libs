<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-shell-desktop

This library decides on which monitor and in which cell each icon of the desktop stands, and it saves these places.

## Responsibility

The `Phosphor.Desktop` module keeps the places of the icons. It has no view, and it reads no folder. The app gives:

- a model of the files, in their sort order, with the role `fileName` or `name`
- the monitors, each with its number of columns and rows
- the path of the file for the places

## Key types

| Type | Role |
| --- | --- |
| `DesktopPlaces` | Holds the places, follows the source model, does the moves of the user, and writes the file. |
| `MonitorIconsModel` | The icons on one monitor, from `iconsOn()`. A row has the roles of the source, and `column`, `row` and `placeName`. |
| `DesktopMonitor` | One monitor, as plain data: `identity`, `name`, `columns`, `rows` and `primary`. |

## Use

```qml
import Phosphor.Desktop

DesktopPlaces {
    id: places
    source: root.files             // a list model of the folder
    entriesComplete: root.isReady  // false while the folder is loaded or cannot be read
    stateFile: root.placesFile
    monitors: [{ identity: "ACME 27 1234", name: "DP-1", columns: 20, rows: 11, primary: true }]
}

Repeater {
    model: places.iconsOn("DP-1")
    delegate: DesktopIcon {
        required property real column
        required property real row
        x: column * root.cellWidth
        y: row * root.cellHeight
    }
}
```

| Call | What it does |
| --- | --- |
| `move(names, monitor, column, row)` | The user moves icons. The first name goes to the cell, and the others keep their distance to it. |
| `sortOnce()`, `cleanUp()` | Puts all icons into the order of the source, or each one into its nearest whole cell. |
| `rename(from, to)` | A file gets a new name and keeps its place. The call can come before or after the change of the source. |
| `expect(name, monitor, column, row)` | A file that is about to appear, or that appeared just now, goes to this cell. |

A name is `placeName` of a row, which has the exact bytes, or text.

## Where an icon stands

- **A saved place** counts when its monitor is there and its cell is inside the grid. The identity finds the monitor. The
  connector name decides when the identity is empty, or when two known monitors have the same one.
  When such a pair is known and one of them comes on a third connector, it gets the icons of the first one.
- **A monitor that goes away** gives its icons to the primary monitor, at the nearest free cells. A smaller grid does the
  same with the icons that are outside. The saved places stay, and count again later.
- **A new file** gets the first free cell of the primary monitor, column by column from the top left. While no monitor is
  marked `primary`, or while the primary one has no cells, a new file gets a cell elsewhere that is not saved.
- **A move of the user** saves the new place, also for an icon of a monitor that is away. A taken cell moves the whole
  group to the nearest free cells. When its shape fits nowhere, each icon takes the free cell that is nearest to it.
  Icons from another monitor than the first one follow as a group of their own.
- **More icons than cells:** the rest goes to the primary monitor and then to the other monitors, by connector name. When
  all are full, the last icons have no place. `restCount` and `rest` tell which ones. They get a cell as soon as one is
  free, and no file is lost.
- **A cell that is taken** when its file comes back stays with the other icon. The file gets the nearest free cell for
  now, and keeps its saved place. When two icons have the same saved place, the first one in the order of the source gets
  it at the next start.
- **Only the user changes a saved place**, for example with a move, a sort or a clean up. A move can also drop the place
  of another file: one that is gone, when an icon goes to its cell. It is like a new file when it comes back. No place
  drops while the folder is empty or not complete, or while a rename or `expect()` waits for the file.

A file that comes or goes never moves the other icons. Only `arrangeAutomatically` does that.

## The file

The file is JSON with a version. The names are in percent encoding, so each byte comes back. Places are in units of
cells, with a fraction for an icon between cells.

- A thread writes the file, only when the content differs: at once after a move of the user, and 500 ms after a file came
  or went. The end of the event loop writes the rest and waits up to 500 ms.
- A crash, a kill or `std::exit()` with no `quit()` can lose the last change. The app must let SIGTERM, SIGINT and SIGHUP
  lead to `quit()`. Where no event loop runs any more, it calls `save()` and then `waitForSaved()`, which starts no write.
- One object uses a file, and `stateFile` is set once.
- A file from a newer or unknown version, a file that cannot be read, and a file larger than 32 MiB stay as they are. The
  places then last until the program ends. `problem` has the reason.
- A cut file, or one with other content, gets the name `<name>.broken` before the first write, in place of an older one.
  `problem` tells it. When that fails, nothing is written.
- Of a file with mistakes in some places, each valid place counts. A copy with the name `<name>.broken` keeps the rest.
- A place does not expire by time. At most 20000 places are kept: first those of the files that are there, then those of
  the files that went away last. The rest is lost, also when a disk with these files comes back.
- A folder that is empty, or not complete, drops no place in memory. Only the size of the file is a limit then.

## Design notes

- **One cell for each icon.** An icon between cells takes the cell that is nearest to it. Thus "align to the grid" never
  finds two icons for one cell. A new file goes where no icon covers a part of the cell, as long as there is such a cell.
- **Automatic arrangement is a view.** The places without it stay in memory and in the file.
- **Joined changes.** The models follow the source in the next pass of the event loop, so a rename is one step.
- **A source with text names.** With such a source, two names that are not valid UTF-8 can look the
  same. Both get a cell, but the place of the second one is not saved.

## Dependencies

- Qt6 ≥ 6.11 (Core, Qml).
