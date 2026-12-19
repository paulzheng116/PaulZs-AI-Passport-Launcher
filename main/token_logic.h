// main/token_logic.h —— Token 用量页的数据和纯逻辑（host 可测）：数字缩写、费用、柱高、
// 5 小时窗口剩余时间、同步提示。数据由 Mac 小服务（tools/passport_bridge.py）提供。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TOKEN_VIEWS 3   // 今天 / 本周 / 本月
#define TOKEN_DAYS  7   // 近 7 天，最后一个是今天

typedef struct {
    uint64_t total;
    uint64_t claude;
    uint64_t codex;
    double cost;        // 美元；只有每个模型都配了价格时才有
    bool has_cost;
} token_view_t;

typedef struct {
    token_view_t views[TOKEN_VIEWS];
    uint64_t days[TOKEN_DAYS];
    int today_wday;          // 0 = 周日
    bool has_window;         // Claude Code 5 小时窗口是否进行中
    int32_t window_left_s;
    float window_frac;       // 窗口已过去的比例 0..1
} token_data_t;

// 3 位有效数字缩写："999" "12.3K" "2.84M" "312M"；1000M 起写成 "1,234M"（只用模拟页已有的像素字形）。
size_t token_format(uint64_t n, char *buf, size_t len);
// "$6.12" "$37.30" "$132.4" "$1,234"
size_t token_format_cost(double usd, char *buf, size_t len);
// 柱高：full * v / max 四舍五入；v > 0 时至少 2 px，max = 0 时为 0。
int token_bar_height(uint64_t v, uint64_t max, int full);
// 近 7 天第 i 根柱子（i = 6 是今天）是星期几。
int token_day_wday(int today_wday, int i);
// "日" "一" … "六"（UTF-8）。
const char *token_wday_label(int wday);
// 窗口剩余 "2:13"（h:mm，不足一分钟按 0 分）。
size_t token_window_text(int32_t left_s, char *buf, size_t len);
// "刚刚同步 · 确定刷新" / "3 分钟前同步 · 确定刷新" / "2 小时前同步 · 确定刷新"
size_t token_sync_hint(int64_t ago_ms, char *buf, size_t len);
