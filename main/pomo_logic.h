// main/pomo_logic.h —— 番茄钟状态机与进度环几何（纯逻辑，host 可测），规则同模拟页「4. 番茄钟」。
//
// 按键：确定 开始 / 暂停；没开始时 ▲▼ 调专注时长（15/25/45/60）；暂停时 ▼ 放弃这一个。
// 专注结束自动切到 5 分钟休息（不自动开始），休息结束回到专注。离开页面后继续在后台计时。
// 完成个数只记本次开机（没有时钟，做不了「今天」）。
#pragma once

#include "launcher_nav.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POMO_BREAK_MIN   5
#define POMO_DEFAULT_MIN 25

typedef enum { POMO_FOCUS = 0, POMO_BREAK } pomo_mode_t;

typedef enum {
    POMO_EV_NONE = 0,
    POMO_EV_START,       // 开始 / 继续
    POMO_EV_PAUSE,
    POMO_EV_LENGTH,      // 调了专注时长
    POMO_EV_GIVE_UP,     // 放弃这一个（回到专注起点）
    POMO_EV_FOCUS_DONE,  // 专注完成，done +1，切到休息
    POMO_EV_BREAK_DONE,  // 休息结束，切回专注
} pomo_event_t;

typedef struct {
    pomo_mode_t mode;
    int len_min;         // 专注时长
    bool run;
    int64_t left_ms;     // 暂停 / 未开始时的剩余
    int64_t end_ms;      // 运行时的结束时刻
    uint32_t done;       // 本次开机完成的专注个数
} pomo_state_t;

void pomo_init(pomo_state_t *st, int len_min);
int64_t pomo_full_ms(const pomo_state_t *st);
int64_t pomo_left_ms(const pomo_state_t *st, int64_t now_ms);
// 还没开始（未运行且剩余 = 整段）。
bool pomo_fresh(const pomo_state_t *st, int64_t now_ms);
pomo_event_t pomo_key(pomo_state_t *st, launcher_input_t in, int64_t now_ms);
// 运行中到点时结束这一段并返回 *_DONE，否则 NONE。
pomo_event_t pomo_tick(pomo_state_t *st, int64_t now_ms);
// 显示用的秒数（向上取整，同模拟页 Math.ceil）与 "mm:ss" 文本（buf 至少 6 字节）。
int pomo_display_seconds(int64_t left_ms);
void pomo_format_mmss(int seconds, char *buf, size_t len);
// 合法时长的下一个 / 上一个（越界时停在两端）。
int pomo_step_length(int len_min, int dir);

// 进度环（模拟页 pring(120, 152, 88, 74)）：4 px 网格上的格子，按顺时针角度
// （从 12 点方向起，0..65535 表示 0..1 圈）排好行列。格子数固定，表格由 pomo_ring_build 生成。
#define POMO_RING_CX    120
#define POMO_RING_CY    152
#define POMO_RING_ROUT  88
#define POMO_RING_RIN   74
#define POMO_RING_GX0   8     // floor((CX - ROUT) / 4)
#define POMO_RING_GY0   16    // floor((CY - ROUT) / 4)
#define POMO_RING_GRID  46    // 覆盖的网格边长（格）
#define POMO_RING_MAX_CELLS 600

typedef struct {
    uint8_t gx, gy;      // 屏幕网格坐标（像素 = 格 * 4）
    uint16_t angle;      // 0..65535
} pomo_ring_cell_t;

// 按行（gy）再按列（gx）递增写入，返回格子数。
size_t pomo_ring_build(pomo_ring_cell_t *cells, size_t max);
// 剩余比例（0..65535）；格子 angle <= 它时画成进度色，否则画轨道色（同 a/2π <= frac）。
uint16_t pomo_ring_frac(int64_t left_ms, int64_t full_ms);
