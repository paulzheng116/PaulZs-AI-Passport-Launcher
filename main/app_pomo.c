// main/app_pomo.c —— 番茄钟页（模拟页「4. 番茄钟」）。
//
// 进度环是 4 px 网格上的格子，在 LV_EVENT_DRAW_MAIN 里按行合并成色块直接画
// （不占画布内存）。计时用 esp_timer 的绝对时刻，离开页面后照常走：
// 运行中且不在本页时，状态栏中间显示剩余时间小胶囊；到点响提示音并弹顶部提示。
#include "app_page.h"

#include "app_assets.h"
#include "pomo_logic.h"
#include "sfx.h"

#define TICK_MS  200
#define TOAST_MS 1600
#define DOTS     8

static pomo_state_t s_st;
static bool s_visible;
static lv_obj_t *s_scr;
static lv_obj_t *s_title;
static lv_obj_t *s_ring;
static lv_obj_t *s_state;
static lv_obj_t *s_dots[DOTS];
static lv_obj_t *s_count;
static lv_obj_t *s_hint;
static app_num_t s_time;
static lv_obj_t *s_pill;
static app_num_t s_pill_num;
static lv_obj_t *s_toast;
static int64_t s_toast_until;
static int s_shown_seconds = -1;
static int s_pill_seconds = -1;
static uint16_t s_ring_frac = 65535;

static pomo_ring_cell_t s_cells[POMO_RING_MAX_CELLS];
static size_t s_cell_count;

static uint32_t mode_color(void) {
    return s_st.mode == POMO_FOCUS ? APP_COL_POMO : APP_COL_GREEN;
}

static void ring_draw_cb(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(lv_event_get_target_obj(e), &c);
    const int ox = c.x1 - POMO_RING_GX0 * 4, oy = c.y1 - POMO_RING_GY0 * 4;
    const lv_color_t on = lv_color_hex(mode_color()), off = lv_color_hex(APP_COL_S2);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = 0;
    // 同一行里相邻、同色的格子合成一个矩形，整环约百来个矩形。
    for (size_t i = 0; i < s_cell_count;) {
        const bool lit = s_cells[i].angle <= s_ring_frac;
        size_t j = i + 1;
        while (j < s_cell_count && s_cells[j].gy == s_cells[i].gy && s_cells[j].gx == s_cells[j - 1].gx + 1 &&
               (s_cells[j].angle <= s_ring_frac) == lit) {
            j++;
        }
        const lv_area_t a = {
            .x1 = ox + s_cells[i].gx * 4, .y1 = oy + s_cells[i].gy * 4,
            .x2 = ox + s_cells[j - 1].gx * 4 + 3, .y2 = oy + s_cells[i].gy * 4 + 3,
        };
        d.bg_color = lit ? on : off;
        lv_draw_rect(layer, &d, &a);
        i = j;
    }
}

static int length_index(int len) {
    for (int i = 0; i < 4; i++) {
        if (pomo_state_minutes[i] == len) return i;
    }
    return 1;
}

static void show_time(int64_t now) {
    const int64_t left = pomo_left_ms(&s_st, now);
    const int secs = pomo_display_seconds(left);
    const uint16_t frac = pomo_ring_frac(left, pomo_full_ms(&s_st));
    char buf[8];
    pomo_format_mmss(secs, buf, sizeof buf);
    if (s_visible && secs != s_shown_seconds) {
        app_num_set(&s_time, buf, 120, PIXEL_ALIGN_CENTER, POMO_TIME_CY);
    }
    if (s_visible && frac != s_ring_frac && secs != s_shown_seconds) {
        s_ring_frac = frac;
        lv_obj_invalidate(s_ring);
    }
    s_shown_seconds = s_visible ? secs : -1;

    const bool pill = s_st.run && !s_visible;
    if (pill && secs != s_pill_seconds) {
        const lv_image_dsc_t *bg = s_st.mode == POMO_FOCUS ? &app_img_pomo_pill_focus : &app_img_pomo_pill_break;
        if (lv_image_get_src(s_pill) != bg) lv_image_set_src(s_pill, bg);
        app_num_set(&s_pill_num, buf, 120, PIXEL_ALIGN_CENTER, POMO_PILL_CY);
    } else if (!pill) {
        app_num_hide(&s_pill_num);
    }
    s_pill_seconds = pill ? secs : -1;
    app_show(s_pill, pill);
}

// 状态变化（开始 / 暂停 / 调时长 / 放弃 / 一段结束）后整页重画。
static void show_all(int64_t now) {
    const bool focus = s_st.mode == POMO_FOCUS;
    const bool fresh = pomo_fresh(&s_st, now);
    const uint32_t done = s_st.done > POMO_COUNT_MAX ? POMO_COUNT_MAX : s_st.done;
    const uint32_t nth = s_st.done + 1 > POMO_COUNT_MAX ? POMO_COUNT_MAX : s_st.done + 1;

    lv_obj_set_style_image_recolor(s_title, lv_color_hex(mode_color()), 0);
    app_image_center(s_title, focus ? pomo_title_img[nth] : &app_img_pomo_title_break, POMO_TITLE_CY);
    app_image_center(s_state, s_st.run ? &app_img_pomo_state_run
                              : fresh  ? (focus ? pomo_state_len_img[length_index(s_st.len_min)] : &app_img_pomo_state_break)
                                       : &app_img_pomo_state_paused,
                     POMO_STATE_CY);
    for (int i = 0; i < DOTS; i++) {
        lv_obj_set_style_bg_color(s_dots[i], lv_color_hex((uint32_t)i < s_st.done ? APP_COL_POMO : APP_COL_S2), 0);
    }
    app_image_center(s_count, pomo_count_img[done], POMO_COUNT_CY);
    lv_image_set_src(s_hint, s_st.run ? &app_img_pomo_hint_pause
                             : fresh  ? (focus ? &app_img_pomo_hint_start : &app_img_pomo_hint_start_break)
                                      : &app_img_pomo_hint_resume);
    s_shown_seconds = -1;
    s_ring_frac = (uint16_t)~pomo_ring_frac(pomo_left_ms(&s_st, now), pomo_full_ms(&s_st));  // 强制重画环
    show_time(now);
}

static void toast(const lv_image_dsc_t *img, int64_t now) {
    lv_image_set_src(s_toast, img);
    app_show(s_toast, true);
    s_toast_until = now + TOAST_MS;
}

static void tick_cb(lv_timer_t *t) {
    (void)t;
    const int64_t now = app_now_ms();
    const pomo_event_t ev = pomo_tick(&s_st, now);
    if (ev == POMO_EV_FOCUS_DONE || ev == POMO_EV_BREAK_DONE) {
        sfx_play(SFX_CHIME);
        toast(ev == POMO_EV_FOCUS_DONE ? &app_img_pomo_toast_focus_done : &app_img_pomo_toast_break_done, now);
        show_all(now);
    } else {
        show_time(now);
    }
    if (s_toast_until && now >= s_toast_until) {
        s_toast_until = 0;
        app_show(s_toast, false);
    }
}

static lv_obj_t *pomo_create(void) {
    pomo_init(&s_st, POMO_DEFAULT_MIN);
    s_cell_count = pomo_ring_build(s_cells, POMO_RING_MAX_CELLS);

    s_scr = app_screen_create();
    s_title = app_image_a8(s_scr, NULL, 0, 0, APP_COL_POMO);
    s_ring = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_ring);
    lv_obj_remove_flag(s_ring, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_ring, POMO_RING_GX0 * 4, POMO_RING_GY0 * 4);
    lv_obj_set_size(s_ring, POMO_RING_GRID * 4, POMO_RING_GRID * 4);
    lv_obj_add_event_cb(s_ring, ring_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    app_num_create(&s_time, s_scr, app_glyph_big, PIXEL_F5, 5, 5, APP_COL_FG);
    s_state = app_image(s_scr, NULL, 0, 0);
    for (int i = 0; i < DOTS; i++) s_dots[i] = app_box(s_scr, 60 + i * 16, 256, 10, 10, APP_COL_S2);
    s_count = app_image_a8(s_scr, NULL, 0, 0, APP_COL_MUT);
    s_hint = app_image(s_scr, NULL, APP_HINT_X, APP_HINT_Y);

    // 状态栏层：后台计时胶囊在电量图标之后创建，提示条再盖在最上面。
    lv_obj_t *top = lv_layer_top();
    s_pill = app_image(top, &app_img_pomo_pill_focus, POMO_PILL_X, POMO_PILL_Y);
    app_show(s_pill, false);
    app_num_create(&s_pill_num, top, app_glyph_pill, PIXEL_F3, 2, 5, APP_COL_INK);
    s_toast = app_image(top, &app_img_pomo_toast_give_up, 0, 0);
    app_show(s_toast, false);

    show_all(app_now_ms());
    lv_timer_create(tick_cb, TICK_MS, NULL);
    return s_scr;
}

static void pomo_enter(void) {
    s_visible = true;
    show_all(app_now_ms());
}

static void pomo_input(launcher_input_t in) {
    const int64_t now = app_now_ms();
    switch (pomo_key(&s_st, in, now)) {
    case POMO_EV_START:
    case POMO_EV_PAUSE:
        sfx_play(SFX_OK);
        break;
    case POMO_EV_LENGTH:
        sfx_play(SFX_MOVE);
        break;
    case POMO_EV_GIVE_UP:
        sfx_play(SFX_BACK);
        toast(&app_img_pomo_toast_give_up, now);
        break;
    default:
        return;
    }
    show_all(now);
}

static void pomo_leave(void) {
    s_visible = false;
    show_time(app_now_ms());
}

const app_page_t app_pomo_page = {
    .create = pomo_create,
    .enter = pomo_enter,
    .input = pomo_input,
    .leave = pomo_leave,
    .instant_ok = false,
};
