"""Regenerate the checked-in LVGL tables with fonttools and a flipctl-fonts checkout."""

import hashlib
import sys
from pathlib import Path

from fontTools.ttLib import TTFont

SOURCE = "https://github.com/flipperdevices/flipctl-fonts/tree/7ae397e038e46ecbf5f51ee50a4de99272d31cad"
OUT = Path(__file__).parent


def glyph_data(font, name, scale):
    glyphs = font["glyf"]
    glyph = glyphs[name]
    unit = font["head"].unitsPerEm // (16 * scale)
    advance = round(font["hmtx"][name][0] / unit)
    if not glyph.numberOfContours:
        return (advance * 16, 0, 0, 0, 0), b""

    # These are grid-aligned pixel outlines. Fill between vertical edges using nonzero winding.
    points, ends, flags = glyph.getCoordinates(glyphs)
    if any(n % unit for pt in points for n in pt) or not all(f & 1 for f in flags):
        raise ValueError(f"{name} is off the pixel grid")
    x0, y0, x1, y1 = (
        n // unit for n in (glyph.xMin, glyph.yMin, glyph.xMax, glyph.yMax)
    )
    edges = []
    start = 0
    for end in ends:
        ring = [(x // unit, y // unit) for x, y in points[start : end + 1]]
        for (x, y), (xx, yy) in zip(ring, ring[1:] + ring[:1], strict=True):
            if x != xx and y != yy:
                raise ValueError(f"Unexpected diagonal in {name}")
            if y != yy:
                edges.append((x, min(y, yy), max(y, yy), 1 if y < yy else -1))
        start = end + 1

    bits = []
    for y in reversed(range(y0, y1)):
        for x in range(x0, x1):
            winding = sum(
                d for col, low, high, d in edges if col <= x and low <= y < high
            )
            bits.append("1" if winding else "0")
    bits.extend("0" * (-len(bits) % 8))
    bitmap = bytes(int("".join(bits[i : i + 8]), 2) for i in range(0, len(bits), 8))
    return (advance * 16, x1 - x0, y1 - y0, x0, y0), bitmap


def rows(values, width):
    return "\n".join(
        "    " + ", ".join(map(str, values[i : i + width])) + ","
        for i in range(0, len(values), width)
    )


def convert(root, family, symbol, scale=1):
    folder = root / (family + "-FlipCTL")
    path = folder / (folder.name + ".ttf")
    font = TTFont(path)
    cmap = font.getBestCmap()
    bitmap = bytearray()
    glyphs = ["{0}"]
    codes = sorted(cmap)
    for code in codes:
        metrics, pixels = glyph_data(font, cmap[code], scale)
        glyphs.append("{" + ", ".join(map(str, (len(bitmap), *metrics))) + "}")
        bitmap.extend(pixels)

    license_name = family + ".LICENSE"
    (OUT / license_name).write_bytes((folder / "LICENSE").read_bytes())
    (OUT / (symbol + ".inc")).write_text(
        f"""// {SOURCE}/{folder.name}
// {path.name} SHA256 {hashlib.sha256(path.read_bytes()).hexdigest()}
// Converted to a {scale}x monochrome LVGL bitmap by generate.py. See {license_name}.
// clang-format off
static const uint8_t {symbol}_bitmap[] = {{
{rows([f"0x{byte:02x}" for byte in bitmap], 16)}
}};
static const lv_font_fmt_txt_glyph_dsc_t {symbol}_glyphs[] = {{
{rows(glyphs, 3)}
}};
static const uint16_t {symbol}_codes[] = {{
{rows([code - codes[0] for code in codes], 14)}
}};
static const lv_font_fmt_txt_cmap_t {symbol}_map = {{
    .range_start = {codes[0]}, .range_length = {codes[-1] - codes[0] + 1}, .glyph_id_start = 1,
    .unicode_list = {symbol}_codes, .list_length = {len(codes)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY,
}};
static const lv_font_fmt_txt_dsc_t {symbol} = {{
    .glyph_bitmap = {symbol}_bitmap, .glyph_dsc = {symbol}_glyphs,
    .cmaps = &{symbol}_map, .cmap_num = 1, .bpp = 1,
}};
// clang-format on
""",
        encoding="utf-8",
    )


if __name__ == "__main__":
    checkout = Path(sys.argv[1])
    convert(checkout, "HaxrCorp4090", "haxrcorp")
    convert(checkout, "Busy9px", "busy")
    convert(checkout, "Born2bSportyV2", "sporty")
    convert(checkout, "helvb08", "helvb")
    convert(checkout, "HaxrCorp4090", "haxrcorp_large", 2)
