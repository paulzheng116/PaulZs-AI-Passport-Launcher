// main/token_logic.h —— Token 用量页的数据和纯逻辑（host 可测）：每个 Agent 的套餐额度和 token 数、
// 数字缩写、费用、柱高、重置倒计时、底部提示。数据由 Mac 小服务（tools/passport_bridge.py 的 /v1/quota）提供。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TOKEN_PERIODS   3   // 日 / 周 / 月
#define TOKEN_DAYS      7   // 近 7 天，最后一个是今天
#define TOKEN_AGENT_MAX 5

// 一档套餐额度。各家的窗口长度不同，按长度归到日 / 周 / 月（如 Claude 是 5 小时和 7 天，没有月）。
typedef struct {
    bool has;            // 这个套餐有这一档
    bool known;          // left 有效；快照过了重置时间就作废
    uint8_t left;        // 还剩百分之几
    uint16_t hours;      // 窗口长度
    int32_t reset_s;     // 拉数据时离重置还有多少秒；< 0 表示没给
} token_quota_t;

typedef struct {
    char id[12];         // "claude" "codex" …，用来选颜色
    char name[16];
    char plan[16];
    int32_t age_s;       // 拉数据时额度快照已经多旧；< 0 表示没有快照
    token_quota_t quota[TOKEN_PERIODS];
    bool has_tokens;     // Mac 本机有它的日志（目前是 Claude Code 和 Codex）
    bool has_cost;       // 只有每个模型都配了价格时才有
    uint64_t tokens[TOKEN_PERIODS];
    float cost[TOKEN_PERIODS];   // 美元；< 0 表示这个时段有模型没配价格
    uint64_t days[TOKEN_DAYS];
} token_agent_t;

typedef struct {
    uint8_t count;
    uint8_t today_wday;  // 0 = 周日
    token_agent_t agents[TOKEN_AGENT_MAX];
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
// 窗口长度 "5 小时额度" "7 天额度"（整天数用天）。
size_t token_span_text(int hours, char *buf, size_t len);
// 重置倒计时："47 分钟后重置" "3 小时 5 分后重置" "3 天 20 小时后重置"；到点了是「已到重置时间，等下次同步」。
size_t token_reset_text(int32_t left_s, char *buf, size_t len);
// 额度快照太旧（超过 TOKEN_STALE_S）时的提示：「额度是 2 小时前的」；还新就返回 0，不写 buf。
#define TOKEN_STALE_S (30 * 60)
size_t token_stale_text(int32_t age_s, char *buf, size_t len);
// "刚刚同步 · 确定刷新" / "3 分钟前同步 · 确定刷新" / "2 小时前同步 · 确定刷新"
size_t token_sync_hint(int64_t ago_ms, char *buf, size_t len);
