// main/launcher.c —— 见 launcher.h。像素图全部是 flash 里的 RGB565 常量图（launcher_assets.c），
// 由 tools/gen_launcher_assets.py 按模拟页 V0.4 生成；这里只负责摆放、换屏和动画。
#include "launcher.h"

#include "app_assets.h"
#include "app_page.h"
#include "bsp_battery.h"
#include "bsp_pins.h"
#include "launcher_assets.h"
#include "lvgl.h"
#include "net.h"

#include <stdio.h>

#define COL_FG          0xf4f2ee
#define COL_DIM         0x565a63
#define STATUS_H        24
#define TRANSITION_MS   220
#define SCROLL_MS       180
#define HINT_BOB_MS     1050
#define BATTERY_POLL_MS 10000
#define STATUS_POLL_MS  1000
#define CLOCK_X         12
#define CLOCK_CY        13
#define WIFI_X          184
#define WIFI_Y          8

static lv_obj_t *s_home;
static lv_obj_t *s_list;
static lv_obj_t *s_app;
static lv_obj_t *s_rows;
static lv_obj_t *s_cards[LAUNCHER_APP_COUNT];
static lv_obj_t *s_app_art;
static int s_card_selected = -1;

// 应用页（没有的进占位页）。
static const app_page_t *const s_pages[LAUNCHER_APP_COUNT] = {
    [LAUNCHER_APP_EAT] = &app_eat_page,
    [LAUNCHER_APP_FISH] = &app_fish_page,
    [LAUNCHER_APP_POMO] = &app_pomo_page,
    [LAUNCHER_APP_TOKEN] = &app_token_page,
    [LAUNCHER_APP_WEATHER] = &app_weather_page,
    [LAUNCHER_APP_REMIND] = &app_remind_page,
    [LAUNCHER_APP_CAL] = &app_cal_page,
    [LAUNCHER_APP_SETTINGS] = &app_settings_page,
};
static lv_obj_t *s_page_screens[LAUNCHER_APP_COUNT];
static const app_page_t *s_active_page;
static int s_active_app = -1;

enum { BATT_TOP, BATT_BOTTOM, BATT_LEFT, BATT_RIGHT, BATT_TIP, BATT_PARTS };
static lv_obj_t *s_batt[BATT_PARTS];
static lv_obj_t *s_batt_fill;

static lv_obj_t *screen_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static lv_obj_t *image_at(lv_obj_t *parent, const lv_image_dsc_t *src, int x, int y) {
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, src);
    lv_obj_set_pos(img, x, y);
    return img;
}

static void set_y_cb(void *obj, int32_t v) {
    lv_obj_set_y(obj, v);
}

/* ---------- 首页：头像 + 二维码 + 「▼ 应用」提示 ---------- */
static void home_create(void) {
    s_home = screen_create();
    image_at(s_home, &launcher_img_hero, 0, 0);
    lv_obj_t *hint = image_at(s_home, &launcher_img_hint, LAUNCHER_HINT_X, LAUNCHER_HINT_Y);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, hint);
    lv_anim_set_exec_cb(&a, set_y_cb);
    lv_anim_set_values(&a, LAUNCHER_HINT_Y, LAUNCHER_HINT_Y + 2);
    lv_anim_set_duration(&a, HINT_BOB_MS);
    lv_anim_set_reverse_duration(&a, HINT_BOB_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}

/* ---------- 应用列表 ---------- */
static void list_create(void) {
    s_list = screen_create();
    s_rows = lv_obj_create(s_list);
    lv_obj_remove_style_all(s_rows);
    lv_obj_remove_flag(s_rows, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_rows, BSP_LCD_W, LAUNCHER_APP_COUNT * LAUNCHER_ROW_H);
    lv_obj_set_pos(s_rows, 0, LAUNCHER_LIST_TOP);
    for (int i = 0; i < LAUNCHER_APP_COUNT; i++) {
        s_cards[i] = image_at(s_rows, launcher_card_img[i][0], LAUNCHER_CARD_X, i * LAUNCHER_ROW_H);
    }
    // 顶部状态栏区域保持纯黑：滚上去的卡片从电量图标下面消失（同模拟页）。
    box(s_list, 0, 0, BSP_LCD_W, STATUS_H, 0x000000);
}

static void list_select(int selected, bool animate) {
    if (selected != s_card_selected) {
        if (s_card_selected >= 0) lv_image_set_src(s_cards[s_card_selected], launcher_card_img[s_card_selected][0]);
        lv_image_set_src(s_cards[selected], launcher_card_img[selected][1]);
        s_card_selected = selected;
    }

    const int y = LAUNCHER_LIST_TOP - launcher_list_scroll(selected, LAUNCHER_APP_COUNT, LAUNCHER_ROW_H,
                                                           LAUNCHER_LIST_TOP, BSP_LCD_H);
    lv_anim_delete(s_rows, set_y_cb);
    if (!animate || lv_obj_get_y(s_rows) == y) {
        lv_obj_set_y(s_rows, y);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_rows);
    lv_anim_set_exec_cb(&a, set_y_cb);
    lv_anim_set_values(&a, lv_obj_get_y(s_rows), y);
    lv_anim_set_duration(&a, SCROLL_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* ---------- 应用占位页（大图标 + 名字；长按 ▲ 返回） ---------- */
static void app_create(void) {
    s_app = screen_create();
    s_app_art = image_at(s_app, launcher_app_img[0], LAUNCHER_PLACEHOLDER_X, LAUNCHER_PLACEHOLDER_Y);
}

/* ---------- 右上角电量（同模拟页的像素电池；读不到时灰色空框） ---------- */
static void battery_show(int soc) {
    const lv_color_t col = lv_color_hex(soc < 0 ? COL_DIM : COL_FG);
    for (int i = 0; i < BATT_PARTS; i++) lv_obj_set_style_bg_color(s_batt[i], col, 0);
    if (soc < 0) {
        lv_obj_add_flag(s_batt_fill, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const int w = (soc * 7 + 50) / 100 * 2;  // 0..14 px，2 px 一格
    lv_obj_set_width(s_batt_fill, w);
    if (w > 0) lv_obj_remove_flag(s_batt_fill, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_batt_fill, LV_OBJ_FLAG_HIDDEN);
}

static void battery_tick(lv_timer_t *t) {
    (void)t;
    battery_show(bsp_battery_soc());  // lv_timer 跑在 LVGL 任务里，已持有锁
}

static void battery_create(bool battery_ok) {
    lv_obj_t *top = lv_layer_top();
    s_batt[BATT_TOP] = box(top, 204, 7, 22, 2, COL_FG);
    s_batt[BATT_BOTTOM] = box(top, 204, 15, 22, 2, COL_FG);
    s_batt[BATT_LEFT] = box(top, 204, 7, 2, 10, COL_FG);
    s_batt[BATT_RIGHT] = box(top, 224, 7, 2, 10, COL_FG);
    s_batt[BATT_TIP] = box(top, 226, 10, 2, 4, COL_FG);
    s_batt_fill = box(top, 208, 11, 14, 2, COL_FG);
    if (!battery_ok) {
        battery_show(-1);
        return;
    }
    battery_show(bsp_battery_soc());
    lv_timer_create(battery_tick, BATTERY_POLL_MS, NULL);
}

/* ---------- 左上角时间、Wi-Fi 图标（同模拟页状态栏；没对时 / 没配网时不显示） ---------- */
static app_num_t s_clock;
static lv_obj_t *s_wifi;
static int s_clock_minute = -1;
static net_icon_t s_wifi_icon = NET_ICON_HIDDEN;

static void status_tick(lv_timer_t *t) {
    (void)t;
    const net_status_t st = net_status();
    const net_icon_t icon = net_status_icon(st.wifi);
    if (icon != s_wifi_icon) {
        s_wifi_icon = icon;
        if (icon != NET_ICON_HIDDEN) {
            lv_obj_set_style_image_recolor(s_wifi, lv_color_hex(icon == NET_ICON_ON ? COL_FG : COL_DIM), 0);
        }
        app_show(s_wifi, icon != NET_ICON_HIDDEN);
    }
    struct tm now;
    if (!net_local_time(&now)) {
        if (s_clock_minute >= 0) app_num_hide(&s_clock);
        s_clock_minute = -1;
        return;
    }
    const int minute = now.tm_hour * 60 + now.tm_min;
    if (minute == s_clock_minute) return;
    s_clock_minute = minute;
    char hhmm[8];
    net_format_hhmm(now.tm_hour, now.tm_min, hhmm, sizeof hhmm);
    app_num_set(&s_clock, hhmm, CLOCK_X, PIXEL_ALIGN_LEFT, CLOCK_CY);
}

static void status_create(void) {
    lv_obj_t *top = lv_layer_top();
    app_num_create(&s_clock, top, app_glyph_pill, PIXEL_F3, 2, 5, COL_FG);
    s_wifi = app_image_a8(top, &app_img_status_wifi, WIFI_X, WIFI_Y, COL_FG);
    app_show(s_wifi, false);
    status_tick(NULL);
    lv_timer_create(status_tick, STATUS_POLL_MS, NULL);
}

void launcher_ui_create(bool battery_ok) {
    home_create();
    list_create();
    app_create();
    list_select(0, false);
    battery_create(battery_ok);
    status_create();
    // 常驻应用页在电量之后创建：它们放在顶层的东西（番茄钟胶囊、提示条）要盖在电量图标上面。
    // lazy 页（联网的几页）进页面时才建，见 app_page.h。
    for (int i = 0; i < LAUNCHER_APP_COUNT; i++) {
        if (s_pages[i] && !s_pages[i]->lazy) s_page_screens[i] = s_pages[i]->create();
    }
    lv_screen_load(s_home);
}

bool launcher_ui_page_back(const launcher_nav_t *nav) {
    return nav->screen == LAUNCHER_APP && s_active_page && s_active_page->back && s_active_page->back();
}

bool launcher_ui_instant_ok(const launcher_nav_t *nav) {
    return nav->screen == LAUNCHER_APP && s_pages[nav->selected] && s_pages[nav->selected]->instant_ok;
}

void launcher_ui_apply(const launcher_nav_t *nav, launcher_step_t step) {
    if (step.effect == LAUNCHER_FX_NONE) return;
    if (step.effect == LAUNCHER_FX_APP) {
        if (s_active_page) s_active_page->input(step.input);
        return;
    }
    if (nav->screen == LAUNCHER_LIST) {
        list_select(nav->selected, step.effect == LAUNCHER_FX_SELECT);
    }
    if (step.effect != LAUNCHER_FX_GO) return;

    bool drop_from = false;   // 离开的是 lazy 页：换屏动画结束后由 LVGL 删掉旧屏
    if (step.from == LAUNCHER_APP && s_active_page) {
        s_active_page->leave();
        if (s_active_page->lazy) {
            drop_from = true;
            s_page_screens[s_active_app] = NULL;
        }
        s_active_page = NULL;
        s_active_app = -1;
    }
    lv_obj_t *to = s_home;
    lv_screen_load_anim_t anim = LV_SCREEN_LOAD_ANIM_MOVE_BOTTOM;
    switch (nav->screen) {
    case LAUNCHER_HOME:
        break;
    case LAUNCHER_LIST:
        to = s_list;
        anim = step.from == LAUNCHER_APP ? LV_SCREEN_LOAD_ANIM_MOVE_RIGHT : LV_SCREEN_LOAD_ANIM_MOVE_TOP;
        break;
    case LAUNCHER_APP:
        s_active_page = s_pages[nav->selected];
        if (s_active_page) {
            s_active_app = nav->selected;
            if (!s_page_screens[nav->selected]) s_page_screens[nav->selected] = s_active_page->create();
            s_active_page->enter();
            to = s_page_screens[nav->selected];
        } else {
            lv_image_set_src(s_app_art, launcher_app_img[nav->selected]);
            to = s_app;
        }
        anim = LV_SCREEN_LOAD_ANIM_MOVE_LEFT;
        break;
    }
    lv_screen_load_anim(to, anim, TRANSITION_MS, 0, drop_from);
}
