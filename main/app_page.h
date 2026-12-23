// main/app_page.h —— 应用页接口与公共界面小工具。
//
// 每个应用页提供一个 app_page_t；Launcher 进入 / 离开应用页时调用 enter / leave，
// 应用页内的按键（除长按返回）交给 input。全部回调都在 LVGL 任务里或持有
// bsp_lvgl_lock() 时调用，可直接操作 LVGL；不能做阻塞操作（存储交给 main 的输入任务）。
#pragma once

#include "app_fonts.h"
#include "launcher_nav.h"
#include "lvgl.h"
#include "pixel_num.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    lv_obj_t *(*create)(void);           // 创建应用屏，返回屏幕对象（常驻页开机调一次；lazy 页每次进入都调）
    void (*enter)(void);                 // 换屏动画开始前
    void (*input)(launcher_input_t in);  // 应用页内的按键
    void (*leave)(void);                 // 离开应用页（返回列表）
    bool instant_ok;                     // 确定按下即响应（否则松手才算单击）
    bool (*back)(void);                  // 可选：长按 ▲ 时先回应用内的上一层，处理了返回 true
    // 进页面才建屏、离开后（换屏动画结束）删屏，省常驻内存。lazy 页不能在顶层放自己的东西，
    // create 要把「屏上画过什么」的记录清掉，leave 之后不能再碰屏上的对象。
    bool lazy;
} app_page_t;

extern const app_page_t app_fish_page;
extern const app_page_t app_pomo_page;
extern const app_page_t app_eat_page;
extern const app_page_t app_token_page;
extern const app_page_t app_weather_page;
extern const app_page_t app_remind_page;
extern const app_page_t app_cal_page;
extern const app_page_t app_settings_page;

// 敲木鱼的累计功德：开机时从存储恢复（在 create 之前调用）；有新敲击时 take_dirty 返回 true
// 并给出要保存的值（持锁调用，写 flash 在锁外）。
void app_fish_restore(uint32_t total);
bool app_fish_take_dirty(uint32_t *total);

// 设置（亮度 / 音量，百分比）：restore 在开机时用存储里的值恢复并立即生效，没存过的传 UINT32_MAX；
// 有改动时 take_dirty 返回 true 并给出要保存的值（持锁调用，写 flash 在锁外）。
void app_settings_restore(uint32_t bright, uint32_t volume);
bool app_settings_take_dirty(uint32_t *bright, uint32_t *volume);

/* ---------- 公共小工具（app_page.c） ---------- */
int64_t app_now_ms(void);
lv_obj_t *app_screen_create(void);
lv_obj_t *app_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color);
lv_obj_t *app_image(lv_obj_t *parent, const lv_image_dsc_t *src, int x, int y);
// A8 图（只有透明度）用 color 着色。
lv_obj_t *app_image_a8(lv_obj_t *parent, const lv_image_dsc_t *src, int x, int y, uint32_t color);
// 换图并让它以 (120, cy) 为中心（生成器保证宽高为偶数，放置无舍入误差）。
void app_image_center(lv_obj_t *img, const lv_image_dsc_t *src, int cy);
void app_show(lv_obj_t *obj, bool show);
// 圆角矩形（同模拟页 rr()）。
lv_obj_t *app_rbox(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color);

// 文字标签，位置同模拟页 T(t, x, y)：y 是文字中线；居中时 x 是中点、右对齐时 x 是右边。
// width 是标签宽度（超出时换行）；左对齐时 width <= 0 表示按内容。
typedef enum { APP_TEXT_LEFT = 0, APP_TEXT_CENTER, APP_TEXT_RIGHT } app_text_align_t;
lv_obj_t *app_text(lv_obj_t *parent, const app_font_t *font, uint32_t color, int x, int y,
                   app_text_align_t align, int width);
// 只在内容变化时 set_text（避免重画）。
void app_text_set(lv_obj_t *label, const char *text);
int app_text_width(const app_font_t *font, const char *text);
// 放不下 max_w 时截短并补「…」（同模拟页 fit()），结果写进 out。
void app_text_fit(const app_font_t *font, const char *text, int max_w, char *out, size_t size);
// 改 A8 图的颜色。
void app_a8_color(lv_obj_t *img, uint32_t color);
// 顶部提示条（同模拟页 showToast：盖住状态栏 1.6 s）。
void app_toast(const char *text, uint32_t color);

// 一行像素数字（字形图片池）。set 按 pixel_num_glyph() 下标存放；A8 字形用 a8_color 着色。
#define APP_NUM_MAX 10
typedef struct {
    lv_obj_t *img[APP_NUM_MAX];
    size_t cap;
    const lv_image_dsc_t *const *set;
    pixel_font_t font;
    int scale;
} app_num_t;

void app_num_create(app_num_t *num, lv_obj_t *parent, const lv_image_dsc_t *const *set, pixel_font_t font,
                    int scale, size_t cap, uint32_t a8_color);
void app_num_set(app_num_t *num, const char *text, int x, pixel_align_t align, int cy);
void app_num_hide(app_num_t *num);
void app_num_color(app_num_t *num, uint32_t color);
