<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: LGPL-2.1-or-later -->

# phosphor-service-clipboard

This library is a clipboard-history service for Phosphor-based desktop shells.

## Responsibility

The library watches the session clipboard, keeps a de-duplicated, capped history on disk, and can apply any entry
again. It is the policy, history and persistence layer over `phosphor-wayland`'s `ClipboardDevice` (a
data-control client). It composes the device and does not bind the protocol itself. Thus its public interface
is a clean Qt/QML type, with no Wayland types. It shows the history as a model, and the shell shows the picker. The
library has no UI.

- Watch the clipboard independent of keyboard focus (data-control).
- Keep a de-duplicated, capped history that stays after a restart.
- Never read or keep a sensitive selection (password-manager hints).
- Apply a history entry to the clipboard again on request.
- Read and write contents in chosen formats, such as a list of files, for another part of the shell.

## Key types

| Type | Role |
| --- | --- |
| `ClipboardHistoryStore` | QObject-free history store backed by a generational slot map (`ClipboardHandle`) and dense hot/cold arrays. Runs hash-prefiltered deduplication, cap eviction, and removal with zero steady-state container heap allocations after warm-up, and provides MIME selection and preview generation. |
| `ClipboardService` | The clipboard-history host. Exposes `history` (a list model, most recent first, with the roles `preview`, `mimeType`, `offeredTypes`, `timestamp`, and `size` in bytes), `historyStore()`, `count`, and `supported`. `copy(index)` applies an entry again. `remove(index)` and `clear()` remove entries. They return false and keep the entries when they cannot change the files. It loads from disk when constructed and saves on every change. It is a plain QML type, not a singleton. |
| `ClipboardFormats` | Reads the `formats` that it gets, and writes contents. `contentsChanged(number, contents)` comes at once with no contents for each new content, and again with the same number when all bytes are there. `write()` puts contents on the clipboard, and `replaceOwn()` does it only while the last contents of this object are there. It knows nothing about files and does not check the bytes. |

## Use

In the C++ composition root of the shell:

```cpp
#include <PhosphorServiceClipboard/QmlRegistration.h>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    PhosphorServiceClipboard::registerQmlTypes();
    // ... load shell.qml
}
```

A QML clipboard picker that binds the history and pastes the selected entry:

```qml
import Phosphor.Service.Clipboard 1.0

ClipboardService {
    id: clipboard
}

ListView {
    model: clipboard.history
    delegate: ItemDelegate {
        required property int index
        required property string preview
        text: preview
        onClicked: clipboard.copy(index) // re-apply this entry to the clipboard
    }
}
```

`ClipboardFormats` joins the clipboard with a type that knows the formats, here the `FileClipboard` of
`phosphor-service-files`. The two libraries do not link each other, and the app passes plain values:

```qml
ClipboardFormats {
    id: system
    formats: files.formats()
    onContentsChanged: (number, contents) => files.setContents(number, contents)
}
Connections {
    target: files
    function onOffered(contents, isUpdate) {
        if (isUpdate)
            system.replaceOwn(contents);
        else
            system.write(contents);
    }
}
```

The CLI is also the worked example and the acceptance harness:

```sh
# watch the clipboard and log each new entry
phosphor-service-clipboard-cli watch
# print the persisted history
phosphor-service-clipboard-cli list
# re-apply history entry 2 (serves the selection until Ctrl+C)
phosphor-service-clipboard-cli copy 2
```

## History limits

| Item | Value |
| --- | --- |
| Entries kept | 100 by default, most recent first. Past the cap, the oldest entry goes. |
| Duplicates | A new copy of an entry moves the entry to the front. |
| Sensitive selections | The library drops a selection with `x-kde-passwordManagerHint` before it reads it. |
| Size of an entry | 100 MiB. The library does not keep a larger one. |
| Unfinished reads | When a program does not finish its data and a new selection comes, the library waits 5 s more. Then it cancels the read and reads the newest selection. |
| Location | A JSON index and SHA-256 content blobs under `~/.local/share/phosphor-works/clipboard`. |

## Limits of ClipboardFormats

- It reads at most 4 MiB of each format. When one format is larger or empty, or its read fails, no contents come for
  that number. A part of the formats could mean something else, such as a copy and not a cut.
- A program that never finishes its data gives no contents. The next content stops that read.
- A program that stops in the middle of its data looks like one that finished. The receiver must check the bytes.
- It does not read a content with `x-kde-passwordManagerHint`.
- `replaceOwn()` can replace a content that another program or `ClipboardService` wrote a moment ago, before the news
  of it arrives.
- When the compositor ends the clipboard device, as after the loss of the seat, no more contents come. The next
  `write()` with contents makes a new device. For the history, `copy()` and `copyText()` do it.
- The clipboard loses the contents when the object or the app ends.
- It does not read the format of the desktop portal (`application/vnd.portal.filetransfer`).

## Tests and demo

The `examples/phosphor-service-clipboard-cli` demo gives `watch`, `list`, and `copy` against a live session. Seven test
binaries cover the deterministic behavior with no data-control protocol:

| Test | What it covers |
| --- | --- |
| Smoke harness | Registration idempotency and inert construction. |
| QML-engine load test | The QML type loads in an engine. |
| History-store unit test | Generational handles, dense swap-and-pop, hash-prefiltered dedup, preview equivalence, and zero steady-state heap allocations. |
| History-model unit test | Preferred-MIME selection, move to the front on a duplicate, single-batch cap eviction, sensitive drop, reads that never finish, preview generation, and `QAbstractItemModelTester`. |
| `ClipboardFormats` unit test | The order of the signals, the limit, reads that fail or never finish, secrets, own and other contents, slots that write or delete, and the bytes in QML. |
| Store unit test | Text and binary round trip, sensitive exclusion, orphan-blob pruning, and recovery from a corrupt index. |
| Benchmark | CPU time and allocation counts for capture and eviction, dedup move-to-front, batch cap reduction, and model role reads. |

## Design notes

- **Composes the foundation primitive.** The data-control client is in `phosphor-wayland`
  (`ClipboardDevice`). This library links it privately and adds the history, de-duplication, persistence and model
  layer. It binds no protocols itself.
- **Reads asynchronously.** A thread of the device reads each new selection from a pipe. A read returns
  immediately. One signal then gives its bytes or its failure, and none comes after a cancel. Thus a large or slow
  producer never blocks the UI. An `IClipboardSource` seam drives both types, so unit tests check them with a fake
  source and no compositor.
- **Two clipboard devices.** `ClipboardService` and `ClipboardFormats` each have a device of their own. Thus
  an entry that the history applied counts as a content of another program for `replaceOwn()`.
- **Never persist secrets.** The library drops a selection that has a sensitivity hint (the KDE
  `x-kde-passwordManagerHint`) completely. It never reads, keeps or writes it. The on-disk store also refuses
  sensitive entries as a second defense. `phosphor-service-polkit` has the same rule: never store the secret.
- **On-disk history.** The store is a JSON index and one content blob for each entry under
  `~/.local/share/phosphor-works/clipboard`. A blob is named by its SHA-256, so identical content shares a blob.
  Writes are atomic, and the store removes orphaned blobs. The history loads at startup and saves on every change.
- **A model, not a single host.** A clipboard history is a list. The facade therefore exposes a
  `QAbstractItemModel`, the host-backed-model shape of `phosphor-service-notifications`. This is different from the
  single-active-item shape of `phosphor-service-polkit` / `phosphor-service-idle`.

## Dependencies

- `phosphor-wayland` (private link: the `ClipboardDevice` data-control client and the vendored protocol code).
  No separate `wayland-protocols` dependency.
- Qt6 >= 6.6 (Core, Qml). The CLI also uses Qt6 Gui for `QGuiApplication`.
- A compositor that advertises `ext-data-control-v1` or, as a fallback, `wlr-data-control-unstable-v1`, for the
  live path. Without one the library loads inert, and the saved history still loads and reads.
