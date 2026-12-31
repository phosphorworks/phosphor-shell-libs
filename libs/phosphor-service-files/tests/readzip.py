# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Reads a zip archive with another reader than the library that writes it.

It prints one JSON object with "ok", and with the data of each entry in "entries". It reads each
content, which also checks its sum. Large contents are not printed.
"""

import json
import sys
import zipfile

SMALL = 1000
# With more entries, only the counts are printed.
MANY = 1000


def entry(archive, info):
    size = 0
    content = b""
    with archive.open(info) as file:
        while part := file.read(1 << 20):
            size += len(part)
            if size <= SMALL:
                content += part
    return {
        "name": info.filename.encode("utf-8", "surrogateescape").hex(),
        "isUtf8": bool(info.flag_bits & 0x800),
        "mode": info.external_attr >> 16,
        "size": size,
        "content": content.hex() if size <= SMALL else "",
        "extra": info.extra.hex(),
    }


def main():
    try:
        with zipfile.ZipFile(sys.argv[1]) as archive:
            infos = archive.infolist()
            result = {"ok": True, "count": len(infos), "entries": []}
            if len(infos) <= MANY:
                result["entries"] = [entry(archive, info) for info in infos]
            else:
                result["bad"] = archive.testzip() or ""
                result["names"] = len({info.filename for info in infos})
    except (zipfile.BadZipFile, OSError, EOFError) as error:
        result = {"ok": False, "error": str(error)}
    print(json.dumps(result))


main()
