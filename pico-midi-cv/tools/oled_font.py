"""Generate or verify the standard 7×12 OLED font outside the firmware build."""

import argparse
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIR = ROOT / "firmware" / "pico-cv" / "src"
PIXELS = SOURCE_DIR / "ui_font_7x12.txt"
HEADER = SOURCE_DIR / "ui_font_7x12.h"
ASCII_CODES = tuple(range(0x20, 0x60))
UNIT_CODES = tuple(map(ord, "msoct"))


def read_glyphs():
    """Read one code and twelve rows of seven pixels per block."""
    text = "\n".join(
        line for line in PIXELS.read_text(encoding="ascii").splitlines()
        if not line.startswith(";")
    )
    glyphs = {}
    for block in text.strip().split("\n\n"):
        code_text, *rows = block.splitlines()
        code = int(code_text, 16)
        if code in glyphs:
            raise ValueError(f"Duplicate code 0x{code:02X}")
        if len(rows) != 12 or any(len(row) != 7 or set(row) - {".", "#"} for row in rows):
            raise ValueError(f"Expected twelve rows of seven pixels for 0x{code:02X}")
        # 左端をbit 7に置き、既存描画で使わないbit 0は常に0とする。
        glyphs[code] = tuple(int(row.replace(".", "0").replace("#", "1"), 2) << 1 for row in rows)
    if set(glyphs) != set(ASCII_CODES + UNIT_CODES):
        raise ValueError("Expected exactly ASCII 0x20–0x5F and m/s/o/c/t")
    if any(glyphs[ord(" ")]) or any(not any(rows) for code, rows in glyphs.items() if code != ord(" ")):
        raise ValueError("Only the space glyph may be blank; '?' is the fallback glyph")
    if any(value & 1 for rows in glyphs.values() for value in rows):
        raise ValueError("Unused bit 0 is set")
    for left, right in ("0O", "1I", "5S", "8B"):
        if glyphs[ord(left)] == glyphs[ord(right)]:
            raise ValueError(f"Indistinguishable glyphs: {left} / {right}")
    return glyphs


def render_header(glyphs):
    def data(code):
        return ", ".join(f"0x{row:02X}u" for row in glyphs[code])

    ascii_rows = "\n".join(f"    {{{data(code)}}}, /* 0x{code:02X} */" for code in ASCII_CODES)
    units = "\n".join(f"    {{'{chr(code)}', {{{data(code)}}}}}," for code in UNIT_CODES)
    return f"""/* 標準の7×12 OLED字形。原本は ui_font_7x12.txt。 */
/* tools/oled_font.py --write で生成する。 */
#ifndef UI_FONT_7X12_H
#define UI_FONT_7X12_H

#include <stdint.h>

static const uint8_t font_7x12[64][12] = {{
{ascii_rows}
}};

static const struct {{
    unsigned char ch;
    uint8_t rows[12];
}} font_7x12_units[] = {{
{units}
}};

#endif
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="regenerate the C header")
    args = parser.parse_args()
    try:
        glyphs = read_glyphs()
        rendered = render_header(glyphs)
        if args.write:
            with tempfile.TemporaryDirectory(dir=SOURCE_DIR) as directory:
                output = Path(directory) / HEADER.name
                output.write_text(rendered, encoding="utf-8", newline="\n")
                output.replace(HEADER)
        if HEADER.read_text(encoding="utf-8") != rendered:
            raise ValueError("C header differs from pixel source")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
    print("Verified 69 glyphs, 7×12 bounds, bit 0, fallback, ambiguous pairs and C header.")


if __name__ == "__main__":
    main()
