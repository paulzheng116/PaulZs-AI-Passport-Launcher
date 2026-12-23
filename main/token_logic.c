// main/token_logic.c —— 见 token_logic.h。
#include "token_logic.h"

#include <stdio.h>

#define TOKEN_MAX_INPUT 1000000000000000ull   // 1e15，乘 100 也不会溢出

// snprintf 的返回值换算成实际写入的字符数（被截断时按缓冲区长度算）。
static size_t put(size_t len, int n) {
    if (n < 0 || len == 0) return 0;
    return (size_t)n < len ? (size_t)n : len - 1;
}

// n 按千分位写出（无后缀）。
static size_t group(uint64_t n, char *buf, size_t len) {
    char digits[24];
    const int nd = snprintf(digits, sizeof digits, "%llu", (unsigned long long)n);
    size_t out = 0;
    for (int i = 0; i < nd; i++) {
        if (out + 1 >= len) break;
        buf[out++] = digits[i];
        const int left = nd - 1 - i;
        if (left > 0 && left % 3 == 0 && out + 1 < len) buf[out++] = ',';
    }
    if (len) buf[out] = '\0';
    return out;
}

size_t token_format(uint64_t n, char *buf, size_t len) {
    if (n > TOKEN_MAX_INPUT) n = TOKEN_MAX_INPUT;
    if (n < 1000) return put(len, snprintf(buf, len, "%u", (unsigned)n));
    static const struct { uint64_t unit; char sfx; } U[] = { { 1000u, 'K' }, { 1000000u, 'M' } };
    for (size_t u = 0; u < sizeof U / sizeof U[0]; u++) {
        const uint64_t unit = U[u].unit;
        const uint64_t h = (n * 100 + unit / 2) / unit;   // 值 × 100
        if (h < 1000) return put(len, snprintf(buf, len, "%u.%02u%c", (unsigned)(h / 100), (unsigned)(h % 100), U[u].sfx));
        const uint64_t t = (n * 10 + unit / 2) / unit;    // 值 × 10
        if (t < 1000) return put(len, snprintf(buf, len, "%u.%u%c", (unsigned)(t / 10), (unsigned)(t % 10), U[u].sfx));
        const uint64_t w = (n + unit / 2) / unit;
        if (w < 1000) return put(len, snprintf(buf, len, "%u%c", (unsigned)w, U[u].sfx));
    }
    uint64_t m = (n + 500000u) / 1000000u;
    if (m > 99999u) m = 99999u;   // "99,999M" 是 6 倍像素字能放下的最宽值
    size_t out = group(m, buf, len);
    if (out + 1 < len) {
        buf[out++] = 'M';
        buf[out] = '\0';
    }
    return out;
}

size_t token_format_cost(double usd, char *buf, size_t len) {
    if (usd < 0) usd = 0;
    if (usd > 9999999) usd = 9999999;
    const uint64_t cents = (uint64_t)(usd * 100 + 0.5);
    if (cents < 10000u) return put(len, snprintf(buf, len, "$%u.%02u", (unsigned)(cents / 100), (unsigned)(cents % 100)));
    const uint64_t tenths = (cents + 5) / 10;
    if (tenths < 10000u) return put(len, snprintf(buf, len, "$%u.%u", (unsigned)(tenths / 10), (unsigned)(tenths % 10)));
    if (len < 2) return 0;
    buf[0] = '$';
    return 1 + group((cents + 50) / 100, buf + 1, len - 1);
}

int token_bar_height(uint64_t v, uint64_t max, int full) {
    if (max == 0 || v == 0 || full <= 0) return 0;
    if (v > max) v = max;
    int h = (int)((v * (uint64_t)full * 2 + max) / (2 * max));
    return h < 2 ? 2 : h;
}

int token_day_wday(int today_wday, int i) {
    return ((today_wday - (TOKEN_DAYS - 1) + i) % 7 + 7) % 7;
}

const char *token_wday_label(int wday) {
    static const char *const L[7] = { "日", "一", "二", "三", "四", "五", "六" };
    return L[((wday % 7) + 7) % 7];
}

size_t token_span_text(int hours, char *buf, size_t len) {
    if (hours >= 24 && hours % 24 == 0) return put(len, snprintf(buf, len, "%d 天额度", hours / 24));
    return put(len, snprintf(buf, len, "%d 小时额度", hours));
}

size_t token_reset_text(int32_t left_s, char *buf, size_t len) {
    if (left_s <= 0) return put(len, snprintf(buf, len, "已到重置时间，等下次同步"));
    const int min = (int)((left_s + 59) / 60);   // 往上取整：还剩几秒时不说「0 分钟后」
    if (min < 60) return put(len, snprintf(buf, len, "%d 分钟后重置", min));
    const int hour = min / 60;
    if (hour < 24) return put(len, snprintf(buf, len, "%d 小时 %d 分后重置", hour, min % 60));
    return put(len, snprintf(buf, len, "%d 天 %d 小时后重置", hour / 24, hour % 24));
}

size_t token_stale_text(int32_t age_s, char *buf, size_t len) {
    if (age_s <= TOKEN_STALE_S) return 0;
    if (age_s < 3600) return put(len, snprintf(buf, len, "额度是 %d 分钟前的", (int)(age_s / 60)));
    if (age_s < 86400) return put(len, snprintf(buf, len, "额度是 %d 小时前的", (int)(age_s / 3600)));
    return put(len, snprintf(buf, len, "额度是 %d 天前的", (int)(age_s / 86400)));
}

size_t token_sync_hint(int64_t ago_ms, char *buf, size_t len) {
    const int64_t min = ago_ms < 0 ? 0 : ago_ms / 60000;
    if (min < 1) return put(len, snprintf(buf, len, "刚刚同步 · 确定刷新"));
    if (min < 60) return put(len, snprintf(buf, len, "%d 分钟前同步 · 确定刷新", (int)min));
    return put(len, snprintf(buf, len, "%d 小时前同步 · 确定刷新", (int)(min / 60)));
}
