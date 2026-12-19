// main/launcher_nav.h —— Launcher 导航状态机与按键映射（纯逻辑，不依赖 ESP-IDF/LVGL，host 可测）。
//
// 屏幕：首页（头像 + 二维码）→ 应用列表 → 应用页。
// 按键：
//   首页   ▼ / 确定        进入列表（选中第一个）
//   列表   ▲ / ▼           移动选中；在第一个再按 ▲ 回首页
//          确定            进入应用；长按 ▲ 回首页
//   应用页 长按 ▲          回列表（应用里有下一层时先回上一层，见 app_page_t.back）；
//                          其余按键交给应用自己处理（LAUNCHER_FX_APP）
//   长按确定暂不绑定任何功能（2026-12-11 Paul：只保留长按 ▲ 返回，长按确定留给以后的功能）
//   任意非首页空闲超时     回首页
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LAUNCHER_HOME = 0,
    LAUNCHER_LIST,
    LAUNCHER_APP,
} launcher_screen_t;

typedef enum {
    LAUNCHER_IN_NONE = 0,
    LAUNCHER_IN_UP,
    LAUNCHER_IN_DOWN,
    LAUNCHER_IN_OK,
    LAUNCHER_IN_BACK,      // 长按 ▲：返回上一级
} launcher_input_t;

typedef enum {
    LAUNCHER_FX_NONE = 0,  // 无变化
    LAUNCHER_FX_SELECT,    // 同一屏内选中项变化
    LAUNCHER_FX_GO,        // 换屏（from → nav->screen）
    LAUNCHER_FX_APP,       // 应用页内的按键，交给当前应用（input 字段）
} launcher_effect_t;

typedef struct {
    launcher_effect_t effect;
    launcher_screen_t from;
    launcher_input_t input;
} launcher_step_t;

typedef struct {
    launcher_screen_t screen;
    int selected;
    int count;
    int64_t last_input_ms;
} launcher_nav_t;

void launcher_nav_init(launcher_nav_t *nav, int count, int64_t now_ms);
launcher_step_t launcher_nav_input(launcher_nav_t *nav, launcher_input_t in, int64_t now_ms);
// 非首页空闲 >= idle_ms 时回首页并返回 GO；否则返回 NONE。
launcher_step_t launcher_nav_idle(launcher_nav_t *nav, int64_t now_ms, int64_t idle_ms);

// 按键导航这一步该响的音效（同模拟页）：列表移动 / 首页进列表 = MOVE，进应用 = OK，
// 返回 = BACK。应用页内的按键由应用自己发声；空闲自动回首页不经过这里，不响。
typedef enum {
    LAUNCHER_SND_NONE = 0,
    LAUNCHER_SND_MOVE,
    LAUNCHER_SND_OK,
    LAUNCHER_SND_BACK,
} launcher_sound_t;

launcher_sound_t launcher_step_sound(const launcher_nav_t *nav, launcher_step_t step);

// 列表滚动目标（像素）：让选中行停在第 3 行附近，首尾不越界。
int launcher_list_scroll(int selected, int count, int row_h, int list_top, int screen_h);

// 原始按键事件 → Launcher 输入。▼ 按下即响应（连按不丢步）；▲ 和确定在松手时才算单击。
// ▲ 按住到长按门限只发「返回」；确定按住到门限什么都不发（长按确定暂不绑定）。两者长按后松手都不补发单击。
// instant=true（如敲木鱼）时确定按下即算单击（同模拟页）。
typedef enum { LAUNCHER_KEY_UP = 0, LAUNCHER_KEY_DOWN, LAUNCHER_KEY_OK } launcher_key_t;
typedef enum {
    LAUNCHER_EV_PRESS = 0,
    LAUNCHER_EV_LONG,
    LAUNCHER_EV_RELEASE,
    LAUNCHER_EV_OTHER,
} launcher_key_ev_t;

typedef struct {
    bool up_down;
    bool up_long;
    bool ok_down;
    bool ok_long;
    bool ok_fired;
} launcher_keymap_t;

launcher_input_t launcher_keymap_feed(launcher_keymap_t *km, launcher_key_t key, launcher_key_ev_t ev,
                                      bool instant);
