// main/app_eat.c —— 吃什么页（模拟页「2. 吃什么」）。
//
// 转盘：卡片容器裁剪 7 行菜名（A8 字图按距离着色），转动时每帧按 eat_row() 摆放；
// 每过一格响一声，停下时响结束音并炸一圈像素彩屑。转动中离开页面也会转完。
#include "app_page.h"

#include "app_assets.h"
#include "eat_logic.h"
#include "esp_random.h"
#include "sfx.h"

#include <math.h>

#define TICK_MS     16
#define ROWS        (2 * EAT_ROWS_HALF + 1)
#define PARTICLES   18

typedef struct {
    lv_obj_t *obj;
    float x, y, vx, vy, life;
} particle_t;

static const eat_menu_t MENU = { eat_menu_items, eat_menu_count, EAT_MEALS };
static eat_state_t s_st;
static lv_obj_t *s_scr;
static lv_obj_t *s_chips;
static lv_obj_t *s_sel;
static lv_obj_t *s_rows[ROWS];
static lv_obj_t *s_line;
static lv_obj_t *s_hint;
static particle_t s_parts[PARTICLES];
static bool s_burst;
static int64_t s_last_ms;
static lv_timer_t *s_timer;

static uint32_t rand_below(uint32_t n) {
    return n ? esp_random() % n : 0;
}

static void show_wheel(void) {
    const bool done = s_st.phase == EAT_DONE;
    for (int k = -EAT_ROWS_HALF; k <= EAT_ROWS_HALF; k++) {
        const eat_row_t r = eat_row(&s_st, k);
        lv_obj_t *img = s_rows[k + EAT_ROWS_HALF];
        const lv_image_dsc_t *src = r.big ? eat_big_img[r.item] : eat_small_img[r.item];
        const uint32_t col = r.tone == 0 ? (done ? APP_COL_EAT : APP_COL_FG) : r.tone == 1 ? APP_COL_MUT : APP_COL_DIM;
        lv_image_set_src(img, src);
        lv_obj_set_style_image_recolor(img, lv_color_hex(col), 0);
        // 行坐标相对卡片容器。
        lv_obj_set_pos(img, 120 - (int)src->header.w / 2 - EAT_CARD_X, r.y - (int)src->header.h / 2 - EAT_CARD_Y);
    }
}

static void show_all(void) {
    lv_image_set_src(s_chips, eat_chips_img[s_st.meal]);
    lv_image_set_src(s_sel, s_st.phase == EAT_DONE ? &app_img_eat_sel_1 : &app_img_eat_sel_0);
    switch (s_st.phase) {
    case EAT_IDLE:
        app_image_center(s_line, &app_img_eat_idle_text, EAT_LINE_CY);
        lv_image_set_src(s_hint, &app_img_eat_hint_idle);
        break;
    case EAT_SPIN:
        app_image_center(s_line, &app_img_eat_spin_text, EAT_LINE_CY);
        break;
    case EAT_DONE:
        app_image_center(s_line, eat_done_img[eat_result(&s_st)], EAT_LINE_CY);
        lv_image_set_src(s_hint, &app_img_eat_hint_done);
        break;
    }
    app_show(s_hint, s_st.phase != EAT_SPIN);
    show_wheel();
}

static void burst_start(void) {
    for (int i = 0; i < PARTICLES; i++) {
        particle_t *p = &s_parts[i];
        const float a = (float)lv_rand(0, 6283) / 1000.f;
        const float speed = 40.f + (float)lv_rand(0, 70);
        p->x = 120;
        p->y = 160;
        p->vx = cosf(a) * speed;
        p->vy = sinf(a) * speed - 30.f;
        p->life = 1.f;
    }
    s_burst = true;
}

// 彩屑：同模拟页的抛物线，位置吸附到 4 px 网格，透明度随寿命递减。
static bool burst_step(float dt) {
    if (!s_burst) return false;
    bool alive = false;
    for (int i = 0; i < PARTICLES; i++) {
        particle_t *p = &s_parts[i];
        p->life -= dt * 1.2f;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->vy += 120.f * dt;
        if (p->life <= 0) {
            app_show(p->obj, false);
            continue;
        }
        alive = true;
        lv_obj_set_pos(p->obj, (int32_t)roundf(p->x / 4) * 4, (int32_t)roundf(p->y / 4) * 4);
        lv_obj_set_style_bg_opa(p->obj, (lv_opa_t)(p->life * 255.f), 0);
        app_show(p->obj, true);
    }
    s_burst = alive;
    return alive;
}

static void tick_cb(lv_timer_t *t) {
    const int64_t now = app_now_ms();
    float dt = (float)(now - s_last_ms) / 1000.f;
    if (dt > .1f) dt = .1f;  // 同模拟页：卡顿时最多按 100 ms 推进
    s_last_ms = now;

    bool busy = false;
    if (s_st.phase == EAT_SPIN) {
        const eat_update_t u = eat_update(&s_st, now);
        if (u.ticks > 0) sfx_play(SFX_TICK);
        if (u.done) {
            sfx_play(SFX_WIN);
            burst_start();
            show_all();
        } else {
            show_wheel();
            busy = true;
        }
    }
    busy |= burst_step(dt);
    if (!busy) lv_timer_pause(t);
}

static lv_obj_t *eat_create(void) {
    eat_init(&s_st, &MENU, EAT_DEFAULT_MEAL);
    s_scr = app_screen_create();
    s_chips = app_image(s_scr, eat_chips_img[s_st.meal], 0, EAT_CHIPS_Y);

    lv_obj_t *card = lv_obj_create(s_scr);  // 裁剪容器：滚出卡片的行被切掉
    lv_obj_remove_style_all(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(card, EAT_CARD_X, EAT_CARD_Y);
    lv_obj_set_size(card, EAT_CARD_W, EAT_CARD_H);
    app_image(card, &app_img_eat_card, 0, 0);
    s_sel = app_image(card, &app_img_eat_sel_0, EAT_SEL_X - EAT_CARD_X, EAT_SEL_Y - EAT_CARD_Y);
    for (int i = 0; i < ROWS; i++) s_rows[i] = app_image_a8(card, NULL, 0, 0, APP_COL_FG);

    s_line = app_image_a8(s_scr, NULL, 0, 0, APP_COL_FG);  // RGB565 文案不受着色影响，A8「就吃」用 fg
    s_hint = app_image(s_scr, NULL, APP_HINT_X, APP_HINT_Y);
    for (int i = 0; i < PARTICLES; i++) {
        s_parts[i].obj = app_box(s_scr, 0, 0, 4, 4, eat_burst_colors[i % 5]);
        app_show(s_parts[i].obj, false);
    }
    s_timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    lv_timer_pause(s_timer);
    show_all();
    return s_scr;
}

static void eat_enter(void) {
    if (s_st.phase != EAT_SPIN) s_st.phase = EAT_IDLE;  // 同模拟页 enter()：结果留在转盘上，回到待转状态
    show_all();
}

static void eat_input(launcher_input_t in) {
    const int64_t now = app_now_ms();
    switch (eat_key(&s_st, in, now, rand_below)) {
    case EAT_EV_MEAL:
        sfx_play(SFX_MOVE);
        show_all();
        break;
    case EAT_EV_SPIN:
        show_all();
        s_last_ms = now;
        lv_timer_resume(s_timer);
        break;
    default:
        break;
    }
}

static void eat_leave(void) {
    // 转动中离开：计时器继续把这一转走完（同模拟页，后台也会停下并记住结果）。
}

const app_page_t app_eat_page = {
    .create = eat_create,
    .enter = eat_enter,
    .input = eat_input,
    .leave = eat_leave,
    .instant_ok = false,
};
