// main/eat_logic.h —— 吃什么的转盘逻辑（纯逻辑，host 可测），规则同模拟页「2. 吃什么」。
//
// ▲▼ 换餐段（早餐/午餐/晚餐/夜宵），确定转一转：1.9 s 缓出转过 3 圈多，停在随机一项；
// 尽量不和最近 3 次重复（该餐段 > 4 项时）。转动中不响应按键。
// 没有时钟，进入时不按时间自动选餐段：开机默认午餐，之后记住上次选的餐段（本次开机内）。
#pragma once

#include "launcher_nav.h"

#include <stdbool.h>
#include <stdint.h>

#define EAT_SPIN_MS   1900
#define EAT_RECENT    3
#define EAT_ROW_H     40
#define EAT_CENTER_Y  160
#define EAT_ROWS_HALF 3     // 画 k = -3..3 共 7 行

typedef enum { EAT_IDLE = 0, EAT_SPIN, EAT_DONE } eat_phase_t;

typedef enum {
    EAT_EV_NONE = 0,
    EAT_EV_MEAL,    // 换了餐段
    EAT_EV_SPIN,    // 开始转
} eat_event_t;

// 菜单：items[m][i] 是全局菜名编号（同名菜在不同餐段共用一个编号），count[m] 是该餐段项数。
typedef struct {
    const uint8_t (*items)[10];
    const uint8_t *count;
    int meals;
} eat_menu_t;

typedef struct {
    const eat_menu_t *menu;
    int meal;
    eat_phase_t phase;
    double pos;          // 转盘位置（项），整数时正对中间
    int from, dist;
    int64_t t0;
    int last_tick;
    int recent[EAT_RECENT];  // 最近结果的全局编号，-1 为空
} eat_state_t;

typedef struct {
    int ticks;           // 本次更新经过了几格（> 0 时响一声 tick）
    bool done;           // 刚停下
} eat_update_t;

typedef struct {
    int item;            // 全局菜名编号
    int y;               // 行中心的屏幕 y
    bool big;            // 正中一行（20 px 大字）
    int tone;            // 0 = 正中, 1 = 相邻(mut), 2 = 更远(dim)
} eat_row_t;

void eat_init(eat_state_t *st, const eat_menu_t *menu, int meal);
// rand_below(n) 返回 [0, n) 的随机数。
eat_event_t eat_key(eat_state_t *st, launcher_input_t in, int64_t now_ms, uint32_t (*rand_below)(uint32_t n));
eat_update_t eat_update(eat_state_t *st, int64_t now_ms);
// 第 k 行（-3..3）当前显示什么。
eat_row_t eat_row(const eat_state_t *st, int k);
// 停下时正中那一项的全局编号。
int eat_result(const eat_state_t *st);
