// main/app_token.c —— Token 用量：今天 / 本周 / 本月的 token 数、Claude Code 与 Codex 的占比、
// 近 7 天柱状图、Claude Code 5 小时窗口。布局照模拟页 V0.4；数据来自 Mac 小服务。
// ▲▼ 切换今天 / 本周 / 本月，确定 刷新。没联网时由 app_net 的关卡页接管。
#include "app_net.h"
#include "app_assets.h"
#include "launcher_assets.h"
#include "sfx.h"
#include "token_logic.h"

#include <stdio.h>
#include <string.h>

#define TICK_MS        200
#define STALE_MS       (60 * 1000)   // 进页面时数据超过 1 分钟就自动刷新
#define CHIP_Y         42
#define NUM_CY         84
#define BAR_X          12
#define BAR_W          216
#define DAY_BOTTOM     248
#define DAY_FULL_H     52
#define WINDOW_BAR_Y   293

static const char *const VIEW_LABEL[TOKEN_VIEWS] = { "今天", "本周", "本月" };

static lv_obj_t *s_scr;
static lv_obj_t *s_content;
static net_gate_t s_gate;
static lv_timer_t *s_timer;

static lv_obj_t *s_chip[TOKEN_VIEWS];
static lv_obj_t *s_chip_text[TOKEN_VIEWS];
static app_num_t s_total;
static lv_obj_t *s_cost;
static lv_obj_t *s_split_claude;
static lv_obj_t *s_split_codex;
static lv_obj_t *s_label_claude;
static lv_obj_t *s_label_codex;
static lv_obj_t *s_day_bar[TOKEN_DAYS];
static lv_obj_t *s_day_label[TOKEN_DAYS];
static lv_obj_t *s_window_text;
static lv_obj_t *s_window_fill;
static lv_obj_t *s_hint;
static lv_obj_t *s_dots[3];

static int s_view;
static bridge_state_t s_last_state = BRIDGE_IDLE;
static int64_t s_drawn_ms = -1;   // 画在屏幕上的数据是哪一次拉到的
static int s_drawn_view = -1;

static void chips_create(void) {
    int w[TOKEN_VIEWS], total = (TOKEN_VIEWS - 1) * 6;
    for (int i = 0; i < TOKEN_VIEWS; i++) {
        w[i] = app_text_width(&app_f11, VIEW_LABEL[i]) + 18;
        total += w[i];
    }
    int x = (240 - total) / 2;
    for (int i = 0; i < TOKEN_VIEWS; i++) {
        s_chip[i] = app_rbox(s_content, x, CHIP_Y - 10, w[i], 20, 10, APP_COL_S1);
        s_chip_text[i] = app_text(s_content, &app_f11, APP_COL_MUT, x + w[i] / 2, CHIP_Y, APP_TEXT_CENTER, w[i]);
        lv_label_set_text_static(s_chip_text[i], VIEW_LABEL[i]);
        x += w[i] + 6;
    }
}

static void chips_show(int view) {
    for (int i = 0; i < TOKEN_VIEWS; i++) {
        lv_obj_set_style_bg_color(s_chip[i], lv_color_hex(i == view ? APP_COL_TOKEN : APP_COL_S1), 0);
        lv_obj_set_style_text_color(s_chip_text[i], lv_color_hex(i == view ? APP_COL_INK : APP_COL_MUT), 0);
    }
}

static lv_obj_t *token_screen_create(void) {
    s_drawn_ms = -1;   // 新屏上还什么都没画
    s_drawn_view = -1;
    s_scr = app_screen_create();
    s_content = app_box(s_scr, 0, 0, 240, 320, 0x000000);

    chips_create();
    app_num_create(&s_total, s_content, app_glyph_huge, PIXEL_F5, 6, 7, APP_COL_FG);
    s_cost = app_text(s_content, &app_f12, APP_COL_TOKEN, 120, 118, APP_TEXT_CENTER, 232);

    app_rbox(s_content, BAR_X, 136, BAR_W, 8, 4, APP_COL_S2);
    s_split_claude = app_rbox(s_content, BAR_X, 136, BAR_W, 8, 4, APP_COL_TOKEN);
    s_split_codex = app_rbox(s_content, BAR_X, 136, 0, 8, 4, APP_COL_CODEX);
    s_label_claude = app_text(s_content, &app_f10, APP_COL_MUT, 12, 156, APP_TEXT_LEFT, 0);
    s_label_codex = app_text(s_content, &app_f10, APP_COL_MUT, 228, 156, APP_TEXT_RIGHT, 108);

    app_rbox(s_content, 10, 172, 220, 96, 14, APP_COL_S1);
    lv_label_set_text_static(app_text(s_content, &app_f10, APP_COL_MUT, 22, 186, APP_TEXT_LEFT, 0), "近 7 天");
    for (int i = 0; i < TOKEN_DAYS; i++) {
        const int x = 26 + i * 28;
        s_day_bar[i] = app_rbox(s_content, x, DAY_BOTTOM, 16, 0, 4, APP_COL_S3);
        s_day_label[i] = app_text(s_content, &app_f9, APP_COL_DIM, x + 8, 258, APP_TEXT_CENTER, 24);
    }

    lv_label_set_text_static(app_text(s_content, &app_f10, APP_COL_MUT, 12, 284, APP_TEXT_LEFT, 0), "5 小时额度窗口");
    s_window_text = app_text(s_content, &app_f10, APP_COL_FG, 228, 284, APP_TEXT_RIGHT, 100);
    app_rbox(s_content, BAR_X, WINDOW_BAR_Y, BAR_W, 5, 2, APP_COL_S2);
    s_window_fill = app_rbox(s_content, BAR_X, WINDOW_BAR_Y, 0, 5, 2, APP_COL_TOKEN);

    s_hint = app_text(s_content, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236);
    for (int i = 0; i < 3; i++) {
        s_dots[i] = app_box(s_content, 80 + i * 6, 306, 4, 4, APP_COL_S3);
        app_show(s_dots[i], false);
    }

    net_gate_create(&s_gate, s_scr, LAUNCHER_APP_TOKEN, NET_RES_TOKEN);
    chips_show(s_view);
    return s_scr;
}

static void draw_data(const token_data_t *d) {
    const token_view_t *v = &d->views[s_view];
    char buf[48], num[16];

    token_format(v->total, num, sizeof num);
    app_num_set(&s_total, num, 120, PIXEL_ALIGN_CENTER, NUM_CY);
    if (v->has_cost) {
        char cost[16];
        token_format_cost(v->cost, cost, sizeof cost);
        snprintf(buf, sizeof buf, "tokens  ·  ≈ %s", cost);
        app_text_set(s_cost, buf);
    } else {
        app_text_set(s_cost, "tokens");
    }

    const uint64_t parts = v->claude + v->codex;
    int wcc = parts ? (int)((v->claude * BAR_W + parts / 2) / parts) : 0;
    app_show(s_split_claude, wcc > 0);
    app_show(s_split_codex, parts > 0 && wcc < BAR_W - 2);
    if (wcc > 0) lv_obj_set_width(s_split_claude, wcc);
    if (parts > 0 && wcc < BAR_W - 2) {
        const int gap = wcc > 0 ? 2 : 0;
        lv_obj_set_x(s_split_codex, BAR_X + wcc + gap);
        lv_obj_set_width(s_split_codex, BAR_W - wcc - gap);
    }
    token_format(v->claude, num, sizeof num);
    snprintf(buf, sizeof buf, "Claude Code %s", num);
    app_text_set(s_label_claude, buf);
    token_format(v->codex, num, sizeof num);
    snprintf(buf, sizeof buf, "Codex %s", num);
    app_text_set(s_label_codex, buf);

    uint64_t max = 0;
    for (int i = 0; i < TOKEN_DAYS; i++) max = d->days[i] > max ? d->days[i] : max;
    for (int i = 0; i < TOKEN_DAYS; i++) {
        const bool today = i == TOKEN_DAYS - 1;
        const int h = token_bar_height(d->days[i], max, DAY_FULL_H);
        app_show(s_day_bar[i], h > 0);
        if (h > 0) {
            lv_obj_set_y(s_day_bar[i], DAY_BOTTOM - h);
            lv_obj_set_height(s_day_bar[i], h);
            lv_obj_set_style_bg_color(s_day_bar[i], lv_color_hex(today ? APP_COL_TOKEN : APP_COL_S3), 0);
        }
        app_text_set(s_day_label[i], token_wday_label(token_day_wday(d->today_wday, i)));
        lv_obj_set_style_text_color(s_day_label[i], lv_color_hex(today ? APP_COL_TOKEN : APP_COL_DIM), 0);
    }

    if (d->has_window) {
        char left[12];
        token_window_text(d->window_left_s, left, sizeof left);
        snprintf(buf, sizeof buf, "剩 %s", left);
        app_text_set(s_window_text, buf);
        const int w = (int)(BAR_W * d->window_frac + 0.5f);
        app_show(s_window_fill, w > 0);
        if (w > 0) lv_obj_set_width(s_window_fill, w);
    } else {
        app_text_set(s_window_text, "未开始");
        app_show(s_window_fill, false);
    }
}

static void draw_hint(bridge_state_t st, int64_t fetched_ms, int64_t now) {
    if (!net_offline_hint_show(s_hint, fetched_ms)) {
        char buf[48];
        if (st == BRIDGE_BUSY) snprintf(buf, sizeof buf, "同步中…");
        else if (st == BRIDGE_NOT_FOUND) snprintf(buf, sizeof buf, "没找到 Mac 小服务 · 确定重试");
        else if (st == BRIDGE_FAILED) snprintf(buf, sizeof buf, "同步失败 · 确定重试");
        else token_sync_hint(now - fetched_ms, buf, sizeof buf);
        app_text_set(s_hint, buf);
    }
    const int lit = (int)(now / 167) % 3;   // 同模拟页 floor(t * 6) % 3
    for (int i = 0; i < 3; i++) {
        app_show(s_dots[i], st == BRIDGE_BUSY);
        if (st == BRIDGE_BUSY) lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == lit ? APP_COL_TOKEN : APP_COL_S3), 0);
    }
}

static void refresh(void) {
    net_token_refresh();
}

static void tick(lv_timer_t *t) {
    (void)t;
    token_data_t data;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_token_get(&data, &has, &fetched);
    const int64_t now = app_now_ms();

    // 刚联网（比如配网成功）且还没有数据：自动拉一次。
    if (!has && st == BRIDGE_IDLE && net_status().wifi == NET_WIFI_CONNECTED) refresh();
    if (s_last_state == BRIDGE_BUSY && st == BRIDGE_OK) app_toast("已更新", APP_COL_FG);
    s_last_state = st;

    if (!net_gate_update(&s_gate, st, has)) return;
    if (has && (fetched != s_drawn_ms || s_view != s_drawn_view)) {
        draw_data(&data);
        s_drawn_ms = fetched;
        s_drawn_view = s_view;
    }
    draw_hint(st, fetched, now);
}

static void token_enter(void) {
    token_data_t data;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_token_get(&data, &has, &fetched);
    s_last_state = st;
    if (net_status().wifi == NET_WIFI_CONNECTED && st != BRIDGE_BUSY &&
        (!has || app_now_ms() - fetched > STALE_MS)) {
        refresh();
    }
    if (!s_timer) s_timer = lv_timer_create(tick, TICK_MS, NULL);
    tick(NULL);
}

static void token_input(launcher_input_t in) {
    if (s_gate.kind != NET_GATE_HIDDEN) {
        if (net_gate_input(&s_gate, in) == NET_GATE_ACT_REFRESH) refresh();
        return;
    }
    if (in == LAUNCHER_IN_UP || in == LAUNCHER_IN_DOWN) {
        s_view = (s_view + (in == LAUNCHER_IN_UP ? TOKEN_VIEWS - 1 : 1)) % TOKEN_VIEWS;
        chips_show(s_view);
        sfx_play(SFX_MOVE);
        tick(NULL);
    } else if (in == LAUNCHER_IN_OK) {
        bool has;
        token_data_t data;
        int64_t fetched;
        if (net_token_get(&data, &has, &fetched) != BRIDGE_BUSY) {
            net_user_refresh(NET_RES_TOKEN);
            sfx_play(SFX_OK);
            tick(NULL);
        }
    }
}

static void token_leave(void) {
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    net_gate_leave(&s_gate);
}

const app_page_t app_token_page = {
    .create = token_screen_create,
    .enter = token_enter,
    .input = token_input,
    .leave = token_leave,
    .instant_ok = false,
    .lazy = true,
};
