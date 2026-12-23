#!/usr/bin/env python3
"""Generate the pixel-art images of the apps (敲木鱼 / 番茄钟 / 吃什么, plus the pixel digits and icons of
Token 用量 / 天气 / 提醒事项 / 日历).

Ports the HTML simulator V0.4 screens (sim/passport.html, ~/DEV/Hardware/sim) to
pre-rendered images, like tools/gen_launcher_assets.py does for the Launcher:
RGB565 for fixed-colour art, A8 (alpha only, coloured at runtime with
image_recolor) for text whose colour or content varies. Shares the drawing
helpers, palette and fonts of gen_launcher_assets.py.

Copy differences from the sim (no clock on the device yet):
  敲木鱼「今日 / 累计」 -> 「本次 / 累计」 (decided 2026-12-10)
  番茄钟「今天完成 N 个」 -> 「本次完成 N 个」
  吃什么 no longer picks the meal from the time of day

Usage (from the repository root):
  uv run --with pillow python tools/gen_app_assets.py [--font PATH] [--preview DIR]

Writes main/app_assets.c and main/app_assets.h.
"""
import argparse
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_launcher_assets as L  # noqa: E402

ROOT = L.ROOT
OUT_C = ROOT / "main" / "app_assets.c"
OUT_H = ROOT / "main" / "app_assets.h"
W, H, C, U = L.W, L.H, L.C, L.U
APP_COL = {a: col for a, _, col in L.APPS}
FISH_TEXT = "#b97af0"            # tcolor('fish')
POMO = APP_COL["pomo"]
EAT = APP_COL["eat"]
BURST = ["#fce736", "#fe615c", "#0ad569", "#26cfe6", "#ff71fa"]
HINT_BOX = (20, 300, 220, 316)   # hint(t): 10 px dim text centred on (120, 308)

# 敲木鱼 placement
FISH_LABEL_BOX = (80, 34, 160, 50)
FISH_COMBO_LABEL_BOX = (84, 266, 120, 286)
FISH_NUM_CY = 74
FISH_COMBO_X, FISH_COMBO_CY = 126, 276
FISH_FLOAT_W, FISH_FLOAT_H = 64, 20
FISH_FLOAT_Y0, FISH_FLOAT_RISE = 128, 46
FISH_ANIM_FPS = 60

# 番茄钟
POMO_TITLE_CY, POMO_TIME_CY, POMO_STATE_CY, POMO_COUNT_CY = 42, 146, 182, 282
POMO_COUNT_MAX = 99
POMO_LENGTHS = [15, 25, 45, 60]

# 吃什么
MEALS = [
    ("早餐", ["肠粉", "豆浆油条", "煎饼果子", "鲜肉包子", "牛肉粉", "三明治", "皮蛋瘦肉粥", "鸡蛋灌饼"]),
    ("午餐", ["猪脚饭", "烧腊饭", "黄焖鸡", "牛肉面", "麻辣烫", "酸菜鱼", "沙县小吃", "轻食沙拉", "寿司", "螺蛳粉"]),
    ("晚餐", ["潮汕牛肉火锅", "湘菜", "烤鱼", "日料", "椰子鸡", "披萨", "煲仔饭", "烧烤", "粤菜", "韩式炸鸡"]),
    ("夜宵", ["烧烤", "小龙虾", "砂锅粥", "干炒牛河", "关东煮", "泡面", "糖水", "生蚝"]),
]
EAT_CARD = (12, 66, 216, 188)
EAT_SEL = (20, 140, 200, 40)
EAT_CHIP_CY, EAT_LINE_CY = 42, 276
EAT_BIG_H, EAT_SMALL_H = 28, 22

GLYPHS = "0123456789,:x.MK^-%"   # index order shared with main/pixel_num.c ('^' is °)
GLYPH_KEY = {",": "comma", ":": "colon", "x": "times", ".": "dot", "^": "deg", "-": "minus", "%": "percent"}

# 天气 / 提醒事项的像素图标（照模拟页 PX；sun 即天气应用图标）
WX_KINDS = ["sun", "partly", "cloud", "rain"]   # order of wx_kind_t in main/info_logic.h
PX_EXTRA = {
    "sun": L.PX["weather"],
    "cloud": [".........", ".........", "...##....", "..####.#.", ".#######.", "#########", "#########", ".#######.", "........."],
    "rain": ["...##....", "..####.#.", ".#######.", "#########", ".#######.", ".........", ".#..#..#.", "#..#..#..", "........."],
    "partly": ["...#.....", ".#.#.#...", "..###....", "#####....", "..##..##.", ".#..#####", "...######", "..#######", "...######"],
    "boxOff": [".#######.", "#.......#", "#.......#", "#.......#", "#.......#", "#.......#", "#.......#", "#.......#", ".#######."],
    "boxOn": [".#######.", "#########", "#########", "#######.#", "##.###.##", "###.#.###", "####.####", "#########", ".#######."],
}


# ---------- helpers ----------
def ctext(font, t, size, col, h, a8=False, bg=None):
    """Text centred on the strip's middle (canvas textBaseline="middle"), cropped
    symmetrically around x = 120 so the device places it at (120 - w/2, cy - h/2)."""
    p = L.Pen(W, h, font, bg)
    ink = p.text(t, W / 2, h / 2, size, "#ffffff" if a8 else col, "center")
    assert ink and ink[1] >= 0 and ink[3] <= h, (t, ink, h)
    half = math.ceil(max(W / 2 - ink[0], ink[2] - W / 2))
    im = p.im.crop((W // 2 - half, 0, W // 2 + half, h))
    return im.convert("L") if a8 else im


def boxed_text(font, t, cx, cy, size, col, box):
    p = L.Pen(W, H, font)
    ink = p.text(t, cx, cy, size, col, "center")
    assert box[0] <= ink[0] and box[1] <= ink[1] and ink[2] <= box[2] and ink[3] <= box[3], (t, ink, box)
    return p.im.crop(box)


def hint(font, t):
    return boxed_text(font, t, W / 2, 308, 10, C["dim"], HINT_BOX)


def glyph(font_map, ch, s, col, a8=False):
    g = font_map["°" if ch == "^" else ch]
    im = Image.new("L" if a8 else "RGB", (len(g[0]) * s, len(g) * s), 0 if a8 else C["bg"])
    d = ImageDraw.Draw(im)
    for r, row in enumerate(g):
        for k, c in enumerate(row):
            if c == "#":
                d.rectangle([k * s, r * s, k * s + s - 1, r * s + s - 1], fill=255 if a8 else col)
    return im


# ---------- 敲木鱼 ----------
def fish_cells():
    rx, ry, out = 16, 11, []
    for j in range(-ry, ry + 1):
        for i in range(-rx, rx + 1):
            d = i * i / (rx * rx) + j * j / (ry * ry)
            if d > 1:
                continue
            if (j == 3 and -13 <= i <= 5) or (5 <= i <= 7 and 2 <= j <= 4):
                continue  # the slit is cut out
            hx, hy = (i + rx * .4) / (rx * .3), (j + ry * .5) / (ry * .2)
            col = "#9b40e5"
            if d > .8:
                col = "#5e2496"
            elif hx * hx + hy * hy <= 1:
                col = "#d6a8ff"
            elif i / rx * .45 + j / ry > .55:
                col = "#7a30c0"
            out.append((i, j, col))
    return out


def fish_scene(font, since):
    """Fish + mallet + spark, `since` seconds after a knock (sim fish.draw)."""
    p = L.Pen(W, H, font)
    gx, gy = 29, 49 + (1 if since < .09 else 0)
    for i in range(-13, 14):
        p.pcell(gx + i, 61, "#24103a")
    for i in range(-9, 10):
        p.pcell(gx + i, 62, "#160a24")
    for i, j, col in fish_cells():
        p.pcell(gx + i, gy + j, col)
    swing = since / .07 if since < .07 else 1 - (since - .07) / .15 if since < .22 else 0
    ang, px, py, length = -0.39 - swing * 0.66, 232, 196, 96
    hx, hy = px + math.sin(ang) * length, py - math.cos(ang) * length
    p.pline(px, py, hx, hy, "#cdb996")
    p.pblob(hx, hy, 4, 3, "#f4e6c8", "#fffaf0", "#cdb996")
    if since < .14:
        p.pix("spark", 108, 140, U, L.YELLOW)
    return p.im


def fish_frames(font):
    """Distinct frames of the 220 ms knock, cropped to one shared box, plus their start times."""
    timeline = [(round(k * 1000 / FISH_ANIM_FPS), fish_scene(font, k / FISH_ANIM_FPS))
                for k in range(int(.22 * FISH_ANIM_FPS) + 1)]
    timeline.append((220, fish_scene(font, 1.0)))
    box = None
    for _, im in timeline:
        b = im.getbbox()
        box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    frames, starts, seq = [], [], []
    for ms, im in timeline:
        crop = im.crop(box)
        key = crop.tobytes()
        idx = next((n for n, f in enumerate(frames) if f.tobytes() == key), None)
        if idx is None:
            frames.append(crop)
            idx = len(frames) - 1
        if not seq or seq[-1] != idx:
            starts.append(ms)
            seq.append(idx)
    return box, frames, starts, seq


def fish_float(font):
    """「功德 +1」 as an alpha mask (drawn with image_recolor, faded with image_opa)."""
    p = L.Pen(FISH_FLOAT_W, FISH_FLOAT_H, font)
    cx, cy = FISH_FLOAT_W // 2, FISH_FLOAT_H // 2
    ink = p.text("功德", cx - 13, cy, 12, "#ffffff", "center")
    p.pnum("+1", cx + 14, cy, 2, "#ffffff")
    assert ink[0] >= 0 and ink[1] >= 0 and ink[3] <= FISH_FLOAT_H, ink
    return p.im.convert("L")


# ---------- 番茄钟 ----------
def pill(col):
    p = L.Pen(60, 16, None)
    p.rr(0, 0, 60, 16, 4, col)
    return p.im


def toast(font, msg, col):
    p = L.Pen(W, 24, font)
    width = min(228, math.ceil(ImageFont.truetype(str(font), 12).getlength(msg)) + 28)
    p.rr(L.jsround((W - width) / 2), 2, width, 21, 10, C["s3"])
    p.text(msg, W / 2, 12.5, 12, col, "center")
    return p.im


def ring_cells():
    """Same geometry as main/pomo_logic.c pomo_ring_build (sim pring(120, 152, 88, 74))."""
    out = []
    for gy in range(16, 16 + 46):
        for gx in range(8, 8 + 46):
            dx, dy = gx * 4 + 2 - 120, gy * 4 + 2 - 152
            d = math.hypot(dx, dy)
            if 74 <= d <= 88:
                a = math.atan2(dx, -dy)
                out.append((gx, gy, (a + 2 * math.pi if a < 0 else a) / (2 * math.pi)))
    return out


# ---------- 吃什么 ----------
def chips(font, idx):
    f = ImageFont.truetype(str(font), 11)
    labels = [m for m, _ in MEALS]
    ws = [f.getlength(t) + 18 for t in labels]
    total = sum(ws) + (len(labels) - 1) * 6
    p = L.Pen(W, 20, font)
    x = (W - total) / 2
    for i, t in enumerate(labels):
        on = i == idx
        p.rr(L.jsround(x), 0, L.jsround(ws[i]), 20, 10, EAT if on else C["s1"])
        p.text(t, x + ws[i] / 2, 10, 11, C["ink"] if on else C["mut"], "center")
        x += ws[i] + 6
    return p.im


def eat_card():
    p = L.Pen(EAT_CARD[2], EAT_CARD[3], None)
    p.rr(0, 0, EAT_CARD[2], EAT_CARD[3], 18, C["s1"])
    return p.im


def eat_selbox(done):
    p = L.Pen(EAT_SEL[2], EAT_SEL[3], None, C["s1"])
    p.rr(0, 0, EAT_SEL[2], EAT_SEL[3], 12, C["s2"], EAT if done else None, 2)
    return p.im


# ---------- output ----------
def write_sources(images, tables, defines):
    h = ["// Generated by tools/gen_app_assets.py — do not edit by hand.",
         "#pragma once", "", '#include "lvgl.h"', '#include "pixel_num.h"', "", "#include <stdint.h>", ""]
    h += [f"#define {k} {v}" for k, v in defines]
    h += [""] + [f"extern const lv_image_dsc_t app_img_{n};" for n in images] + [""]
    h += [decl for decl, _ in tables] + [""]
    OUT_H.write_text("\n".join(h), encoding="utf-8")

    c = ["// Generated by tools/gen_app_assets.py — do not edit by hand.",
         "// RGB565 / A8 pixel art for 敲木鱼 / 番茄钟 / 吃什么 (layout: sim V0.4).",
         '#include "app_assets.h"', ""]
    total = 0
    for n, (im, fmt) in images.items():
        lines, size = L.image_c(f"app_img_{n}", im, fmt)
        c += lines
        total += size
    for _, body in tables:
        c += body + [""]
    OUT_C.write_text("\n".join(c) + "\n", encoding="utf-8")
    return total


def ptr_table(decl, refs):
    """`decl` like 'const lv_image_dsc_t *const name[N]'; refs: image names or None."""
    body = [f"{decl} = {{"]
    body += [f"    {'&app_img_' + r if r else 'NULL'}," for r in refs]
    body.append("};")
    return f"extern {decl};", body


def glyph_set(images, name, font_map, s, col, chars, a8=False):
    refs = []
    for ch in GLYPHS:
        if ch in chars:
            key = GLYPH_KEY.get(ch, ch)
            images[f"{name}_{key}"] = (glyph(font_map, ch, s, col, a8), "A8" if a8 else "RGB565")
            refs.append(f"{name}_{key}")
        else:
            refs.append(None)
    return ptr_table(f"const lv_image_dsc_t *const app_glyph_{name}[PIXEL_GLYPHS]", refs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", type=Path, default=next((f for f in L.FONT_CANDIDATES if f.exists()), None))
    ap.add_argument("--preview", type=Path)
    args = ap.parse_args()
    if not args.font or not args.font.exists():
        raise SystemExit("no CJK font found; pass --font")
    font = args.font
    print("font:", font.name)

    images, tables = {}, []
    hexcol = lambda col: "0x" + col[1:]  # noqa: E731
    defines = [
        ("APP_COL_FG", hexcol(C["fg"])), ("APP_COL_MUT", hexcol(C["mut"])), ("APP_COL_DIM", hexcol(C["dim"])),
        ("APP_COL_S2", hexcol(C["s2"])), ("APP_COL_INK", hexcol(C["ink"])),
        ("APP_COL_GREEN", hexcol(L.GREEN)), ("APP_COL_YELLOW", hexcol(L.YELLOW)),
        ("APP_COL_S1", hexcol(C["s1"])), ("APP_COL_S3", hexcol(C["s3"])),
        ("APP_COL_TOKEN", hexcol(APP_COL["token"])), ("APP_COL_SETTINGS", hexcol(APP_COL["settings"])),
        ("APP_COL_POMO", hexcol(POMO)), ("APP_COL_EAT", hexcol(EAT)), ("APP_COL_FISH_TEXT", hexcol(FISH_TEXT)),
        ("APP_COL_WEATHER", hexcol(APP_COL["weather"])), ("APP_COL_REMIND", hexcol(APP_COL["remind"])),
        ("APP_COL_CAL", hexcol(APP_COL["cal"])), ("APP_COL_CAL_TEXT", "0x8792f8"),   # tcolor('cal')
        ("APP_COL_CAL_CARD_LABEL", "0xdfe3ff"), ("APP_COL_CAL_CARD_SUB", "0xeef0ff"),  # 日历「下一个」卡片上的字
        ("APP_COL_NOW_LINE", "0xfe615c"), ("APP_COL_WHITE", "0xffffff"),
        ("APP_HINT_X", HINT_BOX[0]), ("APP_HINT_Y", HINT_BOX[1]),
    ]

    # Shared pixel digits.
    tables.append(glyph_set(images, "big", L.F5, 5, C["fg"], "0123456789,:"))
    tables.append(glyph_set(images, "combo", L.F5, 3, FISH_TEXT, "0123456789x"))
    tables.append(glyph_set(images, "pill", L.F3, 2, None, "0123456789:.^-", a8=True))   # 状态栏时钟 / 小数字
    tables.append(glyph_set(images, "huge", L.F5, 6, None, "0123456789,.MK^-%", a8=True))  # Token / 天气大数字

    # 天气图标（大 ×6、三天 ×3、逐小时 ×2）和提醒勾选框（×2），A8，颜色由代码给
    def px_a8(rows, s):
        im = Image.new("L", (len(rows[0]) * s, len(rows) * s), 0)
        d = ImageDraw.Draw(im)
        for r, row in enumerate(rows):
            for k, ch in enumerate(row):
                if ch == "#":
                    d.rectangle([k * s, r * s, k * s + s - 1, r * s + s - 1], fill=255)
        return im
    for sc in (6, 3, 2):
        for kind in WX_KINDS:
            images[f"wx_{kind}_{sc}"] = (px_a8(PX_EXTRA[kind], sc), "A8")
        tables.append(ptr_table(f"const lv_image_dsc_t *const app_wx_{sc}[{len(WX_KINDS)}]",
                                [f"wx_{kind}_{sc}" for kind in WX_KINDS]))
    images["remind_box_off"] = (px_a8(PX_EXTRA["boxOff"], 2), "A8")
    images["remind_box_on"] = (px_a8(PX_EXTRA["boxOn"], 2), "A8")

    # 状态栏 Wi-Fi 图标（7×5 像素 × 2，A8，亮 / 灰由代码着色）
    wifi = L.PX["wifi"]
    im = Image.new("L", (len(wifi[0]) * 2, len(wifi) * 2), 0)
    d = ImageDraw.Draw(im)
    for r, row in enumerate(wifi):
        for k, ch in enumerate(row):
            if ch == "#":
                d.rectangle([k * 2, r * 2, k * 2 + 1, r * 2 + 1], fill=255)
    images["status_wifi"] = (im, "A8")

    # 敲木鱼
    box, frames, starts, seq = fish_frames(font)
    assert box[1] > L.jsround(FISH_NUM_CY - 17.5) + 35, box  # the scene never covers the big number
    for i, im in enumerate(frames):
        images[f"fish_frame_{i}"] = (im, "RGB565")
    images["fish_label_session"] = (boxed_text(font, "本次功德", W / 2, 42, 11, C["mut"], FISH_LABEL_BOX), "RGB565")
    images["fish_label_total"] = (boxed_text(font, "累计功德", W / 2, 42, 11, C["mut"], FISH_LABEL_BOX), "RGB565")
    images["fish_combo_label"] = (boxed_text(font, "连击", W / 2 - 18, 276, 14, FISH_TEXT, FISH_COMBO_LABEL_BOX), "RGB565")
    images["fish_hint"] = (hint(font, "确定 敲一下 · ▲▼ 本次 / 累计"), "RGB565")
    images["fish_float"] = (fish_float(font), "A8")
    tables.append(ptr_table("const lv_image_dsc_t *const fish_anim_img[FISH_ANIM_STEPS]", [f"fish_frame_{i}" for i in seq]))
    tables.append(("extern const uint16_t fish_anim_start_ms[FISH_ANIM_STEPS];",
                   ["const uint16_t fish_anim_start_ms[FISH_ANIM_STEPS] = { " + ", ".join(map(str, starts)) + " };"]))
    defines += [
        ("FISH_SCENE_X", box[0]), ("FISH_SCENE_Y", box[1]), ("FISH_ANIM_STEPS", len(seq)),
        ("FISH_LABEL_X", FISH_LABEL_BOX[0]), ("FISH_LABEL_Y", FISH_LABEL_BOX[1]),
        ("FISH_COMBO_LABEL_X", FISH_COMBO_LABEL_BOX[0]), ("FISH_COMBO_LABEL_Y", FISH_COMBO_LABEL_BOX[1]),
        ("FISH_NUM_CY", FISH_NUM_CY), ("FISH_COMBO_X", FISH_COMBO_X), ("FISH_COMBO_CY", FISH_COMBO_CY),
        ("FISH_FLOAT_W", FISH_FLOAT_W), ("FISH_FLOAT_H", FISH_FLOAT_H),
        ("FISH_FLOAT_Y0", FISH_FLOAT_Y0), ("FISH_FLOAT_RISE", FISH_FLOAT_RISE),
    ]
    print(f"fish: scene box {box}, {len(frames)} frames, steps at {starts} ms")

    # 番茄钟
    for n in range(1, POMO_COUNT_MAX + 1):
        images[f"pomo_title_{n}"] = (ctext(font, f"专注 · 第 {n} 个", 12, None, 18, a8=True), "A8")
    images["pomo_title_break"] = (ctext(font, "休息一下", 12, None, 18, a8=True), "A8")
    for n in range(0, POMO_COUNT_MAX + 1):
        images[f"pomo_count_{n}"] = (ctext(font, f"本次完成 {n} 个", 11, None, 16, a8=True), "A8")
    images["pomo_state_run"] = (ctext(font, "进行中", 12, C["mut"], 18), "RGB565")
    images["pomo_state_paused"] = (ctext(font, "已暂停", 12, C["mut"], 18), "RGB565")
    images["pomo_state_break"] = (ctext(font, "5 分钟", 12, C["mut"], 18), "RGB565")
    for m in POMO_LENGTHS:
        images[f"pomo_state_{m}"] = (ctext(font, f"{m} 分钟", 12, C["mut"], 18), "RGB565")
    images["pomo_hint_pause"] = (hint(font, "确定 暂停"), "RGB565")
    images["pomo_hint_start"] = (hint(font, "确定 开始 · ▲▼ 调时长"), "RGB565")
    images["pomo_hint_start_break"] = (hint(font, "确定 开始休息"), "RGB565")
    images["pomo_hint_resume"] = (hint(font, "确定 继续 · ▼ 放弃"), "RGB565")
    images["pomo_pill_focus"] = (pill(POMO), "RGB565")
    images["pomo_pill_break"] = (pill(L.GREEN), "RGB565")
    images["pomo_toast_focus_done"] = (toast(font, "专注完成，休息 5 分钟", L.GREEN), "RGB565")
    images["pomo_toast_break_done"] = (toast(font, "休息结束，继续加油", POMO), "RGB565")
    images["pomo_toast_give_up"] = (toast(font, "已放弃这一个", C["fg"]), "RGB565")
    tables.append(ptr_table("const lv_image_dsc_t *const pomo_title_img[POMO_COUNT_MAX + 1]",
                            [None] + [f"pomo_title_{n}" for n in range(1, POMO_COUNT_MAX + 1)]))
    tables.append(ptr_table("const lv_image_dsc_t *const pomo_count_img[POMO_COUNT_MAX + 1]",
                            [f"pomo_count_{n}" for n in range(0, POMO_COUNT_MAX + 1)]))
    tables.append(("extern const uint8_t pomo_state_minutes[4];",
                   ["const uint8_t pomo_state_minutes[4] = { " + ", ".join(map(str, POMO_LENGTHS)) + " };"]))
    tables.append(ptr_table("const lv_image_dsc_t *const pomo_state_len_img[4]", [f"pomo_state_{m}" for m in POMO_LENGTHS]))
    defines += [("POMO_COUNT_MAX", POMO_COUNT_MAX), ("POMO_TITLE_CY", POMO_TITLE_CY),
                ("POMO_TIME_CY", POMO_TIME_CY), ("POMO_STATE_CY", POMO_STATE_CY), ("POMO_COUNT_CY", POMO_COUNT_CY),
                ("POMO_PILL_X", 90), ("POMO_PILL_Y", 5), ("POMO_PILL_CY", 13)]

    # 吃什么
    names = []
    for _, items in MEALS:
        for t in items:
            if t not in names:
                names.append(t)
    for i, t in enumerate(names):
        images[f"eat_big_{i}"] = (ctext(font, t, 20, None, EAT_BIG_H, a8=True), "A8")
        images[f"eat_small_{i}"] = (ctext(font, t, 15, None, EAT_SMALL_H, a8=True), "A8")
        images[f"eat_done_{i}"] = (ctext(font, f"就吃「{t}」！", 14, None, 20, a8=True), "A8")
    for m in range(len(MEALS)):
        images[f"eat_chips_{m}"] = (chips(font, m), "RGB565")
    images["eat_card"] = (eat_card(), "RGB565")
    images["eat_sel_0"] = (eat_selbox(False), "RGB565")
    images["eat_sel_1"] = (eat_selbox(True), "RGB565")
    images["eat_idle_text"] = (ctext(font, "不知道吃什么，交给它", 13, C["mut"], 18), "RGB565")
    images["eat_spin_text"] = (ctext(font, "转呀转…", 13, EAT, 18), "RGB565")
    images["eat_hint_idle"] = (hint(font, "确定 转一转 · ▲▼ 换餐段"), "RGB565")
    images["eat_hint_done"] = (hint(font, "确定 再转一次 · ▲▼ 换餐段"), "RGB565")
    for key in ("big", "small", "done"):
        tables.append(ptr_table(f"const lv_image_dsc_t *const eat_{key}_img[EAT_ITEM_COUNT]",
                                [f"eat_{key}_{i}" for i in range(len(names))]))
    tables.append(ptr_table("const lv_image_dsc_t *const eat_chips_img[EAT_MEALS]", [f"eat_chips_{m}" for m in range(len(MEALS))]))
    rows = []
    for _, items in MEALS:
        ids = [names.index(t) for t in items]
        rows.append("    { " + ", ".join(map(str, ids + [0] * (10 - len(ids)))) + " },")
    tables.append(("extern const uint8_t eat_menu_items[EAT_MEALS][10];",
                   ["const uint8_t eat_menu_items[EAT_MEALS][10] = {"] + rows + ["};"]))
    tables.append(("extern const uint8_t eat_menu_count[EAT_MEALS];",
                   ["const uint8_t eat_menu_count[EAT_MEALS] = { " + ", ".join(str(len(i)) for _, i in MEALS) + " };"]))
    tables.append(("extern const uint32_t eat_burst_colors[5];",
                   ["const uint32_t eat_burst_colors[5] = { " + ", ".join(hexcol(c) for c in BURST) + " };"]))
    assert max(len(i) for _, i in MEALS) <= 10
    defines += [("EAT_ITEM_COUNT", len(names)), ("EAT_MEALS", len(MEALS)), ("EAT_DEFAULT_MEAL", 1),
                ("EAT_CARD_X", EAT_CARD[0]), ("EAT_CARD_Y", EAT_CARD[1]),
                ("EAT_CARD_W", EAT_CARD[2]), ("EAT_CARD_H", EAT_CARD[3]),
                ("EAT_SEL_X", EAT_SEL[0]), ("EAT_SEL_Y", EAT_SEL[1]),
                ("EAT_CHIPS_Y", EAT_CHIP_CY - 10), ("EAT_LINE_CY", EAT_LINE_CY)]

    total = write_sources(images, tables, defines)
    print(f"{len(images)} images, {total / 1024:.0f} KiB -> {OUT_C.relative_to(ROOT)}, {OUT_H.relative_to(ROOT)}")
    if args.preview:
        preview(args.preview, {n: im for n, (im, _) in images.items()}, box, seq, names)


# ---------- preview (same placement as the firmware) ----------
def paste_a8(dst, mask, x, y, col):
    dst.paste(Image.new("RGB", mask.size, col), (x, y), mask)


def paste_c(dst, im, cy, col=None):
    x, y = W // 2 - im.width // 2, cy - im.height // 2
    if im.mode == "L":
        paste_a8(dst, im, x, y, col)
    else:
        dst.paste(im, (x, y))


def pnum_imgs(dst, img, name, text, font_map, s, x, cy, align="center", col=None):
    gs = [font_map["°" if ch == "^" else ch] for ch in text]
    w = sum(len(g[0]) for g in gs) + len(gs) - 1
    x0 = L.jsround(x - w * s / 2) if align == "center" else x
    y0 = L.jsround(cy - len(gs[0]) * s / 2)
    for ch, g in zip(text, gs):
        im = img[f"{name}_" + GLYPH_KEY.get(ch, ch)]
        if im.mode == "L":
            paste_a8(dst, im, x0, y0, col)
        else:
            dst.paste(im, (x0, y0))
        x0 += (len(g[0]) + 1) * s


def preview(out, img, box, seq, names):
    out.mkdir(parents=True, exist_ok=True)
    screens = []

    fsh = Image.new("RGB", (W, H), C["bg"])
    fsh.paste(img["fish_label_session"], FISH_LABEL_BOX[:2])
    pnum_imgs(fsh, img, "big", "1,280", L.F5, 5, 120, FISH_NUM_CY)
    fsh.paste(img[f"fish_frame_{seq[min(4, len(seq) - 1)]}"], box[:2])
    paste_a8(fsh, img["fish_float"], 70, FISH_FLOAT_Y0 - 30 - FISH_FLOAT_H // 2, FISH_TEXT)
    fsh.paste(img["fish_combo_label"], FISH_COMBO_LABEL_BOX[:2])
    pnum_imgs(fsh, img, "combo", "x12", L.F5, 3, FISH_COMBO_X, FISH_COMBO_CY, "left")
    fsh.paste(img["fish_hint"], HINT_BOX[:2])
    screens.append(fsh)

    for frac, state, hint_key, title, count in ((1.0, "pomo_state_25", "pomo_hint_start", 1, 0),
                                                (0.62, "pomo_state_run", "pomo_hint_pause", 3, 2)):
        pm = Image.new("RGB", (W, H), C["bg"])
        paste_c(pm, img[f"pomo_title_{title}"], POMO_TITLE_CY, POMO)
        d = ImageDraw.Draw(pm)
        for gx, gy, a in ring_cells():
            d.rectangle([gx * 4, gy * 4, gx * 4 + 3, gy * 4 + 3], fill=POMO if a <= frac else C["s2"])
        pnum_imgs(pm, img, "big", "25:00" if frac == 1.0 else "15:31", L.F5, 5, 120, POMO_TIME_CY)
        paste_c(pm, img[state], POMO_STATE_CY)
        for i in range(8):
            d.rectangle([60 + i * 16, 256, 60 + i * 16 + 9, 265], fill=POMO if i < count else C["s2"])
        paste_c(pm, img[f"pomo_count_{count}"], POMO_COUNT_CY, C["mut"])
        pm.paste(img[hint_key], HINT_BOX[:2])
        screens.append(pm)

    for phase in ("idle", "done"):
        et = Image.new("RGB", (W, H), C["bg"])
        meal = 1
        et.paste(img[f"eat_chips_{meal}"], (0, EAT_CHIP_CY - 10))
        et.paste(img["eat_card"], EAT_CARD[:2])
        et.paste(img[f"eat_sel_{int(phase == 'done')}"], EAT_SEL[:2])
        items = [names.index(t) for t in MEALS[meal][1]]
        center = 5 if phase == "done" else 0
        for k in range(-3, 4):
            i = items[(center + k) % len(items)]
            y = 160 + k * 40
            if not (EAT_CARD[1] - 20 < y < EAT_CARD[1] + EAT_CARD[3] + 20):
                continue
            big = k == 0
            im = img[f"eat_{'big' if big else 'small'}_{i}"]
            col = (EAT if phase == "done" else C["fg"]) if big else C["mut"] if abs(k) == 1 else C["dim"]
            mask = Image.new("L", (W, H), 0)
            mask.paste(im, (W // 2 - im.width // 2, y - im.height // 2))
            clip = Image.new("L", (W, H), 0)
            ImageDraw.Draw(clip).rectangle([EAT_CARD[0], EAT_CARD[1], EAT_CARD[0] + EAT_CARD[2] - 1,
                                            EAT_CARD[1] + EAT_CARD[3] - 1], fill=255)
            mask = Image.composite(mask, Image.new("L", (W, H), 0), clip)
            et.paste(Image.new("RGB", (W, H), col), (0, 0), mask)
        if phase == "done":
            paste_c(et, img[f"eat_done_{items[center]}"], EAT_LINE_CY, C["fg"])
            et.paste(img["eat_hint_done"], HINT_BOX[:2])
        else:
            paste_c(et, img["eat_idle_text"], EAT_LINE_CY)
            et.paste(img["eat_hint_idle"], HINT_BOX[:2])
        screens.append(et)

    # Background timer pill and a toast over the status bar (top 24 px).
    bar = Image.new("RGB", (W, 60), C["bg"])
    bar.paste(img["pomo_pill_focus"], (90, 5))
    pnum_imgs(bar, img, "pill", "18:42", L.F3, 2, 120, 13, col=C["ink"])
    bar.paste(img["pomo_toast_focus_done"], (0, 30))
    screens[0].paste(bar.crop((0, 0, W, 24)), (0, 0))
    screens[1].paste(bar.crop((0, 30, W, 54)), (0, 0))

    sheet = Image.new("RGB", (len(screens) * (W + 20) - 20, H), "#333333")
    for i, im in enumerate(screens):
        sheet.paste(im, (i * (W + 20), 0))
    path = out / "apps-preview.png"
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(path)
    print("preview:", path)


if __name__ == "__main__":
    main()
