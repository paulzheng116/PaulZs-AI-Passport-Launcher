// main/app_fonts.h —— 由 tools/gen_fonts.py 生成，不要手改。
#pragma once

#include "lvgl.h"

// mid：标签顶边到模拟页文字中线（canvas textBaseline = 'middle'）的距离。
typedef struct {
    const lv_font_t *lv;
    int8_t mid;
} app_font_t;

extern const app_font_t app_f9;
extern const app_font_t app_f10;
extern const app_font_t app_f11;
extern const app_font_t app_f12;
extern const app_font_t app_f13;
extern const app_font_t app_f14;
extern const app_font_t app_f16;
extern const app_font_t app_f17;
extern const app_font_t app_f18;
extern const app_font_t app_f22;
