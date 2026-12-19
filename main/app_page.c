// main/app_page.c —— 见 app_page.h。
#include "app_page.h"

#include "info_logic.h"

#include "esp_timer.h"

#include <string.h>

#define TOAST_MS 1600
#define COL_S3   0x30323a

int64_t app_now_ms(void) {
    return esp_timer_get_time() / 1000;
}

lv_obj_t *app_screen_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

lv_obj_t *app_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t *app_image(lv_obj_t *parent, const lv_image_dsc_t *src, int x, int y) {
    lv_obj_t *img = lv_image_create(parent);
    if (src) lv_image_set_src(img, src);
    lv_obj_set_pos(img, x, y);
    return img;
}

lv_obj_t *app_image_a8(lv_obj_t *parent, const lv_image_dsc_t *src, int x, int y, uint32_t color) {
    lv_obj_t *img = app_image(parent, src, x, y);
    lv_obj_set_style_image_recolor(img, lv_color_hex(color), 0);
    return img;
}

void app_image_center(lv_obj_t *img, const lv_image_dsc_t *src, int cy) {
    lv_image_set_src(img, src);
    lv_obj_set_pos(img, 120 - (int)src->header.w / 2, cy - (int)src->header.h / 2);
}

void app_show(lv_obj_t *obj, bool show) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) != show) return;  // 状态没变：不重复触发重画
    if (show) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

void app_num_create(app_num_t *num, lv_obj_t *parent, const lv_image_dsc_t *const *set, pixel_font_t font,
                    int scale, size_t cap, uint32_t a8_color) {
    if (cap > APP_NUM_MAX) cap = APP_NUM_MAX;
    num->cap = cap;
    num->set = set;
    num->font = font;
    num->scale = scale;
    for (size_t i = 0; i < cap; i++) {
        num->img[i] = app_image_a8(parent, NULL, 0, 0, a8_color);
        lv_obj_add_flag(num->img[i], LV_OBJ_FLAG_HIDDEN);
    }
}

void app_num_set(app_num_t *num, const char *text, int x, pixel_align_t align, int cy) {
    int xs[APP_NUM_MAX];
    const size_t n = pixel_num_layout(text, num->font, num->scale, x, align, xs, num->cap);
    const int top = pixel_num_top(num->font, num->scale, cy);
    for (size_t i = 0; i < num->cap; i++) {
        const int g = i < n ? pixel_num_glyph(text[i]) : -1;
        if (g < 0 || !num->set[g]) {
            app_show(num->img[i], false);
            continue;
        }
        if (lv_image_get_src(num->img[i]) != num->set[g]) lv_image_set_src(num->img[i], num->set[g]);
        lv_obj_set_pos(num->img[i], xs[i], top);
        app_show(num->img[i], true);
    }
}

void app_num_hide(app_num_t *num) {
    for (size_t i = 0; i < num->cap; i++) app_show(num->img[i], false);
}

void app_num_color(app_num_t *num, uint32_t color) {
    for (size_t i = 0; i < num->cap; i++) app_a8_color(num->img[i], color);
}

lv_obj_t *app_rbox(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color) {
    lv_obj_t *o = app_box(parent, x, y, w, h, color);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

lv_obj_t *app_text(lv_obj_t *parent, const app_font_t *font, uint32_t color, int x, int y,
                   app_text_align_t align, int width) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font->lv, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text_static(l, "");
    if (align == APP_TEXT_LEFT && width <= 0) {
        lv_obj_set_pos(l, x, y - font->mid);
        return l;
    }
    lv_obj_set_width(l, width);
    lv_obj_set_style_text_align(l, align == APP_TEXT_CENTER ? LV_TEXT_ALIGN_CENTER
                                   : align == APP_TEXT_RIGHT ? LV_TEXT_ALIGN_RIGHT
                                                             : LV_TEXT_ALIGN_LEFT, 0);
    const int left = align == APP_TEXT_CENTER ? x - width / 2 : align == APP_TEXT_RIGHT ? x - width : x;
    lv_obj_set_pos(l, left, y - font->mid);
    return l;
}

void app_text_set(lv_obj_t *label, const char *text) {
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

int app_text_width(const app_font_t *font, const char *text) {
    lv_point_t size;
    lv_text_get_size(&size, text, font->lv, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return (int)size.x;
}

void app_text_fit(const app_font_t *font, const char *text, int max_w, char *out, size_t size) {
    static const char ELLIPSIS[] = "…";
    if (!size) return;
    size_t n = info_copy_utf8(out, size, text);
    if (app_text_width(font, out) <= max_w) return;
    while (n > 0) {
        do {   // 去掉最后一个字
            n--;
        } while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80);
        if (n + sizeof ELLIPSIS > size) continue;
        memcpy(out + n, ELLIPSIS, sizeof ELLIPSIS);
        if (app_text_width(font, out) <= max_w) return;
    }
    info_copy_utf8(out, size, ELLIPSIS);
}

void app_a8_color(lv_obj_t *img, uint32_t color) {
    const lv_color_t c = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_image_recolor(img, 0), c)) lv_obj_set_style_image_recolor(img, c, 0);
}

static lv_obj_t *s_toast;
static lv_obj_t *s_toast_pill;
static lv_obj_t *s_toast_text;
static lv_timer_t *s_toast_timer;

static void toast_hide(lv_timer_t *t) {
    app_show(s_toast, false);
    lv_timer_pause(t);   // 只暂停不删除，下次 app_toast 再用
}

void app_toast(const char *text, uint32_t color) {
    if (!s_toast) {   // 第一次用时才建：顶层里最后创建，盖在状态栏和番茄钟胶囊上面
        s_toast = app_box(lv_layer_top(), 0, 0, 240, 24, 0x000000);
        s_toast_pill = app_rbox(s_toast, 0, 2, 40, 21, 10, COL_S3);
        s_toast_text = app_text(s_toast, &app_f12, color, 120, 12, APP_TEXT_CENTER, 228);
        s_toast_timer = lv_timer_create(toast_hide, TOAST_MS, NULL);
        lv_timer_pause(s_toast_timer);
    }
    int w = app_text_width(&app_f12, text) + 28;
    if (w > 228) w = 228;
    lv_obj_set_x(s_toast_pill, (240 - w) / 2);
    lv_obj_set_width(s_toast_pill, w);
    lv_obj_set_style_text_color(s_toast_text, lv_color_hex(color), 0);
    app_text_set(s_toast_text, text);
    app_show(s_toast, true);
    lv_obj_move_foreground(s_toast);
    lv_timer_reset(s_toast_timer);
    lv_timer_resume(s_toast_timer);
}
