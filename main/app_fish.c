// main/app_fish.c —— 敲木鱼页（模拟页「3. 敲木鱼」）。
//
// 确定按下即敲（不等松手）：木槌按 220 ms 的预渲染帧落下、木鱼下沉一格、火花，
// 飘出「功德 +1」，连击 ≥ 5 显示「连击 ×N」。▲▼ 切换本次 / 累计。
// 本次 = 这次开机以来；累计由 main 在空闲时写入 NVS。
#include "app_page.h"

#include "app_assets.h"
#include "fish_logic.h"
#include "sfx.h"

#define FLOATS        12     // 同时在飘的「功德 +1」上限（连敲 12 下/秒以内不复用）
#define FLOAT_LIFE_MS 1000
#define ANIM_MS       220
#define TICK_MS       16

typedef struct {
    lv_obj_t *img;
    int64_t born;
    int x;
    bool live;
} fish_float_t;

static fish_state_t s_st;
static lv_obj_t *s_scr;
static lv_obj_t *s_label;
static lv_obj_t *s_scene;
static lv_obj_t *s_combo_label;
static app_num_t s_num;
static app_num_t s_combo;
static fish_float_t s_floats[FLOATS];
static int s_next_float;
static int64_t s_hit_at = INT64_MIN / 2;
static int s_step = -1;
static lv_timer_t *s_timer;

void app_fish_restore(uint32_t total) {
    fish_init(&s_st, total);
}

bool app_fish_take_dirty(uint32_t *total) {
    if (!s_st.dirty) return false;
    s_st.dirty = false;
    *total = s_st.total;
    return true;
}

static void show_count(void) {
    char buf[FISH_TEXT_MAX];
    fish_format_count(fish_shown_count(&s_st), buf, sizeof buf);
    app_num_set(&s_num, buf, 120, PIXEL_ALIGN_CENTER, FISH_NUM_CY);
    lv_image_set_src(s_label, s_st.view == FISH_VIEW_SESSION ? &app_img_fish_label_session : &app_img_fish_label_total);
}

static void show_step(int step) {
    if (step == s_step) return;
    s_step = step;
    lv_image_set_src(s_scene, fish_anim_img[step]);
}

// 画当前时刻的一帧；还有东西在动时返回 true。
static bool animate(int64_t now) {
    bool busy = false;
    const int64_t since = now - s_hit_at;
    int step = FISH_ANIM_STEPS - 1;  // 最后一步是静止姿势
    if (since >= 0 && since < ANIM_MS) {
        for (int i = 0; i < FISH_ANIM_STEPS; i++) {
            if (fish_anim_start_ms[i] <= since) step = i;
        }
        busy = true;
    }
    show_step(step);

    for (int i = 0; i < FLOATS; i++) {
        fish_float_t *f = &s_floats[i];
        if (!f->live) continue;
        const int64_t t = now - f->born;
        if (t >= FLOAT_LIFE_MS) {
            f->live = false;
            app_show(f->img, false);
            continue;
        }
        const int y = FISH_FLOAT_Y0 - (int)(FISH_FLOAT_RISE * t / FLOAT_LIFE_MS);
        int opa = (int)((FLOAT_LIFE_MS - t) * 255 * 16 / (10 * FLOAT_LIFE_MS));  // life × 1.6
        if (opa > 255) opa = 255;
        lv_obj_set_pos(f->img, f->x - FISH_FLOAT_W / 2, y - FISH_FLOAT_H / 2);
        lv_obj_set_style_image_opa(f->img, (lv_opa_t)opa, 0);
        busy = true;
    }

    const bool combo = fish_combo_visible(&s_st, now);
    app_show(s_combo_label, combo);
    if (!combo) app_num_hide(&s_combo);
    return busy || combo;
}

static void tick_cb(lv_timer_t *t) {
    if (!animate(app_now_ms())) lv_timer_pause(t);
}

static void knock(void) {
    const int64_t now = app_now_ms();
    fish_knock(&s_st, now);
    s_hit_at = now;
    sfx_play(SFX_KNOCK);

    fish_float_t *f = &s_floats[s_next_float];
    s_next_float = (s_next_float + 1) % FLOATS;
    f->born = now;
    f->x = 62 + (int)lv_rand(0, 63);
    f->live = true;
    app_show(f->img, true);

    show_count();
    if (s_st.combo >= FISH_COMBO_SHOW_MIN) {
        char buf[8];
        lv_snprintf(buf, sizeof buf, "x%u", (unsigned)(s_st.combo > FISH_COMBO_MAX ? FISH_COMBO_MAX : s_st.combo));
        app_num_set(&s_combo, buf, FISH_COMBO_X, PIXEL_ALIGN_LEFT, FISH_COMBO_CY);
    }
    animate(now);
    lv_timer_resume(s_timer);
}

static lv_obj_t *fish_create(void) {
    s_scr = app_screen_create();
    s_label = app_image(s_scr, &app_img_fish_label_session, FISH_LABEL_X, FISH_LABEL_Y);
    app_num_create(&s_num, s_scr, app_glyph_big, PIXEL_F5, 5, 9, APP_COL_FG);
    s_scene = app_image(s_scr, NULL, FISH_SCENE_X, FISH_SCENE_Y);
    show_step(FISH_ANIM_STEPS - 1);
    s_combo_label = app_image(s_scr, &app_img_fish_combo_label, FISH_COMBO_LABEL_X, FISH_COMBO_LABEL_Y);
    app_show(s_combo_label, false);
    app_num_create(&s_combo, s_scr, app_glyph_combo, PIXEL_F5, 3, 5, APP_COL_FISH_TEXT);
    app_image(s_scr, &app_img_fish_hint, APP_HINT_X, APP_HINT_Y);
    // 飘字最后创建，盖在数字和木鱼上面（同模拟页的绘制顺序）。
    for (int i = 0; i < FLOATS; i++) {
        s_floats[i].img = app_image_a8(s_scr, &app_img_fish_float, 0, 0, APP_COL_FISH_TEXT);
        app_show(s_floats[i].img, false);
    }
    s_timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    lv_timer_pause(s_timer);
    show_count();
    return s_scr;
}

static void fish_enter(void) {
    s_hit_at = INT64_MIN / 2;
    for (int i = 0; i < FLOATS; i++) {
        s_floats[i].live = false;
        app_show(s_floats[i].img, false);
    }
    show_count();
    animate(app_now_ms());
}

static void fish_input(launcher_input_t in) {
    if (in == LAUNCHER_IN_OK) {
        knock();
    } else if (in == LAUNCHER_IN_UP || in == LAUNCHER_IN_DOWN) {
        fish_toggle_view(&s_st);
        show_count();
        sfx_play(SFX_MOVE);
    }
}

static void fish_leave(void) {
    lv_timer_pause(s_timer);
}

const app_page_t app_fish_page = {
    .create = fish_create,
    .enter = fish_enter,
    .input = fish_input,
    .leave = fish_leave,
    .instant_ok = true,
};
