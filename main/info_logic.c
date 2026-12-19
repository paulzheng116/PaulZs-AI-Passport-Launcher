// main/info_logic.c —— 见 info_logic.h。
#include "info_logic.h"

#include <stdio.h>

size_t info_copy_utf8(char *dst, size_t size, const char *src) {
    if (!size) return 0;
    size_t n = 0;
    if (src) {
        while (src[n] && n < size - 1) n++;
        if (src[n]) {   // 被截断：退到一个完整字符的结尾
            size_t start = n;
            while (start > 0 && ((unsigned char)src[start] & 0xC0) == 0x80) start--;
            n = start;
        }
        for (size_t i = 0; i < n; i++) dst[i] = src[i];
    }
    dst[n] = '\0';
    return n;
}

/* ---------- 天气 ---------- */

typedef struct {
    int16_t code;
    uint8_t kind;
    const char *cond;
} wx_row_t;

// WMO 4677 天气代码（Open-Meteo 用的子集）。
static const wx_row_t WX_TABLE[] = {
    { 0, WX_SUN, "晴" },         { 1, WX_SUN, "晴" },          { 2, WX_PARTLY, "多云" },
    { 3, WX_CLOUD, "阴" },       { 45, WX_CLOUD, "雾" },       { 48, WX_CLOUD, "雾凇" },
    { 51, WX_RAIN, "毛毛雨" },   { 53, WX_RAIN, "毛毛雨" },    { 55, WX_RAIN, "毛毛雨" },
    { 56, WX_RAIN, "冻毛毛雨" }, { 57, WX_RAIN, "冻毛毛雨" },  { 61, WX_RAIN, "小雨" },
    { 63, WX_RAIN, "中雨" },     { 65, WX_RAIN, "大雨" },      { 66, WX_RAIN, "冻雨" },
    { 67, WX_RAIN, "冻雨" },     { 71, WX_CLOUD, "小雪" },     { 73, WX_CLOUD, "中雪" },
    { 75, WX_CLOUD, "大雪" },    { 77, WX_CLOUD, "雪粒" },     { 80, WX_RAIN, "阵雨" },
    { 81, WX_RAIN, "阵雨" },     { 82, WX_RAIN, "强阵雨" },    { 85, WX_CLOUD, "阵雪" },
    { 86, WX_CLOUD, "阵雪" },    { 95, WX_RAIN, "雷阵雨" },    { 96, WX_RAIN, "雷阵雨冰雹" },
    { 99, WX_RAIN, "雷阵雨冰雹" },
};

static const wx_row_t *wx_row(int code) {
    for (size_t i = 0; i < sizeof WX_TABLE / sizeof WX_TABLE[0]; i++) {
        if (WX_TABLE[i].code == code) return &WX_TABLE[i];
    }
    return NULL;
}

const char *wx_cond(int code) {
    const wx_row_t *r = wx_row(code);
    return r ? r->cond : "未知";
}

wx_kind_t wx_kind(int code) {
    const wx_row_t *r = wx_row(code);
    return r ? (wx_kind_t)r->kind : WX_CLOUD;
}

void wx_temp_text(int temp, char *buf, size_t len) {
    snprintf(buf, len, "%d^", temp);
}

void wx_hour_label(int i, int hour0, char *buf, size_t len) {
    if (i == 0) snprintf(buf, len, "现在");
    else snprintf(buf, len, "%d时", ((hour0 + i) % 24 + 24) % 24);
}

void wx_day_bar(int lo, int hi, int min_all, int max_all, int *x, int *w) {
    const int x0 = 150, track = 46, min_w = 6;
    if (hi < lo) {
        const int t = lo;
        lo = hi;
        hi = t;
    }
    const int span = max_all - min_all;
    int a = 0, b = track;
    if (span > 0) {
        a = (lo - min_all) * track / span;
        b = (hi - min_all) * track / span;
    }
    if (a < 0) a = 0;
    if (b > track) b = track;
    if (b - a < min_w) {   // 太短：以中点为准撑到最小宽度，不出轨道
        const int mid = (a + b) / 2;
        a = mid - min_w / 2;
        if (a < 0) a = 0;
        if (a > track - min_w) a = track - min_w;
        b = a + min_w;
    }
    *x = x0 + a;
    *w = b - a;
}

/* ---------- 提醒事项 ---------- */

int remind_done_count(const remind_data_t *d) {
    int n = 0;
    for (int i = 0; i < d->count; i++) n += d->items[i].done;
    return n;
}

int remind_first_open(const remind_data_t *d) {
    for (int i = 0; i < d->count; i++) {
        if (!d->items[i].done) return i;
    }
    return 0;
}

static int clamp_scroll(int target, int max) {
    if (target > max) target = max;
    return target < 0 ? 0 : target;
}

int remind_scroll(int sel, int count) {
    return clamp_scroll((sel - 3) * 42, count * 42 - 210);
}

/* ---------- 日历 ---------- */

int cal_next(const cal_data_t *d, int64_t now) {
    for (int i = 0; i < d->count; i++) {
        if (d->ev[i].start > now) return i;
    }
    return -1;
}

bool cal_past(const cal_event_t *e, int64_t now) {
    return e->start + (int64_t)e->dur_min * 60 < now;
}

int cal_now_line(const cal_data_t *d, int64_t now) {
    for (int i = 0; i < d->count; i++) {
        if (d->ev[i].start <= now && (i + 1 == d->count || d->ev[i + 1].start > now)) return i;
    }
    return -1;
}

int cal_first_sel(const cal_data_t *d, int64_t now) {
    const int n = cal_next(d, now);
    return n < 0 ? 0 : n;
}

void cal_until(int64_t start, int64_t now, char *buf, size_t len) {
    const int64_t diff = start - now;
    // Math.round(diff / 60)：.5 向上取整
    int64_t m = diff >= 0 ? (diff + 30) / 60 : -((-diff - 30 + 59) / 60);
    if (m < 0) m = 0;
    if (m < 60) snprintf(buf, len, "%d 分钟后", (int)m);
    else snprintf(buf, len, "%d 小时 %d 分后", (int)(m / 60), (int)(m % 60));
}

int cal_scroll(int sel, int count) {
    return clamp_scroll((sel - 1) * 38, count * 38 - 152);
}

void cal_alarm_text(int alarm_min, char *buf, size_t len) {
    if (alarm_min < 0) snprintf(buf, len, "不提醒");
    else if (alarm_min == 0) snprintf(buf, len, "开始时提醒");
    else snprintf(buf, len, "提前 %d 分钟提醒", alarm_min);
}
