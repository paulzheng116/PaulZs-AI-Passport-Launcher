// main/app_settings.c —— 设置：屏幕亮度、音量。调一档立即生效；停手 1 s 后由 main 写进 NVS，断电不丢。
// ▲ 加一档，▼ 减一档，确定 换到另一项，长按 ▲ 返回。
#include "app_page.h"

#include "app_assets.h"
#include "bsp_display.h"
#include "settings_logic.h"
#include "sfx.h"

#include <stdio.h>

#define BARS     10
#define CARD_X   10
#define CARD_W   220
#define CARD_H   112
#define CARD_Y0  44
#define CARD_GAP 12
#define BAR_X    12     // 以下都相对卡片
#define BAR_W    16
#define BAR_STEP 20
#define BAR_Y    46
#define BAR_H    22

typedef struct {
    const char *name;
    const char *note;
} row_copy_t;

static const row_copy_t COPY[SETTING_COUNT] = {
    [SETTING_BRIGHT] = { "亮度", "调暗更省电，放桌上能亮更久" },
    [SETTING_VOLUME] = { "音量", "调到最低是静音" },
};

static settings_t s_set = { { SETTINGS_BRIGHT_DEF, SETTINGS_VOLUME_DEF } };
static bool s_dirty;
static setting_id_t s_row;

static lv_obj_t *s_card[SETTING_COUNT];
static lv_obj_t *s_value[SETTING_COUNT];
static lv_obj_t *s_bar[SETTING_COUNT][BARS];

static void draw(void) {
    for (int r = 0; r < SETTING_COUNT; r++) {
        const bool on = r == (int)s_row;
        lv_obj_set_style_bg_color(s_card[r], lv_color_hex(on ? APP_COL_S2 : APP_COL_S1), 0);
        lv_obj_set_style_border_width(s_card[r], on ? 2 : 0, 0);
        const uint8_t v = s_set.value[r];
        char buf[12];
        if (r == SETTING_VOLUME && v == 0) snprintf(buf, sizeof buf, "静音");
        else snprintf(buf, sizeof buf, "%u%%", (unsigned)v);
        app_text_set(s_value[r], buf);
        const int lit = settings_bars(v);
        for (int i = 0; i < BARS; i++) {
            const uint32_t col = i >= lit ? APP_COL_S3 : on ? APP_COL_FG : APP_COL_MUT;
            lv_obj_set_style_bg_color(s_bar[r][i], lv_color_hex(col), 0);
        }
    }
}

static lv_obj_t *settings_screen_create(void) {
    lv_obj_t *scr = app_screen_create();
    for (int r = 0; r < SETTING_COUNT; r++) {
        lv_obj_t *c = app_rbox(scr, CARD_X, CARD_Y0 + r * (CARD_H + CARD_GAP), CARD_W, CARD_H, 14, APP_COL_S1);
        lv_obj_set_style_border_color(c, lv_color_hex(APP_COL_SETTINGS), 0);
        s_card[r] = c;
        // 内容另放一层透明框：描边会占内容区，放在卡片里的话选中时会跟着挪 2 px。
        lv_obj_t *in = app_box(scr, CARD_X, CARD_Y0 + r * (CARD_H + CARD_GAP), CARD_W, CARD_H, 0);
        lv_obj_set_style_bg_opa(in, LV_OPA_TRANSP, 0);
        lv_label_set_text_static(app_text(in, &app_f14, APP_COL_FG, BAR_X, 24, APP_TEXT_LEFT, 0), COPY[r].name);
        s_value[r] = app_text(in, &app_f14, APP_COL_FG, CARD_W - BAR_X, 24, APP_TEXT_RIGHT, 80);
        for (int i = 0; i < BARS; i++) {
            s_bar[r][i] = app_box(in, BAR_X + i * BAR_STEP, BAR_Y, BAR_W, BAR_H, APP_COL_S3);
        }
        lv_label_set_text_static(app_text(in, &app_f11, APP_COL_MUT, BAR_X, 90, APP_TEXT_LEFT, 0), COPY[r].note);
    }
    lv_label_set_text_static(app_text(scr, &app_f10, APP_COL_DIM, 120, 308, APP_TEXT_CENTER, 236),
                             "▲ 加 · ▼ 减 · 确定 换一项");
    draw();
    return scr;
}

static void settings_enter(void) {
    s_row = SETTING_BRIGHT;
    draw();
}

static void settings_input(launcher_input_t in) {
    if (in == LAUNCHER_IN_OK) {
        s_row = s_row == SETTING_BRIGHT ? SETTING_VOLUME : SETTING_BRIGHT;
        sfx_play(SFX_OK);
        draw();
        return;
    }
    if (in != LAUNCHER_IN_UP && in != LAUNCHER_IN_DOWN) return;
    if (!settings_adjust(&s_set, s_row, in == LAUNCHER_IN_UP ? 1 : -1)) return;
    s_dirty = true;
    if (s_row == SETTING_BRIGHT) bsp_display_backlight(s_set.value[SETTING_BRIGHT]);
    else sfx_set_volume(s_set.value[SETTING_VOLUME]);
    sfx_play(SFX_MOVE);   // 调音量时正好听到新音量
    draw();
}

static void settings_leave(void) {
}

void app_settings_restore(uint32_t bright, uint32_t volume) {
    s_set.value[SETTING_BRIGHT] = settings_from_store(SETTING_BRIGHT, bright);
    s_set.value[SETTING_VOLUME] = settings_from_store(SETTING_VOLUME, volume);
    bsp_display_backlight(s_set.value[SETTING_BRIGHT]);
    sfx_set_volume(s_set.value[SETTING_VOLUME]);
}

bool app_settings_take_dirty(uint32_t *bright, uint32_t *volume) {
    if (!s_dirty) return false;
    s_dirty = false;
    *bright = s_set.value[SETTING_BRIGHT];
    *volume = s_set.value[SETTING_VOLUME];
    return true;
}

const app_page_t app_settings_page = {
    .create = settings_screen_create,
    .enter = settings_enter,
    .input = settings_input,
    .leave = settings_leave,
    .instant_ok = false,
    .lazy = true,
};
