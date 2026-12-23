#!/usr/bin/env python3
"""Generate main/app_fonts.c/.h (+ main/app_fonts_cjk.bin): LVGL text fonts for the network apps
(Noto Sans CJK SC Medium, 4 bpp).

Every font carries printable ASCII plus every non-ASCII character that appears inside a C string
literal in the files listed in SOURCES (comments are skipped). Run this again after changing any
Chinese copy in those files; a missing character renders as nothing on the device.

The sizes marked FULL also carry all of GB2312 (6763 hanzi + 682 symbols), for text that comes from
the Mac (reminder and event titles, the weather city). Their glyph bitmaps go into app_fonts_cjk.bin,
embedded with EMBED_FILES, so the C file stays small.

Each font also gets a `mid` value: the distance from a label's top edge to the line the sim's
canvas text is centred on (textBaseline 'middle' ≈ baseline - 0.38 em), so app_text() can place a
label at the sim's (x, y).

    uv run --with pillow python tools/gen_fonts.py [--font PATH]
"""
import argparse
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_launcher_assets as L  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT_C = ROOT / "main" / "app_fonts.c"
OUT_H = ROOT / "main" / "app_fonts.h"
OUT_BIN = ROOT / "main" / "app_fonts_cjk.bin"
BIN_SYMBOL = "_binary_app_fonts_cjk_bin_start"   # name EMBED_FILES gives the blob
SIZES = [9, 10, 11, 12, 13, 14, 16, 17, 18, 22]
FULL = {12, 13, 14, 17}
SOURCES = ["main/app_net.c", "main/net_logic.c", "main/app_token.c", "main/token_logic.c",
           "main/app_weather.c", "main/app_remind.c", "main/app_cal.c", "main/info_logic.c",
           "main/app_settings.c"]
EXTRA = "…·°≈▲▼「」"
RANGE_START = 0x20
BITMAP_LIMIT = 1 << 20   # lv_font_fmt_txt_glyph_dsc_t.bitmap_index is 20 bits
MID_EM = 0.38


def string_literals(text):
    """Yield the contents of C string literals, skipping comments and char literals."""
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            i = text.find("\n", i)
            i = n if i < 0 else i
        elif text.startswith("/*", i):
            i = text.find("*/", i + 2)
            i = n if i < 0 else i + 2
        elif c == "'":
            i += 1
            while i < n and text[i] != "'":
                i += 2 if text[i] == "\\" else 1
            i += 1
        elif c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            yield text[i + 1:j]
            i = j + 1
        else:
            i += 1


def charset():
    chars = {chr(c) for c in range(0x20, 0x7F)} | set(EXTRA)
    for src in SOURCES:
        path = ROOT / src
        for lit in string_literals(path.read_text(encoding="utf-8")):
            chars |= {ch for ch in lit if ord(ch) > 0x7E}
    return checked(chars)


def checked(chars):
    bad = [ch for ch in chars if not RANGE_START <= ord(ch) < RANGE_START + 0x10000]
    assert not bad, f"characters outside one sparse cmap range: {bad}"
    return sorted(chars, key=ord)


def gb2312():
    chars = set()
    for hi in range(0xA1, 0xF8):
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                pass
    return chars


def render(font, ch):
    """(box_w, box_h, ofs_x, ofs_y, adv_w16, 4bpp nibbles)"""
    adv16 = round(font.getlength(ch) * 16)
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
    w, h = x1 - x0, y1 - y0
    if w <= 0 or h <= 0:
        return 0, 0, 0, 0, adv16, []
    im = Image.new("L", (w, h), 0)
    ImageDraw.Draw(im).text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
    nib = [(v * 15 + 127) // 255 for v in im.tobytes()]
    return w, h, x0, -y1, adv16, nib


def pack(nibbles):
    if len(nibbles) % 2:
        nibbles = nibbles + [0]
    return bytes((nibbles[i] << 4) | nibbles[i + 1] for i in range(0, len(nibbles), 2))


def font_c(path, size, chars, blob=None, unicode_name=None):
    """C source of one font. With blob (a bytearray) the bitmap is appended there instead of
    being written into the C file, and unicode_name names a code point list shared by all FULL
    sizes. lv_font_fmt_txt addresses at most 1 MB of bitmap per font, so a bigger font is split
    into parts chained with .fallback (the first part is the one app code uses)."""
    font = ImageFont.truetype(str(path), size)
    ascent, descent = font.getmetrics()
    parts, cur, cur_len = [], [], 0
    for ch in chars:
        w, h, ox, oy, adv16, nib = render(font, ch)
        assert adv16 < 4096 and w < 256 and h < 256 and -128 <= ox < 128 and -128 <= oy < 128, ch
        data = pack(nib)  # every glyph starts on a byte boundary, rows continue without padding
        if cur and cur_len + len(data) >= BITMAP_LIMIT:
            parts.append(cur)
            cur, cur_len = [], 0
        cur.append((ch, adv16, w, h, ox, oy, data))
        cur_len += len(data)
    parts.append(cur)
    assert blob is not None or len(parts) == 1, f"{size}px inline font over {BITMAP_LIMIT} bytes"
    names = [f"app_font_{size}" + (f"_p{k}" if k else "") for k in range(len(parts))]
    if unicode_name is None:
        unicode_name = f"app_font_{size}_unicode"
        out = unicode_list(unicode_name, [ord(ch) - RANGE_START for ch in chars])
    else:
        out = []
    firsts = [sum(len(p) for p in parts[:k]) for k in range(len(parts))]
    total = 0
    for k in reversed(range(len(parts))):   # fallback targets first
        part, name = parts[k], names[k]
        bitmap = b"".join(g[6] for g in part)
        total += len(bitmap)
        out.append(f"/* ---- {size}px{f' part {k}' if k else ''}: {len(part)} glyphs, {len(bitmap)} bytes ---- */")
        if blob is None:
            bitmap_ref = f"{name}_bitmap"
            out.append(f"static const uint8_t {name}_bitmap[] = {{")
            for i in range(0, len(bitmap), 24):
                out.append("    " + ", ".join(f"0x{b:02x}" for b in bitmap[i:i + 24]) + ",")
            out.append("};")
        else:
            bitmap_ref = f"app_fonts_cjk + {len(blob)}"
            blob += bitmap
        out.append(f"static const lv_font_fmt_txt_glyph_dsc_t {name}_glyphs[] = {{")
        out.append("    {0},  /* id 0: none */")
        idx, cells = 0, []
        for ch, adv16, w, h, ox, oy, data in part:
            if blob is None:
                out.append(f"    {{.bitmap_index = {idx}, .adv_w = {adv16}, .box_w = {w}, .box_h = {h}, "
                           f".ofs_x = {ox}, .ofs_y = {oy}}},  /* U+{ord(ch):04X} */")
            else:   # thousands of glyphs: positional (bitmap_index, adv_w, box_w, box_h, ofs_x, ofs_y)
                cells.append(f"{{{idx},{adv16},{w},{h},{ox},{oy}}}")
            idx += len(data)
        for i in range(0, len(cells), 8):
            out.append("    " + ",".join(cells[i:i + 8]) + ",")
        out.append("};")
        last = ord(part[-1][0]) - RANGE_START
        ulist = unicode_name + (f" + {firsts[k]}" if firsts[k] else "")
        out.append(f"static const lv_font_fmt_txt_cmap_t {name}_cmaps[] = {{{{")
        out.append(f"    .range_start = 0x{RANGE_START:x}, .range_length = {last + 1}, .glyph_id_start = 1,")
        out.append(f"    .unicode_list = {ulist}, .glyph_id_ofs_list = NULL, .list_length = {len(part)},")
        out.append("    .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY,")
        out.append("}};")
        out.append(f"static const lv_font_fmt_txt_dsc_t {name}_dsc = {{")
        out.append(f"    .glyph_bitmap = {bitmap_ref}, .glyph_dsc = {name}_glyphs, .cmaps = {name}_cmaps,")
        out.append("    .kern_dsc = NULL, .kern_scale = 0, .cmap_num = 1, .bpp = 4, .kern_classes = 0,")
        out.append("    .bitmap_format = LV_FONT_FMT_TXT_PLAIN, .stride = 0,")
        out.append("};")
        fallback = f"&{names[k + 1]}" if k + 1 < len(parts) else "NULL"
        out.append(f"static const lv_font_t {name} = {{")
        out.append("    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,")
        out.append(f"    .line_height = {ascent + descent}, .base_line = {descent}, .subpx = LV_FONT_SUBPX_NONE,")
        out.append("    .underline_position = -1, .underline_thickness = 1,")
        out.append(f"    .dsc = &{name}_dsc, .fallback = {fallback}, .user_data = NULL,")
        out.append("};")
    mid = round(ascent - MID_EM * size)
    out.append(f"const app_font_t app_f{size} = {{ .lv = &{names[0]}, .mid = {mid} }};")
    return out, total


def unicode_list(name, offsets):
    out = [f"static const uint16_t {name}[] = {{"]
    for i in range(0, len(offsets), 16):
        out.append("    " + ", ".join(str(v) for v in offsets[i:i + 16]) + ",")
    out.append("};")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", type=Path, default=next((f for f in L.FONT_CANDIDATES if f.exists()), None))
    args = ap.parse_args()
    if not args.font or not args.font.exists():
        raise SystemExit("no CJK font found; pass --font")
    chars = charset()
    full = checked(set(chars) | gb2312())
    c = ["// main/app_fonts.c —— 由 tools/gen_fonts.py 生成，不要手改。",
         f"// {args.font.name}，4 bpp；字符 = 可打印 ASCII + {', '.join(SOURCES)} 字符串里用到的字；",
         f"// {', '.join(str(s) for s in sorted(FULL))} 号另含 GB2312 全部字符，字形位图在 app_fonts_cjk.bin。",
         '#include "app_fonts.h"', "",
         f'extern const uint8_t app_fonts_cjk[] asm("{BIN_SYMBOL}");', ""]
    c += unicode_list("app_font_full_unicode", [ord(ch) - RANGE_START for ch in full]) + [""]
    blob = bytearray()
    total = 0
    for size in SIZES:
        if size in FULL:
            lines, n = font_c(args.font, size, full, blob, "app_font_full_unicode")
        else:
            lines, n = font_c(args.font, size, chars)
        c += lines + [""]
        total += n
    OUT_C.write_text("\n".join(c), encoding="utf-8")
    OUT_BIN.write_bytes(bytes(blob))
    h = ["// main/app_fonts.h —— 由 tools/gen_fonts.py 生成，不要手改。",
         "#pragma once", "", '#include "lvgl.h"', "",
         "// mid：标签顶边到模拟页文字中线（canvas textBaseline = 'middle'）的距离。",
         "typedef struct {", "    const lv_font_t *lv;", "    int8_t mid;", "} app_font_t;", ""]
    h += [f"extern const app_font_t app_f{s};" for s in SIZES]
    OUT_H.write_text("\n".join(h) + "\n", encoding="utf-8")
    cjk = sum(1 for ch in chars if ord(ch) > 0x7E)
    print(f"{OUT_C.relative_to(ROOT)}: {len(chars)} chars ({cjk} non-ASCII) x {len(SIZES) - len(FULL)} sizes + "
          f"{len(full)} chars x {len(FULL)} sizes, {total / 1024:.1f} KiB bitmaps "
          f"({len(blob) / 1024:.1f} KiB in {OUT_BIN.relative_to(ROOT)})")


if __name__ == "__main__":
    main()
