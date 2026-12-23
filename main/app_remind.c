// main/app_remind.c —— 提醒事项：今天的提醒，▲▼ 选择，确定 完成 / 取消，并写回 Mac「提醒事项」。
// 布局照模拟页 V0.5；数据来自 Mac 小服务（EventKit）。没联网或 Mac 没给权限时由 app_net 的关卡页接管。
// 列表只建看得见的几行，滚动时循环使用。
#include "app_net.h"
#include "app_assets.h"
#include "info_logic.h"
#include "launcher_assets.h"
#include "sfx.h"

#include <stdio.h>
#include <string.h>

#define TICK_MS      200
#define STALE_MS     (30 * 1000)   // 进页面时数据超过 30 秒就自动刷新
#define AUTO_MS      (3 * 60 * 1000)   // 页面一直开着时多久自动更新一次
#define LIST_TOP     60            // 模拟页 clip 顶边 top - 2
#define LIST_H       210
#define ROW_H        42
#define ROW_PAD      2             // 第一行在 clip 里的 y
#define SLOTS        (LIST_H / ROW_H + 2)
#define TITLE_W      128
#define SCROLL_MS    180

typedef struct {
    lv_obj_t *box;
    lv_obj_t *title;
    lv_obj_t *strike;
    app_num_t due;
    int item;     // 显示的是第几条（-1 = 空）
    int y;        // 在 clip 里的 y
} slot_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_content;
static net_gate_t s_gate;
static lv_timer_t *s_timer;

static lv_obj_t *s_count;
static lv_obj_t *s_clip;
static lv_obj_t *s_sel_box;
static slot_t s_slot[SLOTS];
static lv_obj_t *s_empty;
static lv_obj_t *s_hint;

static remind_data_t s_data;        // 画在屏幕上的数据（完成状态先改在这里）
static int64_t s_data_ms = -1;
static int s_sel;
static int s_scroll;                // 当前滚动（像素）
static lv_anim_t s_anim;
static bridge_state_t s_last_state = BRIDGE_IDLE;
static uint32_t s_sync_seq;
static bool s_dirty = true;

static lv_obj_t *remind_screen_create(void) {
    s_data_ms = -1;   // 新屏上还什么都没画
    s_dirty = true;
    s_scr = app_screen_create();
    s_content = app_box(s_scr, 0, 0, 240, 320, 0x000000);

    lv_label_set_text_static(app_text(s_content, &app_f16, APP_COL_FG, 14, 42, APP_TEXT_LEFT, 0), "今天");
    s_count = app_text(s_content, &app_f11, APP_COL_REMIND, 226, 42, APP_TEXT_RIGHT, 100);

    s_clip = app_box(s_content, 0, LIST_TOP, 240, LIST_H, 0x000000);
    s_sel_box = app_rbox(s_clip, 8, 0, 224, 38, 11, APP_COL_S2);
    for (int i = 0; i < SLOTS; i++) {
        slot_t *sl = &s_slot[i];
        sl->box = app_image_a8(s_clip, &app_img_remind_box_off, 19, 0, APP_COL_DIM);
        sl->title = app_text(s_clip, &app_f14, APP_COL_FG, 46, 0, APP_TEXT_LEFT, 0);
        sl->strike = app_box(s_clip, 46, 0, 0, 2, APP_COL_DIM);
        app_num_create(&sl->due, s_clip, app_glyph_pill, PIXEL_F3, 2, 5, APP_COL_MUT);
        sl->item = -1;
    }
    s_empty = app_text(s_content, &app_f14, APP_COL_MUT, 120, 150, APP_TEXT_CENTER, 224);
    lv_label_set_text_static(s_empty, "今天没有提醒事项");
    app_show(s_empty, false);
    s_hint = app_text(s_content, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236);

    net_gate_create(&s_gate, s_scr, LAUNCHER_APP_REMIND, NET_RES_REMIND);
    return s_scr;
}

// 按 s_scroll 摆好每一格；s_dirty 时重填内容。
static void layout(void) {
    const int first = s_scroll / ROW_H;
    for (int k = 0; k < SLOTS; k++) {
        slot_t *sl = &s_slot[k];
        const int i = first + k;
        const int y = ROW_PAD + i * ROW_H - s_scroll;
        if (i >= s_data.count || y >= LIST_H) {
            app_show(sl->box, false);
            app_show(sl->title, false);
            app_show(sl->strike, false);
            app_num_hide(&sl->due);
            sl->item = -1;
            continue;
        }
        const remind_item_t *r = &s_data.items[i];
        const bool on = i == s_sel;
        if (sl->item != i || s_dirty) {
            char buf[REMIND_TITLE_MAX + 4];
            app_text_fit(&app_f14, r->title, TITLE_W, buf, sizeof buf);
            app_text_set(sl->title, buf);
            lv_obj_set_style_text_color(sl->title, lv_color_hex(r->done ? APP_COL_DIM : APP_COL_FG), 0);
            lv_image_set_src(sl->box, r->done ? &app_img_remind_box_on : &app_img_remind_box_off);
            lv_obj_set_width(sl->strike, app_text_width(&app_f14, buf));
            sl->item = i;
        }
        if (sl->y != y || s_dirty) {
            lv_obj_set_y(sl->box, y + 10);
            lv_obj_set_y(sl->title, y + 19 - app_f14.mid);
            lv_obj_set_y(sl->strike, y + 18);
            app_num_set(&sl->due, r->due, 222, PIXEL_ALIGN_RIGHT, y + 19);
            sl->y = y;
        }
        app_a8_color(sl->box, r->done || on ? APP_COL_REMIND : APP_COL_DIM);
        app_show(sl->box, true);
        app_show(sl->title, true);
        app_show(sl->strike, r->done);
    }
    app_show(s_sel_box, s_data.count > 0);
    lv_obj_set_y(s_sel_box, ROW_PAD + s_sel * ROW_H - s_scroll);
    s_dirty = false;
}

static void scroll_cb(void *var, int32_t v) {
    (void)var;
    s_scroll = (int)v;
    layout();
}

static void scroll_to_sel(bool animate) {
    const int target = remind_scroll(s_sel, s_data.count);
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
    layout();   // 选中框颜色马上跟上
}

static void draw_header(bridge_state_t st) {
    char buf[32];
    snprintf(buf, sizeof buf, "%d/%d 完成", remind_done_count(&s_data), s_data.count);
    app_text_set(s_count, buf);
    app_show(s_empty, s_data.count == 0);
    if (net_offline_hint_show(s_hint, s_data_ms)) return;
    if (st == BRIDGE_BUSY) app_text_set(s_hint, "同步中…");
    else if (s_data.count == 0) app_text_set(s_hint, "确定 刷新");
    else app_text_set(s_hint, "确定 完成 / 取消");
}

static void tick(lv_timer_t *t) {
    (void)t;
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_peek(NET_RES_REMIND, &has, &fetched);

    if (!has && st == BRIDGE_IDLE && net_status().wifi == NET_WIFI_CONNECTED) net_fetch(NET_RES_REMIND);
    s_last_state = st;
    net_auto_refresh(NET_RES_REMIND, st, has, fetched, AUTO_MS);

    bool ok, restore = false;
    const uint32_t seq = net_remind_sync(&ok);
    if (seq != s_sync_seq) {
        s_sync_seq = seq;
        if (ok) app_toast("已同步到「提醒事项」", APP_COL_REMIND);
        else app_toast("没同步上，已恢复", APP_COL_FG);
        restore = !ok;   // 失败：换回 net 的快照（最近一次确认过的状态），net 也会重新拉一次
    }

    if (!net_gate_update(&s_gate, st, has)) return;
    if (has && (fetched != s_data_ms || restore)) {
        const bool first = s_data_ms < 0;
        net_get(NET_RES_REMIND, &s_data, sizeof s_data, &has, &fetched);
        s_data_ms = fetched;
        if (first || s_sel >= s_data.count) s_sel = remind_first_open(&s_data);
        s_dirty = true;
        scroll_to_sel(false);
    }
    draw_header(st);
}

static void remind_enter(void) {
    bool has = false;
    int64_t fetched = 0;
    const bridge_state_t st = net_get(NET_RES_REMIND, &s_data, sizeof s_data, &has, &fetched);
    s_last_state = st;
    bool sync_ok;
    s_sync_seq = net_remind_sync(&sync_ok);   // 只提示进页面之后的同步结果
    if (has) {   // 同模拟页 enter()：选中第一个没完成的
        s_data_ms = fetched;
        s_sel = remind_first_open(&s_data);
        s_dirty = true;
        scroll_to_sel(false);
    }
    if (net_status().wifi == NET_WIFI_CONNECTED && st != BRIDGE_BUSY &&
        (!has || app_now_ms() - fetched > STALE_MS)) {
        net_fetch(NET_RES_REMIND);
    }
    if (!s_timer) s_timer = lv_timer_create(tick, TICK_MS, NULL);
    tick(NULL);
}

static void remind_input(launcher_input_t in) {
    if (s_gate.kind != NET_GATE_HIDDEN) {
        if (net_gate_input(&s_gate, in) == NET_GATE_ACT_REFRESH) net_fetch(NET_RES_REMIND);
        return;
    }
    const int n = s_data.count;
    if (n == 0) {
        if (in == LAUNCHER_IN_OK && s_last_state != BRIDGE_BUSY) {
            net_user_refresh(NET_RES_REMIND);
            sfx_play(SFX_OK);
        }
        return;
    }
    if (in == LAUNCHER_IN_UP || in == LAUNCHER_IN_DOWN) {
        s_sel = (s_sel + (in == LAUNCHER_IN_UP ? n - 1 : 1)) % n;
        sfx_play(SFX_MOVE);
        scroll_to_sel(true);
    } else if (in == LAUNCHER_IN_OK) {
        remind_item_t *r = &s_data.items[s_sel];
        r->done = !r->done;
        net_remind_done(r->id, r->done);
        sfx_play(r->done ? SFX_OK : SFX_BACK);
        s_dirty = true;
        layout();
        draw_header(s_last_state);
    }
}

static void remind_leave(void) {
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    lv_anim_delete(&s_anim, scroll_cb);
    net_gate_leave(&s_gate);
}

const app_page_t app_remind_page = {
    .create = remind_screen_create,
    .enter = remind_enter,
    .input = remind_input,
    .leave = remind_leave,
    .instant_ok = false,
    .lazy = true,
};
