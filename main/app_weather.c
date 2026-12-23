// main/app_weather.c —— 天气：现在（大图标、温度、天气、最高最低、体感湿度、逐小时）和未来三天。
// 布局照模拟页 V0.5；数据来自 Mac 小服务（Open-Meteo）。▲▼ 切换现在 / 未来三天，确定 刷新。
// 没联网或小服务没设城市时由 app_net 的关卡页接管。
#include "app_net.h"
#include "app_assets.h"
#include "info_logic.h"
#include "launcher_assets.h"
#include "sfx.h"

#include <stdio.h>
#include <string.h>

#define TICK_MS   200
#define STALE_MS  (10 * 60 * 1000)   // 进页面时数据超过 10 分钟就自动刷新（小服务也缓存 10 分钟）

static lv_obj_t *s_scr;
static lv_obj_t *s_content;
static net_gate_t s_gate;
static lv_timer_t *s_timer;

static lv_obj_t *s_city;
static lv_obj_t *s_view_label;
static lv_obj_t *s_hint;

// 现在
static lv_obj_t *s_now;
static lv_obj_t *s_icon;
static app_num_t s_temp;
static lv_obj_t *s_cond;
static lv_obj_t *s_hilo;
static lv_obj_t *s_feel;
static lv_obj_t *s_hour_label[WX_HOURS];
static lv_obj_t *s_hour_icon[WX_HOURS];
static app_num_t s_hour_temp[WX_HOURS];

// 未来三天
static lv_obj_t *s_days;
static lv_obj_t *s_day_cond[WX_DAYS];
static lv_obj_t *s_day_icon[WX_DAYS];
static app_num_t s_day_lo[WX_DAYS];
static app_num_t s_day_hi[WX_DAYS];
static lv_obj_t *s_day_bar[WX_DAYS];

static const char *const DAY_LABEL[WX_DAYS] = { "今天", "明天", "后天" };

static int s_view;
static bool s_auto;   // 正在进行的这次是定时自动刷新，不弹提示
static bridge_state_t s_last_state = BRIDGE_IDLE;
static int64_t s_drawn_ms = -1;

static uint32_t icon_color(wx_kind_t k) {
    return k == WX_SUN ? APP_COL_YELLOW : APP_COL_WEATHER;
}

// 同模拟页 pixC()：以 (cx, cy) 为中心，坐标按 Math.round 取整。
static void icon_place(lv_obj_t *img, const lv_image_dsc_t *src, int cx, int cy) {
    if (lv_image_get_src(img) != src) lv_image_set_src(img, src);
    const int w = (int)src->header.w, h = (int)src->header.h;
    lv_obj_set_pos(img, (2 * cx - w + 1) / 2, (2 * cy - h + 1) / 2);
}

static lv_obj_t *weather_screen_create(void) {
    s_drawn_ms = -1;   // 新屏上还什么都没画
    s_scr = app_screen_create();
    s_content = app_box(s_scr, 0, 0, 240, 320, 0x000000);

    s_now = app_box(s_content, 0, 0, 240, 300, 0x000000);
    s_icon = app_image_a8(s_now, NULL, 0, 0, APP_COL_WEATHER);
    app_num_create(&s_temp, s_now, app_glyph_huge, PIXEL_F5, 6, 4, APP_COL_FG);
    s_cond = app_text(s_now, &app_f14, APP_COL_FG, 172, 126, APP_TEXT_CENTER, 120);
    s_hilo = app_text(s_now, &app_f11, APP_COL_MUT, 14, 158, APP_TEXT_LEFT, 0);
    s_feel = app_text(s_now, &app_f11, APP_COL_MUT, 226, 158, APP_TEXT_RIGHT, 120);
    app_rbox(s_now, 10, 176, 220, 100, 14, APP_COL_S1);
    for (int i = 0; i < WX_HOURS; i++) {
        const int x = 30 + i * 36;
        s_hour_label[i] = app_text(s_now, &app_f10, i ? APP_COL_MUT : APP_COL_WEATHER, x, 194, APP_TEXT_CENTER, 36);
        s_hour_icon[i] = app_image_a8(s_now, NULL, 0, 0, APP_COL_WEATHER);
        app_num_create(&s_hour_temp[i], s_now, app_glyph_pill, PIXEL_F3, 2, 4, APP_COL_FG);
    }

    s_days = app_box(s_content, 0, 0, 240, 300, 0x000000);
    for (int i = 0; i < WX_DAYS; i++) {
        const int y = 62 + i * 74;
        app_rbox(s_days, 10, y, 220, 66, 14, APP_COL_S1);
        lv_label_set_text_static(app_text(s_days, &app_f14, APP_COL_FG, 24, y + 22, APP_TEXT_LEFT, 0), DAY_LABEL[i]);
        s_day_cond[i] = app_text(s_days, &app_f11, APP_COL_MUT, 24, y + 44, APP_TEXT_LEFT, 56);
        s_day_icon[i] = app_image_a8(s_days, NULL, 0, 0, APP_COL_WEATHER);
        app_num_create(&s_day_lo[i], s_days, app_glyph_pill, PIXEL_F3, 2, 4, APP_COL_MUT);
        app_num_create(&s_day_hi[i], s_days, app_glyph_pill, PIXEL_F3, 2, 4, APP_COL_FG);
        app_rbox(s_days, 150, y + 30, 46, 6, 3, APP_COL_S2);
        s_day_bar[i] = app_rbox(s_days, 150, y + 30, 46, 6, 3, APP_COL_WEATHER);
    }

    // 放在 s_now / s_days 之后：那两块是不透明黑底，先建会被盖住。
    s_city = app_text(s_content, &app_f12, APP_COL_MUT, 14, 42, APP_TEXT_LEFT, 150);
    s_view_label = app_text(s_content, &app_f12, APP_COL_WEATHER, 226, 42, APP_TEXT_RIGHT, 70);
    s_hint = app_text(s_content, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236);
    net_gate_create(&s_gate, s_scr, LAUNCHER_APP_WEATHER, NET_RES_WEATHER);
    return s_scr;
}

static void draw_data(const weather_data_t *d) {
    char buf[48], a[8], b[8];
    app_text_fit(&app_f12, d->city, 150, buf, sizeof buf);
    app_text_set(s_city, buf);

    const wx_kind_t kind = wx_kind(d->code);
    icon_place(s_icon, app_wx_6[kind], 64, 98);
    app_a8_color(s_icon, icon_color(kind));
    wx_temp_text(d->now, a, sizeof a);
    app_num_set(&s_temp, a, 172, PIXEL_ALIGN_CENTER, 90);
    app_text_set(s_cond, wx_cond(d->code));
    snprintf(buf, sizeof buf, "最高 %d°  最低 %d°", d->hi, d->lo);
    app_text_set(s_hilo, buf);
    snprintf(buf, sizeof buf, "体感 %d° · 湿度 %d%%", d->feel, d->hum);
    app_text_set(s_feel, buf);
    for (int i = 0; i < WX_HOURS; i++) {
        const int x = 30 + i * 36;
        wx_hour_label(i, d->hour0, buf, sizeof buf);
        app_text_set(s_hour_label[i], buf);
        const wx_kind_t k = wx_kind(d->hour_code[i]);
        icon_place(s_hour_icon[i], app_wx_2[k], x, 226);
        app_a8_color(s_hour_icon[i], icon_color(k));
        wx_temp_text(d->hour_temp[i], a, sizeof a);
        app_num_set(&s_hour_temp[i], a, x, PIXEL_ALIGN_CENTER, 260);
    }

    int min_all = d->day_lo[0], max_all = d->day_hi[0];
    for (int i = 1; i < WX_DAYS; i++) {
        if (d->day_lo[i] < min_all) min_all = d->day_lo[i];
        if (d->day_hi[i] > max_all) max_all = d->day_hi[i];
    }
    for (int i = 0; i < WX_DAYS; i++) {
        const int y = 62 + i * 74;
        const wx_kind_t k = wx_kind(d->day_code[i]);
        app_text_set(s_day_cond[i], wx_cond(d->day_code[i]));
        icon_place(s_day_icon[i], app_wx_3[k], 96, y + 33);
        app_a8_color(s_day_icon[i], icon_color(k));
        wx_temp_text(d->day_lo[i], a, sizeof a);
        wx_temp_text(d->day_hi[i], b, sizeof b);
        app_num_set(&s_day_lo[i], a, 124, PIXEL_ALIGN_LEFT, y + 33);
        app_num_set(&s_day_hi[i], b, 220, PIXEL_ALIGN_RIGHT, y + 33);
        int bx, bw;
        wx_day_bar(d->day_lo[i], d->day_hi[i], min_all, max_all, &bx, &bw);
        lv_obj_set_x(s_day_bar[i], bx);
        lv_obj_set_width(s_day_bar[i], bw);
    }
}

static void draw_view(bridge_state_t st) {
    app_show(s_now, s_view == 0);
    app_show(s_days, s_view == 1);
    app_text_set(s_view_label, s_view ? "未来三天" : "现在");
    if (net_offline_hint_show(s_hint, s_drawn_ms)) return;
    if (st == BRIDGE_BUSY) app_text_set(s_hint, "刷新中…");
    else if (st == BRIDGE_NOT_FOUND) app_text_set(s_hint, "没找到 Mac 小服务 · 确定重试");
    else if (st == BRIDGE_FAILED || st == BRIDGE_SETUP) app_text_set(s_hint, "刷新失败 · 确定重试");
    else app_text_set(s_hint, s_view ? "▲▼ 现在 · 确定刷新" : "▲▼ 未来三天 · 确定刷新");
}

static void tick(lv_timer_t *t) {
    (void)t;
    weather_data_t data;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_get(NET_RES_WEATHER, &data, sizeof data, &has, &fetched);

    if (!has && st == BRIDGE_IDLE && net_status().wifi == NET_WIFI_CONNECTED) net_fetch(NET_RES_WEATHER);
    if (s_last_state == BRIDGE_BUSY && st != BRIDGE_BUSY) {
        if (st == BRIDGE_OK && !s_auto) app_toast("天气已更新", APP_COL_FG);
        s_auto = false;
    }
    s_last_state = st;
    if (net_auto_refresh(NET_RES_WEATHER, st, has, fetched, STALE_MS)) s_auto = true;

    if (!net_gate_update(&s_gate, st, has)) return;
    if (has && fetched != s_drawn_ms) {
        draw_data(&data);
        s_drawn_ms = fetched;
    }
    draw_view(st);
}

static void weather_enter(void) {
    weather_data_t data;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_get(NET_RES_WEATHER, &data, sizeof data, &has, &fetched);
    s_last_state = st;
    if (net_status().wifi == NET_WIFI_CONNECTED && st != BRIDGE_BUSY &&
        (!has || app_now_ms() - fetched > STALE_MS)) {
        net_fetch(NET_RES_WEATHER);
    }
    if (!s_timer) s_timer = lv_timer_create(tick, TICK_MS, NULL);
    tick(NULL);
}

static void weather_input(launcher_input_t in) {
    if (s_gate.kind != NET_GATE_HIDDEN) {
        if (net_gate_input(&s_gate, in) == NET_GATE_ACT_REFRESH) net_fetch(NET_RES_WEATHER);
        return;
    }
    if (in == LAUNCHER_IN_UP || in == LAUNCHER_IN_DOWN) {
        s_view ^= 1;
        sfx_play(SFX_MOVE);
    } else if (in == LAUNCHER_IN_OK) {
        weather_data_t data;
        bool has;
        if (net_get(NET_RES_WEATHER, &data, sizeof data, &has, NULL) == BRIDGE_BUSY) return;
        net_user_refresh(NET_RES_WEATHER);
        sfx_play(SFX_OK);
    }
    tick(NULL);
}

static void weather_leave(void) {
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    net_gate_leave(&s_gate);
}

const app_page_t app_weather_page = {
    .create = weather_screen_create,
    .enter = weather_enter,
    .input = weather_input,
    .leave = weather_leave,
    .instant_ok = false,
    .lazy = true,
};
