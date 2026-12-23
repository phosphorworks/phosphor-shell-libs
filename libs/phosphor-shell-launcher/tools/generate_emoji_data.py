#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Generate the packed CLDR RGI emoji table for PhosphorShellLauncher.

Reads a compressed Unicode CLDR English emoji dictionary (passed via `--input`)
and emits `src/emojidata_p.cpp` with:
  - A single packed UTF-8 string pool (zero dynamic relocations in the .so)
  - A compact RawEmojiEntry array covering every base RGI emoji across the
    8 launcher categories (Smileys, People, Nature, Food, Travel, Activities,
    Objects, Symbols) with verified Fitzpatrick tone support modes.
"""

import argparse
import re
import struct
import sys
import unicodedata
import zlib
from pathlib import Path

TONES = {"\U0001F3FB", "\U0001F3FC", "\U0001F3FD", "\U0001F3FE", "\U0001F3FF"}

# Map CLDR group ids from the dictionary to the 8 launcher categories.
# Flags (group 10) fold into Symbols so every RGI base emoji stays searchable
# and browsable without adding a tenth tab.
CATEGORY_MAP = {
    1: 0,   # Smileys & Emotion -> Smileys
    2: 1,   # People & Body -> People
    4: 2,   # Animals & Nature -> Nature
    5: 3,   # Food & Drink -> Food
    6: 4,   # Travel & Places -> Travel
    7: 5,   # Activities -> Activities
    8: 6,   # Objects -> Objects
    9: 7,   # Symbols -> Symbols
    10: 7,  # Flags -> Symbols
}

# Well-known shortcodes for common emoji so typing `:blush:`, `:joy:`,
# `:thumbsup:`, `:wave:`, `:heart:`, `:coffee:`, `:dart:`, etc. hits the
# expected canonical shortcode while CLDR short names remain searchable too.
SHORTCODE_OVERRIDES = {
    "😀": "grinning",
    "😃": "smiley",
    "😄": "smile",
    "😁": "grin",
    "😆": "laughing",
    "😅": "sweat_smile",
    "🤣": "rofl",
    "😂": "joy",
    "🙂": "slightly_smiling_face",
    "🙃": "upside_down_face",
    "😉": "wink",
    "😊": "blush",
    "😇": "innocent",
    "🥰": "smiling_face_with_3_hearts",
    "😍": "heart_eyes",
    "🤩": "star_struck",
    "😘": "kissing_heart",
    "😋": "yum",
    "😛": "stuck_out_tongue",
    "😜": "stuck_out_tongue_winking_eye",
    "🤪": "zany_face",
    "😝": "stuck_out_tongue_closed_eyes",
    "🤗": "hugs",
    "🤭": "hand_over_mouth",
    "🤫": "shushing_face",
    "🤔": "thinking",
    "🤐": "zipper_mouth_face",
    "🤨": "raised_eyebrow",
    "😐": "neutral_face",
    "😑": "expressionless",
    "😶": "no_mouth",
    "😏": "smirk",
    "😒": "unamused",
    "🙄": "roll_eyes",
    "😬": "grimacing",
    "😌": "relieved",
    "😔": "pensive",
    "😪": "sleepy",
    "😴": "sleeping",
    "😷": "mask",
    "🤒": "face_with_thermometer",
    "🤕": "face_with_head_bandage",
    "🤢": "nauseated_face",
    "🤮": "vomiting_face",
    "🤧": "sneezing_face",
    "🥵": "hot_face",
    "🥶": "cold_face",
    "🥴": "woozy_face",
    "😵": "dizzy_face",
    "🤯": "exploding_head",
    "🤠": "cowboy_hat_face",
    "🥳": "partying_face",
    "😎": "sunglasses",
    "🤓": "nerd_face",
    "🧐": "monocle_face",
    "😕": "confused",
    "😟": "worried",
    "🙁": "slightly_frowning_face",
    "😮": "open_mouth",
    "😯": "hushed",
    "😲": "astonished",
    "😳": "flushed",
    "🥺": "pleading_face",
    "😦": "frowning",
    "😧": "anguished",
    "😨": "fearful",
    "😰": "cold_sweat",
    "😥": "disappointed_relieved",
    "😢": "cry",
    "😭": "sob",
    "😱": "scream",
    "😖": "confounded",
    "😣": "persevere",
    "😞": "disappointed",
    "😓": "sweat",
    "😩": "weary",
    "😫": "tired_face",
    "😤": "triumph",
    "😡": "rage",
    "😠": "angry",
    "🤬": "cursing_face",
    "😈": "smiling_imp",
    "👿": "imp",
    "💀": "skull",
    "💩": "hankey",
    "🤡": "clown_face",
    "👻": "ghost",
    "👽": "alien",
    "🤖": "robot",
    "❤️": "heart",
    "🧡": "orange_heart",
    "💛": "yellow_heart",
    "💚": "green_heart",
    "💙": "blue_heart",
    "💜": "purple_heart",
    "🖤": "black_heart",
    "🤍": "white_heart",
    "🤎": "brown_heart",
    "💔": "broken_heart",
    "💕": "two_hearts",
    "💖": "sparkling_heart",
    "💗": "heartpulse",
    "💓": "heartbeat",
    "💞": "revolving_hearts",
    "💘": "cupid",
    "💯": "100",
    "💥": "boom",
    "💫": "dizzy",
    "💨": "dash",
    "💬": "speech_balloon",
    "💭": "thought_balloon",
    "💤": "zzz",
    "👋": "wave",
    "🤚": "raised_back_of_hand",
    "🖐️": "raised_hand_with_fingers_splayed",
    "✋": "raised_hand",
    "👌": "ok_hand",
    "✌️": "v",
    "🤞": "crossed_fingers",
    "🤟": "love_you_gesture",
    "🤘": "metal",
    "🤙": "call_me_hand",
    "👈": "point_left",
    "👉": "point_right",
    "👆": "point_up_2",
    "👇": "point_down",
    "☝️": "point_up",
    "👍": "thumbsup",
    "👎": "thumbsdown",
    "✊": "fist",
    "👊": "facepunch",
    "🤛": "fist_left",
    "🤜": "fist_right",
    "👏": "clap",
    "🙌": "raised_hands",
    "🫶": "heart_hands",
    "👐": "open_hands",
    "🤝": "handshake",
    "🙏": "pray",
    "💪": "muscle",
    "👀": "eyes",
    "🤦": "facepalm",
    "🤷": "shrug",
    "🔥": "fire",
    "✨": "sparkles",
    "⚡": "zap",
    "🌊": "ocean",
    "☀️": "sunny",
    "🌙": "crescent_moon",
    "⭐": "star",
    "🌟": "star2",
    "🌈": "rainbow",
    "☕": "coffee",
    "🍜": "ramen",
    "🍕": "pizza",
    "🍔": "hamburger",
    "🍺": "beer",
    "🚀": "rocket",
    "🎉": "tada",
    "🎯": "dart",
    "💡": "bulb",
    "🔒": "lock",
    "🔓": "unlock",
    "🔑": "key",
    "📌": "pushpin",
    "📎": "paperclip",
    "✏️": "pencil2",
    "📝": "memo",
    "🔍": "mag",
    "✅": "white_check_mark",
    "❌": "x",
    "⚠️": "warning",
    "❓": "question",
    "❗": "exclamation",
    "➕": "heavy_plus_sign",
    "➖": "heavy_minus_sign",
}


def has_tone(glyph: str) -> bool:
    return any(c in TONES for c in glyph)


def strip_tones(glyph: str) -> str:
    return "".join(c for c in glyph if c not in TONES)


def strip_vs16(glyph: str) -> str:
    return glyph.replace("\uFE0F", "")


def apply_single_tone(base_glyph: str, tone: str) -> str:
    chars = list(base_glyph)
    if len(chars) >= 2 and chars[1] == "\uFE0F":
        return chars[0] + tone + "".join(chars[2:])
    return chars[0] + tone + "".join(chars[1:])


def apply_dual_tone(base_glyph: str, tone: str) -> str:
    return apply_single_tone(base_glyph, tone) + tone


def sentence_case(name: str) -> str:
    if not name:
        return name
    return name[0].upper() + name[1:]


def slugify_shortcode(name: str) -> str:
    normalized = unicodedata.normalize("NFKD", name)
    ascii_only = normalized.encode("ascii", "ignore").decode("ascii").lower()
    ascii_only = ascii_only.replace("&", " and ")
    ascii_only = re.sub(r"[^a-z0-9]+", "_", ascii_only).strip("_")
    return ascii_only or "emoji"


def read_dict(path: Path):
    raw = path.read_bytes()
    expected_len = struct.unpack(">I", raw[:4])[0]
    data = zlib.decompress(raw[4:])
    if len(data) != expected_len:
        raise ValueError(f"decompressed size mismatch: {len(data)} != {expected_len}")

    pos = 0

    def read_u32() -> int:
        nonlocal pos
        if pos + 4 > len(data):
            raise ValueError(f"truncated u32 at offset {pos} of {len(data)}")
        v = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        return v

    def read_str() -> str:
        nonlocal pos
        n = read_u32()
        if pos + n > len(data):
            raise ValueError(f"truncated string of length {n} at offset {pos} of {len(data)}")
        s = data[pos : pos + n].decode("utf-8")
        pos += n
        return s

    count = read_u32()
    entries = []
    for _ in range(count):
        glyph = read_str()
        name = read_str()
        cat = read_u32()
        kw_n = read_u32()
        kws = [read_str() for _ in range(kw_n)]
        entries.append((glyph, name, cat, kws))
    return entries


def build_records(raw_entries):
    base_entries = [e for e in raw_entries if not has_tone(e[0]) and e[2] in CATEGORY_MAP]
    toned_entries = [e for e in raw_entries if has_tone(e[0])]

    base_by_norm = {strip_vs16(e[0]): e[0] for e in base_entries}
    tone_modes = {}

    for glyph, _name, _cat, _kws in toned_entries:
        # Uniform light-tone variants determine single vs dual tone support.
        if "\U0001F3FB" not in glyph or any(t in glyph for t in TONES - {"\U0001F3FB"}):
            continue
        norm_base = strip_vs16(strip_tones(glyph))
        base_glyph = base_by_norm.get(norm_base)
        if base_glyph is None:
            continue
        if apply_single_tone(base_glyph, "\U0001F3FB") == glyph:
            tone_modes[base_glyph] = 1
        elif apply_dual_tone(base_glyph, "\U0001F3FB") == glyph:
            tone_modes[base_glyph] = 2
        else:
            raise ValueError(f"Unhandled tone rule for {base_glyph!r} -> {glyph!r}")

    used_codes = set()
    records = []
    for glyph, raw_name, raw_cat, raw_kws in base_entries:
        name = sentence_case(raw_name.strip())
        base_code = SHORTCODE_OVERRIDES.get(glyph) or slugify_shortcode(raw_name)
        code = base_code
        suffix = 2
        while code in used_codes:
            code = f"{base_code}_{suffix}"
            suffix += 1
        used_codes.add(code)
        shortcode = f":{code}:"

        # Keep clean deduplicated lowercase keywords while preserving order.
        seen_kw = set()
        clean_kws = []
        for kw in raw_kws:
            k = kw.strip().lower()
            if not k or k in seen_kw:
                continue
            seen_kw.add(k)
            clean_kws.append(k)
        keywords = " ".join(clean_kws)

        records.append(
            {
                "glyph": glyph,
                "name": name,
                "shortcode": shortcode,
                "keywords": keywords,
                "category": CATEGORY_MAP[raw_cat],
                "tone_mode": tone_modes.get(glyph, 0),
            }
        )
    if not records:
        raise ValueError("no base emoji records found in input dictionary")
    return records


def emit_cpp(records, output_path: Path):
    if not records:
        raise ValueError("cannot emit empty emoji table")
    pool = bytearray()
    meta = []

    def add_str(s: str):
        b = s.encode("utf-8")
        off = len(pool)
        pool.extend(b)
        pool.append(0)
        return off, len(b)

    for rec in records:
        g_off, g_len = add_str(rec["glyph"])
        n_off, n_len = add_str(rec["name"])
        c_off, c_len = add_str(rec["shortcode"])
        k_off, k_len = add_str(rec["keywords"])
        if g_len > 255 or n_len > 255 or c_len > 255 or k_len > 65535:
            raise ValueError(
                f"field length overflow for {rec['shortcode']}: "
                f"glyph={g_len} name={n_len} shortcode={c_len} keywords={k_len}"
            )
        meta.append((g_off, n_off, c_off, k_off, g_len, n_len, c_len, k_len, rec["category"], rec["tone_mode"]))
    if len(pool) > 0xFFFFFFFF:
        raise ValueError(f"string pool size {len(pool)} exceeds uint32_t range")

    # The tool writes these license lines to the file that it makes. They are not its own.
    # REUSE-IgnoreStart
    lines = [
        "// SPDX-FileCopyrightText: Unicode, Inc.",
        "// SPDX-FileCopyrightText: 2026 Phosphor Works Team",
        "// SPDX-License-Identifier: Unicode-3.0 AND LGPL-2.1-or-later",
        # REUSE-IgnoreEnd
        "//",
        "// Generated from Unicode CLDR RGI emoji data by tools/generate_emoji_data.py.",
        "// Do not edit by hand.",
        "// clang-format off",
        "",
        '#include "emojidata_p.h"',
        "",
        "namespace PhosphorShellLauncher::Detail {",
        "",
        f"// Packed UTF-8 string pool ({len(pool)} bytes, {len(meta)} base RGI emoji).",
        f"alignas(8) const char kEmojiStringPool[{len(pool)}] = {{",
    ]

    # Emit as a braced char-literal array to avoid C++ -Woverlength-strings
    # limits on string literals while keeping type char with zero narrowing.
    row_size = 24
    for i in range(0, len(pool), row_size):
        chunk = pool[i : i + row_size]
        items = []
        for byte in chunk:
            if byte == 0:
                items.append("'\\0'")
            elif byte == 0x27:  # single quote
                items.append("'\\''")
            elif byte == 0x5C:  # backslash
                items.append("'\\\\'")
            elif 0x20 <= byte <= 0x7E:
                items.append(f"'{chr(byte)}'")
            else:
                items.append(f"'\\x{byte:02x}'")
        lines.append("    " + ",".join(items) + ",")
    lines.append("};")
    lines.append("")
    lines.append(f"const std::size_t kEmojiStringPoolSize = {len(pool)};")
    lines.append("")
    lines.append(f"const RawEmojiEntry kEmojiEntries[{len(meta)}] = {{")
    for g_off, n_off, c_off, k_off, g_len, n_len, c_len, k_len, cat, tone in meta:
        lines.append(
            f"    {{{g_off}u, {n_off}u, {c_off}u, {k_off}u, {g_len}u, {n_len}u, {c_len}u, {cat}u, {k_len}u, {tone}u}},"
        )
    lines.append("};")
    lines.append("")
    lines.append(f"const std::size_t kEmojiEntryCount = {len(meta)};")
    lines.append("")
    lines.append("} // namespace PhosphorShellLauncher::Detail")
    lines.append("// clang-format on")
    lines.append("")

    output_path.write_text("\n".join(lines), encoding="utf-8")
    print(f"Wrote {output_path}: {len(meta)} entries, {len(pool)} pool bytes ({(len(pool) + len(meta) * 24) / 1024:.1f} KiB)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate packed CLDR RGI emoji table.")
    parser.add_argument(
        "--input",
        type=Path,
        required=True,
        help="Path to compressed CLDR emoji dictionary",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "src" / "emojidata_p.cpp",
        help="Output C++ file path",
    )
    args = parser.parse_args()
    raw_entries = read_dict(args.input)
    records = build_records(raw_entries)
    emit_cpp(records, args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
