// main/fish_logic.h —— 敲木鱼的计数、连击与像素数字排版（纯逻辑，host 可测）。
//
// 计数：本次 = 这次开机以来；累计 = 存进 NVS，断电不丢（2026-12-10 决定，联网对时前不做「今日」）。
// 连击：两次敲击间隔 < 900 ms 记为连击，>= 5 连才显示（同模拟页）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FISH_COMBO_GAP_MS   900
#define FISH_COMBO_SHOW_MIN 5
#define FISH_DISPLAY_MAX    9999999u   // 5x 像素数字最多放得下 "9,999,999"
#define FISH_COMBO_MAX      9999u
#define FISH_TEXT_MAX       12         // 最长字符串 + 结尾 NUL

typedef enum { FISH_VIEW_SESSION = 0, FISH_VIEW_TOTAL } fish_view_t;

typedef struct {
    uint32_t session;
    uint32_t total;
    uint32_t combo;
    int64_t last_hit_ms;
    fish_view_t view;
    bool dirty;          // total 有未写入 NVS 的变化
} fish_state_t;

void fish_init(fish_state_t *st, uint32_t saved_total);
void fish_knock(fish_state_t *st, int64_t now_ms);
void fish_toggle_view(fish_state_t *st);
uint32_t fish_shown_count(const fish_state_t *st);
bool fish_combo_visible(const fish_state_t *st, int64_t now_ms);

// 千分位格式化（"1,280"），超过 FISH_DISPLAY_MAX 时封顶显示。返回字符数。
size_t fish_format_count(uint32_t n, char *buf, size_t len);
