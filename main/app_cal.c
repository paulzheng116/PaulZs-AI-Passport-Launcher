// main/app_cal.c —— 日历：上方「下一个」日程卡片（还有多久、标题 · 地点），下方今天的日程列表
// （结束的变灰，「现在」红线），确定 打开 / 关闭详情。布局照模拟页 V0.5；数据来自 Mac 小服务（EventKit）。
// 详情打开时长按 ▲ 先关详情（app_page_t.back）。没联网或 Mac 没给权限时由 app_net 的关卡页接管。
#include "app_net.h"
#include "app_assets.h"
#include "info_logic.h"
#include "launcher_assets.h"
#include "sfx.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define TICK_MS    200
#define STALE_MS   (60 * 1000)   // 进页面时数据超过 1 分钟就自动刷新
#define AUTO_MS    (3 * 60 * 1000)   // 页面一直开着时多久自动更新一次
#define LIST_TOP   128
#define LIST_H     152
#define ROW_H      38
#define SLOTS      (LIST_H / ROW_H + 2)
#define TITLE_W    120
#define SCROLL_MS  180

typedef struct {
    app_num_t time;
    lv_obj_t *accent;
    lv_obj_t *title;
    lv_obj_t *dur;
    int item;
} slot_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_content;
static net_gate_t s_gate;
static lv_timer_t *s_timer;

static lv_obj_t *s_card_label;
static lv_obj_t *s_card_until;
static lv_obj_t *s_card_sub;
static lv_obj_t *s_card_none;
static lv_obj_t *s_clip;
static lv_obj_t *s_sel_box;
static slot_t s_slot[SLOTS];
static lv_obj_t *s_now_line;
static lv_obj_t *s_now_dot;
static lv_obj_t *s_hint;

static lv_obj_t *s_detail;
static lv_obj_t *s_detail_title;
static lv_obj_t *s_detail_time;
static lv_obj_t *s_detail_loc;
static lv_obj_t *s_detail_alarm;

static cal_data_t s_data;
static int64_t s_data_ms = -1;
static int s_sel;
static int s_scroll;
static bool s_detail_on;
static lv_anim_t s_anim;
static bridge_state_t s_last_state = BRIDGE_IDLE;

// 现在的 Unix 秒：对过时用系统时间，否则用小服务回包时的时间往后推。
static int64_t now_s(void) {
    if (net_status().time_valid) return (int64_t)time(NULL);
    return s_data.server_now + (app_now_ms() - s_data_ms) / 1000;
}

static void hhmm(int64_t t, char *buf, size_t len) {
    const time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    snprintf(buf, len, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

static lv_obj_t *cal_screen_create(void) {
    s_data_ms = -1;   // 新屏上还什么都没画
    s_detail_on = false;
    s_scr = app_screen_create();
    s_content = app_box(s_scr, 0, 0, 240, 320, 0x000000);

    app_rbox(s_content, 10, 32, 220, 84, 16, APP_COL_CAL);
    s_card_label = app_text(s_content, &app_f11, APP_COL_CAL_CARD_LABEL, 22, 50, APP_TEXT_LEFT, 0);
    lv_label_set_text_static(s_card_label, "下一个");
    s_card_until = app_text(s_content, &app_f22, APP_COL_WHITE, 22, 74, APP_TEXT_LEFT, 0);
    s_card_sub = app_text(s_content, &app_f12, APP_COL_CAL_CARD_SUB, 22, 100, APP_TEXT_LEFT, 0);
    s_card_none = app_text(s_content, &app_f18, APP_COL_WHITE, 22, 74, APP_TEXT_LEFT, 0);
    lv_label_set_text_static(s_card_none, "今天没有日程了");

    s_clip = app_box(s_content, 0, LIST_TOP, 240, LIST_H, 0x000000);
    s_sel_box = app_rbox(s_clip, 8, 0, 224, 34, 10, APP_COL_S2);
    for (int i = 0; i < SLOTS; i++) {
        slot_t *sl = &s_slot[i];
        app_num_create(&sl->time, s_clip, app_glyph_pill, PIXEL_F3, 2, 5, APP_COL_FG);
        sl->accent = app_box(s_clip, 58, 0, 3, 20, APP_COL_CAL);
        sl->title = app_text(s_clip, &app_f13, APP_COL_FG, 70, 0, APP_TEXT_LEFT, 0);
        sl->dur = app_text(s_clip, &app_f10, APP_COL_DIM, 224, 0, APP_TEXT_RIGHT, 60);
        sl->item = -1;
    }
    s_now_line = app_box(s_clip, 56, 0, 168, 2, APP_COL_NOW_LINE);
    s_now_dot = app_box(s_clip, 52, 0, 6, 6, APP_COL_NOW_LINE);
    s_hint = app_text(s_content, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236);

    // 详情：盖住状态栏以下的半透明层 + 卡片
    s_detail = app_box(s_scr, 0, 24, 240, 296, 0x08090b);
    lv_obj_set_style_bg_opa(s_detail, (lv_opa_t)(255 * 72 / 100), 0);
    // 详情层从 y 24 开始：下面都按模拟页的屏幕坐标减 24 摆放
    lv_obj_t *card = app_rbox(s_detail, 14, 96 - 24, 212, 150, 18, APP_COL_S1);
    lv_obj_set_style_border_color(card, lv_color_hex(APP_COL_CAL), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    s_detail_title = app_text(s_detail, &app_f17, APP_COL_FG, 30, 124 - 24, APP_TEXT_LEFT, 0);
    s_detail_time = app_text(s_detail, &app_f14, APP_COL_CAL_TEXT, 30, 154 - 24, APP_TEXT_LEFT, 0);
    s_detail_loc = app_text(s_detail, &app_f13, APP_COL_MUT, 30, 180 - 24, APP_TEXT_LEFT, 0);
    s_detail_alarm = app_text(s_detail, &app_f12, APP_COL_MUT, 30, 204 - 24, APP_TEXT_LEFT, 0);
    lv_label_set_text_static(app_text(s_detail, &app_f10, APP_COL_DIM, 120, 232 - 24, APP_TEXT_CENTER, 180),
                             "确定 关闭");
    app_show(s_detail, false);

    net_gate_create(&s_gate, s_scr, LAUNCHER_APP_CAL, NET_RES_CAL);
    return s_scr;
}

static void layout(void) {
    const int64_t now = now_s();
    const int first = s_scroll / ROW_H;
    const int line = cal_now_line(&s_data, now);
    bool line_shown = false;
    for (int k = 0; k < SLOTS; k++) {
        slot_t *sl = &s_slot[k];
        const int i = first + k;
        const int y = i * ROW_H - s_scroll;
        if (i >= s_data.count || y >= LIST_H) {
            app_num_hide(&sl->time);
            app_show(sl->accent, false);
            app_show(sl->title, false);
            app_show(sl->dur, false);
            sl->item = -1;
            continue;
        }
        const cal_event_t *e = &s_data.ev[i];
        const bool past = cal_past(e, now);
        char buf[CAL_TITLE_MAX + 4];
        if (sl->item != i) {
            app_text_fit(&app_f13, e->title, TITLE_W, buf, sizeof buf);
            app_text_set(sl->title, buf);
            snprintf(buf, sizeof buf, "%d 分钟", (int)e->dur_min);
            app_text_set(sl->dur, buf);
            sl->item = i;
        }
        hhmm(e->start, buf, sizeof buf);
        app_num_set(&sl->time, buf, 16, PIXEL_ALIGN_LEFT, y + 17);
        app_num_color(&sl->time, past ? APP_COL_DIM : APP_COL_FG);
        lv_obj_set_y(sl->accent, y + 7);
        lv_obj_set_style_bg_color(sl->accent, lv_color_hex(past ? APP_COL_S3 : APP_COL_CAL), 0);
        lv_obj_set_y(sl->title, y + 17 - app_f13.mid);
        lv_obj_set_style_text_color(sl->title, lv_color_hex(past ? APP_COL_DIM : APP_COL_FG), 0);
        lv_obj_set_y(sl->dur, y + 17 - app_f10.mid);
        app_show(sl->accent, true);
        app_show(sl->title, true);
        app_show(sl->dur, true);
        if (i == line) {
            const int ly = y + ROW_H - 2;
            lv_obj_set_y(s_now_line, ly - 1);
            lv_obj_set_y(s_now_dot, ly - 3);
            line_shown = true;
        }
    }
    app_show(s_now_line, line_shown);
    app_show(s_now_dot, line_shown);
    app_show(s_sel_box, s_data.count > 0);
    lv_obj_set_y(s_sel_box, s_sel * ROW_H - s_scroll);
}

static void scroll_cb(void *var, int32_t v) {
    (void)var;
    s_scroll = (int)v;
    layout();
}

static void scroll_to_sel(bool animate) {
    const int target = cal_scroll(s_sel, s_data.count);
    lv_anim_delete(&s_anim, scroll_cb);
    if (!animate || target == s_scroll) {
        s_scroll = target;
        layout();
        return;
    }
    lv_anim_init(&s_anim);
    lv_anim_set_var(&s_anim, &s_anim);
    lv_anim_set_exec_cb(&s_anim, scroll_cb);
    lv_anim_set_values(&s_anim, s_scroll, target);
    lv_anim_set_duration(&s_anim, SCROLL_MS);
    lv_anim_set_path_cb(&s_anim, lv_anim_path_ease_out);
    lv_anim_start(&s_anim);
    layout();
}

static void draw_card(void) {
    const int64_t now = now_s();
    const int nx = cal_next(&s_data, now);
    app_show(s_card_label, nx >= 0);
    app_show(s_card_until, nx >= 0);
    app_show(s_card_sub, nx >= 0);
    app_show(s_card_none, nx < 0);
    if (nx < 0) return;
    const cal_event_t *e = &s_data.ev[nx];
    char buf[CAL_TITLE_MAX + CAL_LOC_MAX + 8], fit[sizeof buf];
    cal_until(e->start, now, buf, sizeof buf);
    app_text_set(s_card_until, buf);
    if (e->loc[0]) snprintf(buf, sizeof buf, "%s · %s", e->title, e->loc);
    else snprintf(buf, sizeof buf, "%s", e->title);
    app_text_fit(&app_f12, buf, 196, fit, sizeof fit);
    app_text_set(s_card_sub, fit);
}

static void draw_detail(void) {
    app_show(s_detail, s_detail_on && s_data.count > 0);
    if (!s_detail_on || s_data.count == 0) return;
    const cal_event_t *e = &s_data.ev[s_sel];
    char buf[CAL_TITLE_MAX + 4], a[8], b[8];
    app_text_fit(&app_f17, e->title, 184, buf, sizeof buf);
    app_text_set(s_detail_title, buf);
    hhmm(e->start, a, sizeof a);
    hhmm(e->start + (int64_t)e->dur_min * 60, b, sizeof b);
    snprintf(buf, sizeof buf, "%s – %s", a, b);
    app_text_set(s_detail_time, buf);
    app_text_fit(&app_f13, e->loc, 184, buf, sizeof buf);
    app_text_set(s_detail_loc, buf);
    cal_alarm_text(e->alarm_min, buf, sizeof buf);
    app_text_set(s_detail_alarm, buf);
}

static void draw_hint(bridge_state_t st) {
    if (net_offline_hint_show(s_hint, s_data_ms)) return;
    if (st == BRIDGE_BUSY) app_text_set(s_hint, "同步中…");
    else if (s_data.count == 0) app_text_set(s_hint, "确定 刷新");
    else app_text_set(s_hint, "▲▼ 选择 · 确定 详情");
}

// 从 net 拷一份新数据到 s_data。
static void take(bool reselect) {
    bool has;
    int64_t fetched = 0;
    net_get(NET_RES_CAL, &s_data, sizeof s_data, &has, &fetched);
    s_data_ms = fetched;
    if (reselect || s_sel >= s_data.count) s_sel = cal_first_sel(&s_data, now_s());
    for (int k = 0; k < SLOTS; k++) s_slot[k].item = -1;
    if (s_data.count == 0) s_detail_on = false;
    scroll_to_sel(false);
}

static void tick(lv_timer_t *t) {
    (void)t;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_peek(NET_RES_CAL, &has, &fetched);

    if (!has && st == BRIDGE_IDLE && net_status().wifi == NET_WIFI_CONNECTED) net_fetch(NET_RES_CAL);
    s_last_state = st;
    net_auto_refresh(NET_RES_CAL, st, has, fetched, AUTO_MS);

    if (!net_gate_update(&s_gate, st, has)) {
        app_show(s_detail, false);
        return;
    }
    static int64_t drawn_minute = -1;
    const int64_t minute = now_s() / 60;
    if (has && fetched != s_data_ms) take(s_data_ms < 0);
    else if (minute != drawn_minute) layout();   // 每分钟：灰掉结束的日程、移动红线
    drawn_minute = minute;
    draw_card();
    draw_detail();
    draw_hint(st);
}

static void cal_enter(void) {
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_peek(NET_RES_CAL, &has, &fetched);
    s_last_state = st;
    s_detail_on = false;
    if (has) take(true);   // 同模拟页 enter()：选中下一个
    if (net_status().wifi == NET_WIFI_CONNECTED && st != BRIDGE_BUSY &&
        (!has || app_now_ms() - fetched > STALE_MS)) {
        net_fetch(NET_RES_CAL);
    }
    if (!s_timer) s_timer = lv_timer_create(tick, TICK_MS, NULL);
    tick(NULL);
}

static void cal_input(launcher_input_t in) {
    if (s_gate.kind != NET_GATE_HIDDEN) {
        if (net_gate_input(&s_gate, in) == NET_GATE_ACT_REFRESH) net_fetch(NET_RES_CAL);
        return;
    }
    if (s_data.count == 0) {
        if (in == LAUNCHER_IN_OK && s_last_state != BRIDGE_BUSY) {
            net_user_refresh(NET_RES_CAL);
            sfx_play(SFX_OK);
        }
        return;
    }
    if (in == LAUNCHER_IN_OK) {
        s_detail_on = !s_detail_on;
        sfx_play(SFX_OK);
        draw_detail();
        return;
    }
    if (s_detail_on) return;
    if (in == LAUNCHER_IN_UP && s_sel > 0) {
        s_sel--;
        sfx_play(SFX_MOVE);
        scroll_to_sel(true);
    } else if (in == LAUNCHER_IN_DOWN && s_sel < s_data.count - 1) {
        s_sel++;
        sfx_play(SFX_MOVE);
        scroll_to_sel(true);
    }
}

// 长按 ▲：详情开着就先关详情。
static bool cal_back(void) {
    if (!s_detail_on) return false;
    s_detail_on = false;
    draw_detail();
    return true;
}

static void cal_leave(void) {
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    lv_anim_delete(&s_anim, scroll_cb);
    s_detail_on = false;
    app_show(s_detail, false);
    net_gate_leave(&s_gate);
}

const app_page_t app_cal_page = {
    .create = cal_screen_create,
    .enter = cal_enter,
    .input = cal_input,
    .leave = cal_leave,
    .instant_ok = false,
    .lazy = true,
    .back = cal_back,
};
