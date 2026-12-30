#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Finds a button of Qt in a QML file that has no rule for a key that the user holds.

    check_held_keys.py DIRECTORY...
    check_held_keys.py --selftest

A button of Phosphor.Design or Phosphor.Style has the rule: one press is one click. A button that a file makes from a
type of Qt needs one of these among its own properties:

    Keys.forwardTo: Design.HeldKeys

    // No keyboard: the search field keeps it.
    focusPolicy: Qt.NoFocus

The second one is for a button that cannot get the keyboard. The comment gives the reason.
"""

import re
import sys
from pathlib import Path

TYPES = "AbstractButton|(?:Tool|Tab|Radio|Round|Delay)?Button|(?:Check|Radio|Swipe|Switch|Item)Delegate|CheckBox|Switch|MenuItem"
# The modules of the suite have the rule. All other prefixes and a name with no prefix are types of Qt.
BUTTON = re.compile(rf"^( *)(?:[\w. ]+: )?(?!Design\.|Style\.)(?:\w+\.)?(?:{TYPES}) \{{(.*)$")


def faults(text: str) -> list[int]:
    """The lines of the buttons without the rule."""
    lines = text.split("\n")
    found = []
    for number, line in enumerate(lines):
        start = BUTTON.match(line)
        if not start:
            continue
        indent = start[1] + "    "
        end = lines.index(start[1] + "}", number) if not start[2] else number
        # The properties of the button itself, not the ones of its children.
        own = [part for part in lines[number + 1 : end] if part.startswith(indent) and part[len(indent)] != " "]
        rule = any(re.match(r" *Keys\.forwardTo: .*\bHeldKeys\b", part) for part in own)
        reason = any(
            re.match(r" *// No keyboard: \w", before) and after.strip() == "focusPolicy: Qt.NoFocus"
            for before, after in zip(own, own[1:])
        )
        if not rule and not reason:
            found.append(number + 1)
    return found


def selftest() -> None:
    def button(name: str, *body: str) -> str:
        return "\n".join(["Item {", f"    {name} {{", *("        " + part for part in body), "    }", "}"])

    rule = "Keys.forwardTo: Design.HeldKeys"
    child = ["Item {", "    " + rule, "}"]
    good = [
        button("T.AbstractButton", "id: a", rule),
        button("delegate: Basic.AbstractButton", "Keys.forwardTo: [menu, Design.HeldKeys]"),
        button("AbstractButton", "// No keyboard: the list has it.", "focusPolicy: Qt.NoFocus"),
        button("Design.Button", "id: a"),
        button("Style.CheckBox", "id: a"),
    ]
    bad = [
        button("T.AbstractButton", "id: a"),
        button("component Row: T.AbstractButton", "id: a"),
        button("AbstractButton", *child),
        button("AbstractButton", "Keys.forwardTo: [menu]"),
        button("AbstractButton", "focusPolicy: Qt.NoFocus"),
        button("AbstractButton", "// No keyboard: the list has it.", "focusPolicy: Qt.TabFocus"),
        button("Switch", "id: a"),
        "Item {\n    T.AbstractButton {}\n}",
    ]
    for text in good:
        assert faults(text) == [], text
    for text in bad:
        assert faults(text) == [2], text


def main() -> int:
    if sys.argv[1:] == ["--selftest"]:
        selftest()
        return 0
    files = [path for folder in sys.argv[1:] for path in sorted(Path(folder).rglob("*.qml"))]
    if not files:
        print("no QML file", file=sys.stderr)
        return 2
    bad = [f"{path}:{line}" for path in files for line in faults(path.read_text(encoding="utf-8"))]
    for place in bad:
        print(f"{place}: a held key clicks again and again. See {Path(__file__).name}.")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
