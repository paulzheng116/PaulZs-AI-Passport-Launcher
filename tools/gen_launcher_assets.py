#!/usr/bin/env python3
"""Generate the Launcher's pixel-art images as RGB565 C arrays.

The layout follows the HTML simulator V0.4 (sim/passport.html, ~/DEV/Hardware/sim):
home = pixel sun on top + GitHub QR card below; list = 8 stepped
cards with 9x9 pixel icons. Everything is pre-rendered so the device draws plain
RGB565 images straight from flash (no RAM-hungry canvas, no runtime CJK font).

Usage (from the repository root):
  uv run --with pillow python tools/gen_launcher_assets.py [--font PATH] [--preview DIR]

Writes main/launcher_assets.c (4-byte aligned pixel data + lv_image_dsc_t) and
main/launcher_assets.h (image declarations + the layout numbers the UI shares).

Fonts: Noto Sans CJK SC / Source Han Sans SC are SIL OFL 1.1.
"""
import argparse
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT_C = ROOT / "main" / "launcher_assets.c"
OUT_H = ROOT / "main" / "launcher_assets.h"
FONT_CANDIDATES = [
    ROOT / "managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf",
]

W, H = 240, 320
C = dict(bg="#000000", s1="#141416", s2="#202126", s3="#30323a", fg="#f4f2ee",
         mut="#8b8f98", dim="#565a63", ink="#0b0b0d")
APPS = [
    ("token", "Token 用量", "#ff71fa"),
    ("eat", "吃什么", "#fce736"),
    ("fish", "敲木鱼", "#9b40e5"),
    ("pomo", "番茄钟", "#fe615c"),
    ("weather", "天气", "#26cfe6"),
    ("remind", "提醒事项", "#0ad569"),
    ("cal", "日历", "#5a6af5"),
    ("settings", "设置", "#b9bec7"),   # 模拟页没有
]
PX = {
    "token":  ["...#.....", "...#.....", "..###....", "#######..", "..###....", "...#...#.", "...#..###", ".......#.", "........."],
    "eat":    [".......#.", "......#.#", ".....#.#.", "....#.#..", "#########", "#########", ".#######.", "..#####..", "...###..."],
    "fish":   [".......##", ".......##", "......#..", "..####...", ".######..", "########.", "########.", "#.....##.", ".######.."],
    "pomo":   ["....#....", "..#.#.#..", "...###...", ".##.#.##.", "#########", "#########", "#########", ".#######.", "..#####.."],
    "weather": ["....#....", ".#.....#.", "...###...", "..#####..", "#.#####.#", "..#####..", "...###...", ".#.....#.", "....#...."],
    "remind": [".#######.", "#.......#", "#......##", "#.....#.#", "#.#..#..#", "#..##...#", "#...#...#", "#.......#", ".#######."],
    "cal":    ["..#...#..", "#########", "#########", "#.......#", "#.#.#.#.#", "#.......#", "#.#.#.#.#", "#.......#", "#########"],
    "settings": ["...###...", ".#.###.#.", "..#####..", "###...###", "###...###", "###...###", "..#####..", ".#.###.#.", "...###..."],
    "down":   ["#####", ".###.", "..#.."],
    "right":  ["#..", ".#.", "..#", ".#.", "#.."],
    "spark":  ["..#..", ".....", "#.#.#", ".....", "..#.."],
    "wifi":   [".#####.", "#.....#", "..###..", ".#...#.", "...#..."],
}
QR = ['1111111011111100101111111', '1000001000011000101000001', '1011101010000111001011101', '1011101010000100001011101', '1011101010100111101011101', '1000001001001010001000001', '1111111010101010101111111', '0000000000001001000000000', '1111001010100010110011101', '0100100110010010100100010', '0111111011110010011100000', '1101100101111101010001100', '0011011011111110011010111', '0001010111001011001110001', '0110011111001100110010110', '1011110111000010001110001', '0011001100010100111111111', '0000000011111110100010101', '1111111000001010101010111', '1000001000110001100010001', '1011101001010010111111011', '1011101011010100011011111', '1011101010110001011010110', '1000001010010101001010100', '1111111011010110001111111']
AVATAR = PX["weather"]
AVATAR_PAL = {"#": "#ffbb36"}
# Placement on screen (device code must use the same numbers).
LIST_TOP, ROW_H, CARD_X = 32, 54, 10
HINT_Y = 303  # top of the "▼ 应用" hint image
PLACEHOLDER_X, PLACEHOLDER_Y = 40, 100

# Shared with tools/gen_app_assets.py (app screens).
U = 4                       # illustration grid of the sim (pcell / pline / pblob / pring)
GREEN, YELLOW = "#0ad569", "#fce736"
F5 = {
    "0": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
    "2": [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
    "3": ["####.", "....#", "....#", ".###.", "....#", "....#", "####."],
    "4": ["...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."],
    "5": ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
    "6": [".###.", "#....", "#....", "####.", "#...#", "#...#", ".###."],
    "7": ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
    "8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
    "9": [".###.", "#...#", "#...#", ".####", "....#", "....#", ".###."],
    ",": ["..", "..", "..", "..", "..", ".#", "#."],
    "+": [".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."],
    "x": [".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "....."],  # ×
    ":": [".", "#", ".", ".", ".", "#", "."],
    ".": [".", ".", ".", ".", ".", ".", "#"],
    "M": ["#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"],
    "K": ["#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"],
    "°": ["###", "#.#", "###", "...", "...", "...", "..."],
    "-": ["...", "...", "...", "###", "...", "...", "..."],  # 模拟页没有，负温度用
    "%": ["##..#", "##..#", "...#.", "..#..", ".#...", "#..##", "#..##"],  # 模拟页没有，额度用
}
F3 = {
    "0": ["###", "#.#", "#.#", "#.#", "###"], "1": [".#.", "##.", ".#.", ".#.", "###"],
    "2": ["###", "..#", "###", "#..", "###"], "3": ["###", "..#", ".##", "..#", "###"],
    "4": ["#.#", "#.#", "###", "..#", "..#"], "5": ["###", "#..", "###", "..#", "###"],
    "6": ["###", "#..", "###", "#.#", "###"], "7": ["###", "..#", "..#", ".#.", ".#."],
    "8": ["###", "#.#", "###", "#.#", "###"], "9": ["###", "#.#", "###", "..#", "###"],
    ":": [".", "#", ".", "#", "."], ".": [".", ".", ".", ".", "#"], "°": ["##", "##", "..", "..", ".."],
    "-": ["...", "...", "###", "...", "..."],  # 模拟页没有，负温度用
}


def jsround(v):
    return math.floor(v + 0.5)


class Pen:
    def __init__(self, w, h, font_path, bg=None):
        self.im = Image.new("RGB", (w, h), bg or C["bg"])
        self.d = ImageDraw.Draw(self.im)
        self.font_path = font_path

    def rect(self, x, y, w, h, col):
        if w > 0 and h > 0:
            self.d.rectangle([x, y, x + w - 1, y + h - 1], fill=col)

    def step_fill(self, x, y, w, h, r, col, u=2):
        k = max(0, min(r // u, min(w, h) // (2 * u)))
        self.rect(x, y + k * u, w, h - 2 * k * u, col)
        for i in range(k):
            t = k - i - 0.5
            dx = jsround(k - math.sqrt(max(0, k * k - t * t))) * u
            self.rect(x + dx, y + i * u, w - 2 * dx, u, col)
            self.rect(x + dx, y + h - (i + 1) * u, w - 2 * dx, u, col)

    def rr(self, x, y, w, h, r, fill=None, stroke=None, lw=2):
        if stroke:
            self.step_fill(x, y, w, h, r, stroke)
            if fill:
                self.step_fill(x + lw, y + lw, w - 2 * lw, h - 2 * lw, max(0, r - lw), fill)
        elif fill:
            self.step_fill(x, y, w, h, r, fill)

    def pix(self, name, x, y, s, col):
        x, y = jsround(x), jsround(y)
        for r, row in enumerate(PX[name]):
            for k, ch in enumerate(row):
                if ch == "#":
                    self.rect(x + k * s, y + r * s, s, s, col)

    def pix_c(self, name, cx, cy, s, col):
        g = PX[name]
        self.pix(name, cx - len(g[0]) * s / 2, cy - len(g) * s / 2, s, col)

    def pcell(self, gx, gy, col):
        self.rect(gx * U, gy * U, U, U, col)

    def pline(self, x0, y0, x1, y1, col):
        gx, gy, tx, ty = jsround(x0 / U), jsround(y0 / U), jsround(x1 / U), jsround(y1 / U)
        dx, dy = abs(tx - gx), -abs(ty - gy)
        sx, sy = (1 if gx < tx else -1), (1 if gy < ty else -1)
        err = dx + dy
        while True:
            self.pcell(gx, gy, col)
            if gx == tx and gy == ty:
                break
            e2 = 2 * err
            if e2 >= dy:
                err += dy
                gx += sx
            if e2 <= dx:
                err += dx
                gy += sy

    def pblob(self, cx, cy, rx, ry, col, top, bottom):
        gx, gy = jsround(cx / U), jsround(cy / U)
        for j in range(-ry, ry + 1):
            for i in range(-rx, rx + 1):
                if i * i / (rx * rx) + j * j / (ry * ry) <= 1.05:
                    self.pcell(gx + i, gy + j, top if j < -ry / 2 else bottom if j > ry / 2 else col)

    def pnum(self, text, x, cy, s, col, align="center", font=None):
        gs = [(font or F5)[ch] for ch in text]
        w = sum(len(g[0]) for g in gs) + len(gs) - 1
        x0 = jsround(x - w * s / 2) if align == "center" else x
        y0 = jsround(cy - len(gs[0]) * s / 2)
        for g in gs:
            for r, row in enumerate(g):
                for k, ch in enumerate(row):
                    if ch == "#":
                        self.rect(x0 + k * s, y0 + r * s, s, s, col)
            x0 += (len(g[0]) + 1) * s

    def text(self, t, x, y, size, col, align="left"):
        font = ImageFont.truetype(str(self.font_path), size)
        # Canvas textBaseline="middle" centres the em box; for CJK fonts the em box
        # spans baseline-0.88em .. baseline+0.12em, so the baseline sits 0.38em below.
        anchor = {"left": "ls", "center": "ms", "right": "rs"}[align]
        base = (x, y + 0.38 * size)
        self.d.text(base, t, font=font, fill=col, anchor=anchor)
        ink = Image.new("L", self.im.size, 0)
        ImageDraw.Draw(ink).text(base, t, font=font, fill=255, anchor=anchor)
        return ink.getbbox()  # inked pixels only: (x0, y0, x1, y1), x1/y1 exclusive


def hero(font):
    p = Pen(W, H, font)
    x0, y0, s = 75, 28, 10
    for r, row in enumerate(AVATAR):
        for k, ch in enumerate(row):
            if ch != ".":
                p.rect(x0 + k * s, y0 + r * s, s, s, AVATAR_PAL[ch])
    qx, qy, mod, pad = 47, 132, 5, 10
    card = len(QR) * mod + pad * 2
    p.rr(qx, qy, card, card, 12, "#ffffff")
    for r, row in enumerate(QR):
        for k, ch in enumerate(row):
            if ch == "1":
                p.rect(qx + pad + k * mod, qy + pad + r * mod, mod, mod, "#111214")
    url_box = p.text("GitHub", W / 2, 292, 15, C["fg"], "center")
    return p.im, url_box


def hint(font):
    # "▼ 应用" at its resting position (top of the bob), cropped to start at HINT_Y.
    p = Pen(W, H, font)
    p.pix("down", 101, 306, 2, C["dim"])
    ink = p.text("应用", W / 2 + 8, 309, 10, C["dim"], "center")
    assert ink[1] >= HINT_Y and ink[3] <= HINT_Y + 12, ink
    return p.im.crop((96, HINT_Y, 144, HINT_Y + 12))


def card(font, idx, selected):
    app_id, name, col = APPS[idx]
    p = Pen(220, 48, font)
    p.rr(0, 0, 220, 48, 13, C["s2"] if selected else C["s1"], col if selected else None, 2)
    p.pix_c(app_id, 36 - CARD_X, 24, 3, col)
    p.text(name, 62 - CARD_X, 24, 14, C["fg"], "left")
    if selected:
        p.pix("right", 212 - CARD_X, 19, 2, col)
    return p.im


def placeholder(font, idx):
    app_id, name, col = APPS[idx]
    p = Pen(160, 120, font)
    p.pix_c(app_id, 80, 36, 6, col)
    p.text(name, 80, 96, 18, C["fg"], "center")
    return p.im


def rgb565(im):
    return [((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3) for r, g, b in im.get_flattened_data()]


def image_c(symbol, im, fmt):
    """C source lines for one const image (RGB565 from an RGB image, A8 from an L image) and its byte size."""
    if fmt == "A8":
        assert im.mode == "L", symbol
        data, ctype, cf, stride, per, width = list(im.tobytes()), "uint8_t", "LV_COLOR_FORMAT_A8", im.width, 24, 2
    else:
        assert im.mode == "RGB", symbol
        data, ctype, cf, stride, per, width = rgb565(im), "uint16_t", "LV_COLOR_FORMAT_RGB565", im.width * 2, 16, 4
    lines = [f"static const {ctype} s_{symbol}_px[{len(data)}] __attribute__((aligned(4))) = {{"]
    for i in range(0, len(data), per):
        lines.append("    " + ",".join(f"0x{v:0{width}x}" for v in data[i:i + per]) + ",")
    lines += ["};",
              f"const lv_image_dsc_t {symbol} = {{",
              f"    .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = {cf},",
              f"                .w = {im.width}, .h = {im.height}, .stride = {stride} }},",
              f"    .data_size = sizeof(s_{symbol}_px), .data = (const uint8_t *)s_{symbol}_px,",
              "};", ""]
    return lines, len(data) * (1 if fmt == "A8" else 2)


def write_sources(images):
    names = list(images)
    h = ["// Generated by tools/gen_launcher_assets.py — do not edit by hand.",
         "#pragma once", "", '#include "lvgl.h"', "",
         f"#define LAUNCHER_APP_COUNT {len(APPS)}"]
    h += [f"#define LAUNCHER_APP_{a.upper()} {i}" for i, (a, _, _) in enumerate(APPS)]
    h += [f"#define LAUNCHER_LIST_TOP {LIST_TOP}", f"#define LAUNCHER_ROW_H {ROW_H}",
          f"#define LAUNCHER_CARD_X {CARD_X}", f"#define LAUNCHER_HINT_X 96",
          f"#define LAUNCHER_HINT_Y {HINT_Y}", f"#define LAUNCHER_PLACEHOLDER_X {PLACEHOLDER_X}",
          f"#define LAUNCHER_PLACEHOLDER_Y {PLACEHOLDER_Y}", ""]
    h += [f"extern const lv_image_dsc_t launcher_img_{n};" for n in names]
    h += ["", "// Indexed by app: card_*[i][selected], app placeholder art.",
          "extern const lv_image_dsc_t *const launcher_card_img[LAUNCHER_APP_COUNT][2];",
          "extern const lv_image_dsc_t *const launcher_app_img[LAUNCHER_APP_COUNT];", ""]
    OUT_H.write_text("\n".join(h), encoding="utf-8")

    c = ["// Generated by tools/gen_launcher_assets.py — do not edit by hand.",
         "// Little-endian RGB565 / A8 pixel art for the Launcher (layout: sim V0.4).",
         '#include "launcher_assets.h"', ""]
    total = 0
    for n in names:
        lines, size = image_c(f"launcher_img_{n}", *images[n])
        c += lines
        total += size
    c.append("const lv_image_dsc_t *const launcher_card_img[LAUNCHER_APP_COUNT][2] = {")
    c += [f"    {{ &launcher_img_card_{a}_0, &launcher_img_card_{a}_1 }}," for a, _, _ in APPS]
    c.append("};")
    c.append("const lv_image_dsc_t *const launcher_app_img[LAUNCHER_APP_COUNT] = {")
    c += [f"    &launcher_img_app_{a}," for a, _, _ in APPS]
    c.append("};")
    OUT_C.write_text("\n".join(c) + "\n", encoding="utf-8")
    return total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", type=Path, default=next((f for f in FONT_CANDIDATES if f.exists()), None))
    ap.add_argument("--preview", type=Path)
    args = ap.parse_args()
    if not args.font or not args.font.exists():
        raise SystemExit("no CJK font found; pass --font")
    print("font:", args.font.name)

    images = {}
    hero_im, url_box = hero(args.font)
    # The hint bobs 0..+2 px downwards; at rest it must stay clear of the URL text.
    assert HINT_Y >= url_box[3], (url_box, HINT_Y)
    images["hero"] = hero_im
    images["hint"] = hint(args.font)
    for i, (app_id, _, _) in enumerate(APPS):
        images[f"card_{app_id}_0"] = card(args.font, i, False)
        images[f"card_{app_id}_1"] = card(args.font, i, True)
        images[f"app_{app_id}"] = placeholder(args.font, i)
    images = {n: (im, "RGB565") for n, im in images.items()}

    total = write_sources(images)
    print(f"{len(images)} images, {total / 1024:.0f} KiB -> {OUT_C.relative_to(ROOT)}, {OUT_H.relative_to(ROOT)}")

    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        img = {n: im for n, (im, _) in images.items()}
        home = img["hero"].copy()
        home.paste(img["hint"], (96, HINT_Y))  # resting position
        lst = Image.new("RGB", (W, H), C["bg"])
        for i, (app_id, _, _) in enumerate(APPS):
            y = LIST_TOP + i * ROW_H
            if y < H:
                lst.paste(img[f"card_{app_id}_{int(i == 0)}"], (CARD_X, y))
        app = Image.new("RGB", (W, H), C["bg"])
        app.paste(img["app_eat"], (PLACEHOLDER_X, PLACEHOLDER_Y))
        sheet = Image.new("RGB", (W * 3 + 40, H), "#333333")
        for i, im in enumerate((home, lst, app)):
            sheet.paste(im, (i * (W + 20), 0))
        sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(args.preview / "launcher-preview.png")
        print("preview:", args.preview / "launcher-preview.png")


if __name__ == "__main__":
    main()
