// main/app_token.c —— Token 用量：每个 Agent（Claude / Codex / Antigravity / Cursor）的套餐额度还剩多少、
// 多久后重置，以及本机记录的 token 数和近 7 天柱状图。数据来自 Mac 小服务的 /v1/quota。
// ▲ 换 Agent，▼ 切换日 / 周 / 月，确定 刷新。没联网时由 app_net 的关卡页接管。
//
// 日 / 周 / 月对应套餐里最接近的额度窗口（Claude 是 5 小时和 7 天）；没有那一档时大字改为 token 数。
#include "app_net.h"
#include "app_assets.h"
#include "launcher_assets.h"
#include "sfx.h"
#include "token_logic.h"

#include <stdio.h>
#include <string.h>

#define TICK_MS        200
#define STALE_MS       (60 * 1000)       // 进页面时数据超过 1 分钟就自动刷新
#define AUTO_MS        (3 * 60 * 1000)   // 页面一直开着时多久自动更新一次
#define NAME_Y         42
#define CHIP_Y         70
#define CHIP_W         50
#define CHIP_GAP       8
#define NUM_CY         112
#define LABEL_Y        148
#define BAR_X          12
#define BAR_W          216
#define BAR_Y          162
#define NOTE_Y         182
#define CARD_Y         196
#define CARD_H         96
#define DAY_BOTTOM     272
#define DAY_FULL_H     44

static const char *const PERIOD_CHIP[TOKEN_PERIODS] = { "日", "周", "月" };
static const char *const PERIOD_NAME[TOKEN_PERIODS] = { "今天", "本周", "本月" };

static const struct {
    const char *id;
    uint32_t color;
} AGENT_COLOR[] = {
    { "claude", APP_COL_TOKEN }, { "codex", APP_COL_FISH_TEXT }, { "antigravity", APP_COL_CAL_TEXT },
};

static lv_obj_t *s_scr;
static lv_obj_t *s_content;
static net_gate_t s_gate;
static lv_timer_t *s_timer;

static lv_obj_t *s_name;
static lv_obj_t *s_plan;
static lv_obj_t *s_agent_dot[TOKEN_AGENT_MAX];
static lv_obj_t *s_chip[TOKEN_PERIODS];
static lv_obj_t *s_chip_text[TOKEN_PERIODS];
static app_num_t s_big;
static lv_obj_t *s_label;
static lv_obj_t *s_track;
static lv_obj_t *s_fill;
static lv_obj_t *s_note;
static lv_obj_t *s_used;
static lv_obj_t *s_no_log;
static lv_obj_t *s_day_title;
static lv_obj_t *s_day_bar[TOKEN_DAYS];
static lv_obj_t *s_day_label[TOKEN_DAYS];
static lv_obj_t *s_hint;

static token_data_t s_data;       // 正在显示的那份
static int64_t s_data_ms = -1;    // 它是什么时候拉到的；-1 = 新屏上还什么都没画
static int s_agent;
static int s_period;
static bool s_dirty;              // 换了 Agent / 时段，要重画
static bool s_auto;               // 正在进行的这次是定时自动刷新，不弹提示
static bridge_state_t s_last_state = BRIDGE_IDLE;

static uint32_t agent_color(const token_agent_t *a) {
    for (size_t i = 0; i < sizeof AGENT_COLOR / sizeof AGENT_COLOR[0]; i++) {
        if (strcmp(a->id, AGENT_COLOR[i].id) == 0) return AGENT_COLOR[i].color;
    }
    return APP_COL_FG;
}

static lv_obj_t *token_screen_create(void) {
    s_data_ms = -1;
    s_scr = app_screen_create();
    s_content = app_box(s_scr, 0, 0, 240, 320, 0x000000);

    s_name = app_text(s_content, &app_f14, APP_COL_FG, 12, NAME_Y, APP_TEXT_LEFT, 0);
    s_plan = app_text(s_content, &app_f11, APP_COL_MUT, 12, NAME_Y, APP_TEXT_LEFT, 0);
    for (int i = 0; i < TOKEN_AGENT_MAX; i++) s_agent_dot[i] = app_box(s_content, 0, NAME_Y - 3, 6, 6, APP_COL_S3);

    int x = (240 - TOKEN_PERIODS * CHIP_W - (TOKEN_PERIODS - 1) * CHIP_GAP) / 2;
    for (int i = 0; i < TOKEN_PERIODS; i++) {
        s_chip[i] = app_rbox(s_content, x, CHIP_Y - 10, CHIP_W, 20, 10, APP_COL_S1);
        s_chip_text[i] = app_text(s_content, &app_f11, APP_COL_MUT, x + CHIP_W / 2, CHIP_Y, APP_TEXT_CENTER, CHIP_W);
        lv_label_set_text_static(s_chip_text[i], PERIOD_CHIP[i]);
        x += CHIP_W + CHIP_GAP;
    }

    app_num_create(&s_big, s_content, app_glyph_huge, PIXEL_F5, 6, 7, APP_COL_FG);
    s_label = app_text(s_content, &app_f12, APP_COL_TOKEN, 120, LABEL_Y, APP_TEXT_CENTER, 232);
    s_track = app_rbox(s_content, BAR_X, BAR_Y, BAR_W, 8, 4, APP_COL_S2);
    s_fill = app_rbox(s_content, BAR_X, BAR_Y, BAR_W, 8, 4, APP_COL_TOKEN);
    s_note = app_text(s_content, &app_f11, APP_COL_MUT, 120, NOTE_Y, APP_TEXT_CENTER, 232);

    app_rbox(s_content, 10, CARD_Y, 220, CARD_H, 14, APP_COL_S1);
    s_used = app_text(s_content, &app_f10, APP_COL_FG, 22, CARD_Y + 14, APP_TEXT_LEFT, 140);
    s_day_title = app_text(s_content, &app_f10, APP_COL_MUT, 218, CARD_Y + 14, APP_TEXT_RIGHT, 60);
    lv_label_set_text_static(s_day_title, "近 7 天");
    for (int i = 0; i < TOKEN_DAYS; i++) {
        const int dx = 26 + i * 28;
        s_day_bar[i] = app_rbox(s_content, dx, DAY_BOTTOM, 16, 0, 4, APP_COL_S3);
        s_day_label[i] = app_text(s_content, &app_f9, APP_COL_DIM, dx + 8, DAY_BOTTOM + 10, APP_TEXT_CENTER, 24);
    }
    s_no_log = app_text(s_content, &app_f11, APP_COL_MUT, 120, CARD_Y + CARD_H / 2, APP_TEXT_CENTER, 200);
    lv_label_set_text_static(s_no_log, "Mac 上没有它的 token 记录");

    s_hint = app_text(s_content, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236);
    net_gate_create(&s_gate, s_scr, LAUNCHER_APP_TOKEN, NET_RES_TOKEN);
    return s_scr;
}

static void draw_header(const token_agent_t *a, uint32_t color) {
    app_text_set(s_name, a->name);
    lv_obj_set_style_text_color(s_name, lv_color_hex(color), 0);
    app_text_set(s_plan, a->plan);
    lv_obj_set_x(s_plan, 12 + app_text_width(&app_f14, a->name) + 8);
    for (int i = 0; i < TOKEN_AGENT_MAX; i++) {
        app_show(s_agent_dot[i], i < s_data.count);
        lv_obj_set_x(s_agent_dot[i], 228 - (s_data.count - i) * 10 + 4);
        lv_obj_set_style_bg_color(s_agent_dot[i], lv_color_hex(i == s_agent ? color : APP_COL_S3), 0);
    }
    for (int i = 0; i < TOKEN_PERIODS; i++) {
        lv_obj_set_style_bg_color(s_chip[i], lv_color_hex(i == s_period ? color : APP_COL_S1), 0);
        lv_obj_set_style_text_color(s_chip_text[i], lv_color_hex(i == s_period ? APP_COL_INK : APP_COL_MUT), 0);
    }
}

// 大字、进度条和说明：有这一档额度就显示还剩百分之几，没有就显示这段时间的 token 数。
static void draw_quota(const token_agent_t *a, uint32_t color, int64_t now) {
    const token_quota_t *q = &a->quota[s_period];
    char big[16], label[48], note[64];
    if (q->has) {
        if (q->known) snprintf(big, sizeof big, "%u%%", (unsigned)q->left);
        else snprintf(big, sizeof big, "--");
        const size_t n = token_span_text(q->hours, label, sizeof label);
        if (q->known) snprintf(label + n, sizeof label - n, " · 还剩");
        const int32_t since = (int32_t)((now - s_data_ms) / 1000);
        if (!q->known) snprintf(note, sizeof note, "数据过期了，在 Mac 上打开 Tiny Usage");
        else if (q->reset_s >= 0) token_reset_text(q->reset_s - since, note, sizeof note);
        else note[0] = '\0';
    } else {
        if (a->has_tokens) token_format(a->tokens[s_period], big, sizeof big);
        else snprintf(big, sizeof big, "--");
        if (a->has_tokens) snprintf(label, sizeof label, "%s用的 token", PERIOD_NAME[s_period]);
        else label[0] = '\0';
        snprintf(note, sizeof note, a->age_s < 0 ? "没有额度数据，Mac 上要装 Tiny Usage" : "这个套餐没有%s额度",
                 PERIOD_CHIP[s_period]);
    }
    app_num_set(&s_big, big, 120, PIXEL_ALIGN_CENTER, NUM_CY);
    app_text_set(s_label, label);
    lv_obj_set_style_text_color(s_label, lv_color_hex(color), 0);
    app_text_set(s_note, note);

    const bool bar = q->has && q->known;
    app_show(s_track, bar);
    const int w = bar ? (BAR_W * q->left + 50) / 100 : 0;
    app_show(s_fill, w > 0);
    if (w > 0) {
        lv_obj_set_width(s_fill, w);
        lv_obj_set_style_bg_color(s_fill, lv_color_hex(color), 0);
    }
}

static void draw_tokens(const token_agent_t *a, uint32_t color) {
    app_show(s_no_log, !a->has_tokens);
    app_show(s_used, a->has_tokens);
    app_show(s_day_title, a->has_tokens);
    uint64_t max = 0;
    for (int i = 0; i < TOKEN_DAYS; i++) max = a->days[i] > max ? a->days[i] : max;
    for (int i = 0; i < TOKEN_DAYS; i++) {
        const bool today = i == TOKEN_DAYS - 1;
        const int h = a->has_tokens ? token_bar_height(a->days[i], max, DAY_FULL_H) : 0;
        app_show(s_day_bar[i], h > 0);
        if (h > 0) {
            lv_obj_set_y(s_day_bar[i], DAY_BOTTOM - h);
            lv_obj_set_height(s_day_bar[i], h);
            lv_obj_set_style_bg_color(s_day_bar[i], lv_color_hex(today ? color : APP_COL_S3), 0);
        }
        app_show(s_day_label[i], a->has_tokens);
        app_text_set(s_day_label[i], token_wday_label(token_day_wday(s_data.today_wday, i)));
        lv_obj_set_style_text_color(s_day_label[i], lv_color_hex(today ? color : APP_COL_DIM), 0);
    }
    if (!a->has_tokens) return;
    char num[16], cost[16], buf[48];
    token_format(a->tokens[s_period], num, sizeof num);
    if (a->has_cost && a->cost[s_period] >= 0) {
        token_format_cost(a->cost[s_period], cost, sizeof cost);
        snprintf(buf, sizeof buf, "%s %s · ≈ %s", PERIOD_NAME[s_period], num, cost);
    } else {
        snprintf(buf, sizeof buf, "%s %s tokens", PERIOD_NAME[s_period], num);
    }
    app_text_set(s_used, buf);
}

static void draw_hint(const token_agent_t *a, bridge_state_t st, int64_t now) {
    if (net_offline_hint_show(s_hint, s_data_ms)) return;
    char buf[48];
    if (st == BRIDGE_BUSY) snprintf(buf, sizeof buf, "同步中…");
    else if (st == BRIDGE_NOT_FOUND) snprintf(buf, sizeof buf, "没找到 Mac 小服务 · 确定重试");
    else if (st == BRIDGE_FAILED) snprintf(buf, sizeof buf, "同步失败 · 确定重试");
    else if (a->age_s < 0 || !token_stale_text(a->age_s + (int32_t)((now - s_data_ms) / 1000), buf, sizeof buf)) {
        token_sync_hint(now - s_data_ms, buf, sizeof buf);
    }
    app_text_set(s_hint, buf);
}

static void tick(lv_timer_t *t) {
    (void)t;
    static int64_t drawn_minute;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_peek(NET_RES_TOKEN, &has, &fetched);
    const int64_t now = app_now_ms();

    // 刚联网（比如配网成功）且还没有数据：自动拉一次。
    if (!has && st == BRIDGE_IDLE && net_status().wifi == NET_WIFI_CONNECTED) net_fetch(NET_RES_TOKEN);
    if (s_last_state == BRIDGE_BUSY && st != BRIDGE_BUSY) {
        if (st == BRIDGE_OK && !s_auto) app_toast("已更新", APP_COL_FG);
        s_auto = false;
    }
    s_last_state = st;
    if (net_auto_refresh(NET_RES_TOKEN, st, has, fetched, AUTO_MS)) s_auto = true;

    if (!net_gate_update(&s_gate, st, has)) return;
    if (has && fetched != s_data_ms) {
        net_get(NET_RES_TOKEN, &s_data, sizeof s_data, &has, &fetched);
        s_data_ms = fetched;
        if (s_agent >= s_data.count) s_agent = 0;
        s_dirty = true;
    }
    const token_agent_t *a = &s_data.agents[s_agent];
    const int64_t minute = now / 60000;
    if (s_dirty || minute != drawn_minute) {   // 每分钟重画一次：倒计时要走
        const uint32_t color = agent_color(a);
        draw_header(a, color);
        draw_quota(a, color, now);
        draw_tokens(a, color);
        s_dirty = false;
        drawn_minute = minute;
    }
    draw_hint(a, st, now);
}

static void token_enter(void) {
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_peek(NET_RES_TOKEN, &has, &fetched);
    s_last_state = st;
    s_auto = false;
    if (net_status().wifi == NET_WIFI_CONNECTED && st != BRIDGE_BUSY &&
        (!has || app_now_ms() - fetched > STALE_MS)) {
        net_fetch(NET_RES_TOKEN);
    }
    if (!s_timer) s_timer = lv_timer_create(tick, TICK_MS, NULL);
    tick(NULL);
}

static void token_input(launcher_input_t in) {
    if (s_gate.kind != NET_GATE_HIDDEN) {
        if (net_gate_input(&s_gate, in) == NET_GATE_ACT_REFRESH) net_fetch(NET_RES_TOKEN);
        return;
    }
    if (in == LAUNCHER_IN_UP) {
        if (s_data.count) s_agent = (s_agent + 1) % s_data.count;
        sfx_play(SFX_MOVE);
    } else if (in == LAUNCHER_IN_DOWN) {
        s_period = (s_period + 1) % TOKEN_PERIODS;
        sfx_play(SFX_MOVE);
    } else if (in == LAUNCHER_IN_OK) {
        bool has;
        if (net_peek(NET_RES_TOKEN, &has, NULL) == BRIDGE_BUSY) return;
        net_user_refresh(NET_RES_TOKEN);
        sfx_play(SFX_OK);
    }
    s_dirty = true;
    tick(NULL);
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
