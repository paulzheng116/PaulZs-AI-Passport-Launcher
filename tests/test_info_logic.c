// tests/test_info_logic.c —— host tests for main/info_logic.c.
#include "info_logic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                      \
        }                                                                      \
    } while (0)

static void test_weather(void) {
    char buf[32];
    CHECK(strcmp(wx_cond(0), "晴") == 0 && wx_kind(0) == WX_SUN);
    CHECK(strcmp(wx_cond(2), "多云") == 0 && wx_kind(2) == WX_PARTLY);
    CHECK(strcmp(wx_cond(3), "阴") == 0 && wx_kind(3) == WX_CLOUD);
    CHECK(strcmp(wx_cond(61), "小雨") == 0 && wx_kind(61) == WX_RAIN);
    CHECK(strcmp(wx_cond(73), "中雪") == 0 && wx_kind(73) == WX_CLOUD);   // no snow icon in the sim
    CHECK(strcmp(wx_cond(95), "雷阵雨") == 0 && wx_kind(95) == WX_RAIN);
    CHECK(strcmp(wx_cond(4), "未知") == 0 && wx_kind(4) == WX_CLOUD);

    wx_temp_text(21, buf, sizeof buf);
    CHECK(strcmp(buf, "21^") == 0);
    wx_temp_text(-5, buf, sizeof buf);
    CHECK(strcmp(buf, "-5^") == 0);

    wx_hour_label(0, 17, buf, sizeof buf);
    CHECK(strcmp(buf, "现在") == 0);
    wx_hour_label(1, 17, buf, sizeof buf);
    CHECK(strcmp(buf, "18时") == 0);
    wx_hour_label(5, 22, buf, sizeof buf);
    CHECK(strcmp(buf, "3时") == 0);   // wraps past midnight

    int x, w;
    wx_day_bar(17, 24, 15, 24, &x, &w);   // 46 px over 9 degrees
    CHECK(x == 150 + 10 && w == 46 - 10);
    wx_day_bar(15, 24, 15, 24, &x, &w);
    CHECK(x == 150 && w == 46);
    wx_day_bar(-5, 3, -8, 3, &x, &w);     // below zero
    CHECK(x == 150 + 12 && w == 46 - 12);
    wx_day_bar(20, 20, 20, 20, &x, &w);   // flat: full track
    CHECK(x == 150 && w == 46);
    wx_day_bar(24, 24, 10, 24, &x, &w);   // a point at the top end keeps the minimum width inside the track
    CHECK(w == 6 && x + w == 196);
}

static void test_remind(void) {
    remind_data_t d = { .count = 4 };
    d.items[0].done = true;
    d.items[2].done = true;
    CHECK(remind_done_count(&d) == 2);
    CHECK(remind_first_open(&d) == 1);
    d.items[1].done = d.items[3].done = true;
    CHECK(remind_first_open(&d) == 0);   // all done → first row
    d.count = 0;
    CHECK(remind_first_open(&d) == 0 && remind_done_count(&d) == 0);

    CHECK(remind_scroll(0, 6) == 0);
    CHECK(remind_scroll(4, 6) == 42);     // sel 4 of 6 rows: (4-3)*42 = 42 = 6*42-210
    CHECK(remind_scroll(5, 6) == 42);     // clamped at the end
    CHECK(remind_scroll(10, 20) == 294);
    CHECK(remind_scroll(3, 3) == 0);      // short list never scrolls
}

static void test_cal(void) {
    char buf[40];
    const int64_t t0 = 1765000000;   // any time
    cal_data_t d = { .count = 3 };
    d.ev[0] = (cal_event_t){ .start = t0 - 3600, .dur_min = 30 };
    d.ev[1] = (cal_event_t){ .start = t0 - 600, .dur_min = 45 };
    d.ev[2] = (cal_event_t){ .start = t0 + 25 * 60, .dur_min = 60 };

    CHECK(cal_next(&d, t0) == 2);
    CHECK(cal_first_sel(&d, t0) == 2);
    CHECK(cal_past(&d.ev[0], t0) && !cal_past(&d.ev[1], t0) && !cal_past(&d.ev[2], t0));
    CHECK(cal_now_line(&d, t0) == 1);
    CHECK(cal_now_line(&d, t0 - 7200) == -1);       // before everything
    CHECK(cal_now_line(&d, t0 + 3 * 3600) == 2);    // after the last start
    CHECK(cal_next(&d, t0 + 3 * 3600) == -1 && cal_first_sel(&d, t0 + 3 * 3600) == 0);

    cal_until(t0 + 25 * 60, t0, buf, sizeof buf);
    CHECK(strcmp(buf, "25 分钟后") == 0);
    cal_until(t0 + 29, t0, buf, sizeof buf);
    CHECK(strcmp(buf, "0 分钟后") == 0);
    cal_until(t0 + 30, t0, buf, sizeof buf);        // Math.round(0.5) = 1
    CHECK(strcmp(buf, "1 分钟后") == 0);
    cal_until(t0 + 125 * 60, t0, buf, sizeof buf);
    CHECK(strcmp(buf, "2 小时 5 分后") == 0);
    cal_until(t0 - 90, t0, buf, sizeof buf);        // already started
    CHECK(strcmp(buf, "0 分钟后") == 0);

    CHECK(cal_scroll(0, 5) == 0 && cal_scroll(1, 5) == 0);
    CHECK(cal_scroll(2, 5) == 38);
    CHECK(cal_scroll(4, 5) == 38);                  // 5*38-152 = 38
    CHECK(cal_scroll(3, 4) == 0);                   // 4 rows fit

    cal_alarm_text(10, buf, sizeof buf);
    CHECK(strcmp(buf, "提前 10 分钟提醒") == 0);
    cal_alarm_text(0, buf, sizeof buf);
    CHECK(strcmp(buf, "开始时提醒") == 0);
    cal_alarm_text(CAL_NO_ALARM, buf, sizeof buf);
    CHECK(strcmp(buf, "不提醒") == 0);
}

static void test_copy_utf8(void) {
    char buf[8];
    CHECK(info_copy_utf8(buf, sizeof buf, "abc") == 3 && strcmp(buf, "abc") == 0);
    // "买咖啡" is 9 bytes; 7 bytes of room keep two whole characters.
    CHECK(info_copy_utf8(buf, sizeof buf, "买咖啡") == 6 && strcmp(buf, "买咖") == 0);
    CHECK(info_copy_utf8(buf, sizeof buf, "ab买咖啡") == 5 && strcmp(buf, "ab买") == 0);
    CHECK(info_copy_utf8(buf, sizeof buf, "1234567") == 7 && strcmp(buf, "1234567") == 0);
    CHECK(info_copy_utf8(buf, sizeof buf, NULL) == 0 && buf[0] == '\0');
}

int main(void) {
    test_copy_utf8();
    test_weather();
    test_remind();
    test_cal();
    if (s_failures) {
        fprintf(stderr, "test_info_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_info_logic: OK");
    return EXIT_SUCCESS;
}
