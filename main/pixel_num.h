// main/pixel_num.h —— 像素数字排版（纯逻辑，host 可测），与模拟页 pnum() 逐像素一致。
//
// 字形图片由 tools/gen_app_assets.py 生成，按 pixel_num_glyph() 的下标存放；
// F5 = 5×7 大字（',' 2 列、':' '.' 1 列、'°' '-' 3 列），F3 = 3×5 小字（':' '.' 1 列、'°' 2 列），
// 字间 1 列。'°' 在 C 字符串里写作 '^'（保持一个字节一个字形）。
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum { PIXEL_F5 = 0, PIXEL_F3 } pixel_font_t;
typedef enum { PIXEL_ALIGN_LEFT = 0, PIXEL_ALIGN_CENTER, PIXEL_ALIGN_RIGHT } pixel_align_t;

#define PIXEL_GLYPHS 19   // '0'..'9', ',', ':', '×'(写作 'x'), '.', 'M', 'K', '°'(写作 '^'), '-', '%'(只有 F5)

// 字符 → 字形下标；不支持的字符返回 -1。
int pixel_num_glyph(char c);
// 字形列数（不含字间距）。
int pixel_num_cols(pixel_font_t font, char c);
// 每个字形左上角的 x（写入 xs），返回字形个数（超过 max 截断）。居中时与 JS Math.round 取整一致；
// 右对齐时 x 是右边（同模拟页 pnum(..., 'right')）。
size_t pixel_num_layout(const char *text, pixel_font_t font, int scale, int x, pixel_align_t align,
                        int *xs, size_t max);
// 以 cy 为中线时字形顶边的 y（同 Math.round(cy - rows * scale / 2)）。
int pixel_num_top(pixel_font_t font, int scale, int cy);
