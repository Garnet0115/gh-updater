#!/usr/bin/env python3
"""Verify every non-ASCII character in UI string literals exists in
the baked font charset (font_data.h FONT_CHARSET).

Scans string literals in strings.h, main.c, gui_part.h, logic.h,
filer_part.h and backup_part.h
(comments stripped), so Japanese text hardcoded outside the string
table is checked too -- hardcoded text cannot slip through unscanned.  Missing glyphs render as
tofu boxes on the console, so this fails the build check.

    python3 tools/check_strings.py
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(__file__), "..", "source")
FILES = ["strings.h", "main.c", "gui_part.h", "logic.h",
         "filer_part.h", "backup_part.h"]


def charset():
    fd = open(os.path.join(ROOT, "font_data.h"), encoding="utf-8").read()
    m = re.search(r"FONT_CHARSET\[\] = \{(.*?)\};", fd, re.S)
    if not m:
        raise SystemExit("FONT_CHARSET not found in font_data.h")
    return set(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", m.group(1)))


def string_literals(text):
    # Strip block and line comments first (they may contain Japanese
    # that is never drawn).
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.findall(r'"((?:[^"\\]|\\.)*)"', text)


def main():
    cps = charset()
    bad = {}
    for name in FILES:
        text = open(os.path.join(ROOT, name), encoding="utf-8").read()
        for lit in string_literals(text):
            for ch in lit:
                if ord(ch) > 127 and ord(ch) not in cps:
                    bad.setdefault(name, set()).add(ch)
    if bad:
        for name, chars in sorted(bad.items()):
            print(f"{name}: missing glyphs: {''.join(sorted(chars))} "
                  f"({', '.join(hex(ord(c)) for c in sorted(chars))})")
        print("regenerate the font (tools/make_font.py) or reword")
        return 1
    print(f"strings OK: all UI glyphs in atlas ({len(cps)} codepoints)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
