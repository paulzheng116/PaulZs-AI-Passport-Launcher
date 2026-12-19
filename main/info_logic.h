// main/info_logic.h —— 天气 / 提醒事项 / 日历三个联网应用的数据结构与纯逻辑（不依赖 ESP-IDF/LVGL，host 可测）。
//
// 数据由 Mac 小服务（tools/passport_bridge.py）的 /v1/weather、/v1/remind、/v1/cal 提供，
// 由 net.c 解析成下面的结构；界面排版照模拟页 sim/passport.html V0.5。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 拷贝 UTF-8 字符串，放不下时在字符边界截断（不留半个汉字）。返回写入的字节数。
size_t info_copy_utf8(char *dst, size_t size, const char *src);

/* ---------- 天气 ---------- */
#define WX_HOURS    6
#define WX_DAYS     3
#define WX_CITY_MAX 48

// 模拟页只有这四种天气图标；雪、雾等用最接近的一种，文字照实写。
typedef enum { WX_SUN = 0, WX_PARTLY, WX_CLOUD, WX_RAIN, WX_KINDS } wx_kind_t;

typedef struct {
    char city[WX_CITY_MAX];              // Mac 小服务 --city 给的名字
    int16_t now, feel, hi, lo, hum;      // ℃，湿度 %
    int16_t code;                        // WMO 天气代码
    int8_t hour0;                        // 第一个逐小时预报的钟点（0–23，即「现在」）
    int16_t hour_code[WX_HOURS];
    int16_t hour_temp[WX_HOURS];
    int16_t day_code[WX_DAYS];           // 今天 / 明天 / 后天
    int16_t day_lo[WX_DAYS];
    int16_t day_hi[WX_DAYS];
} weather_data_t;

// WMO 天气代码 → 中文天气和图标（按 WMO 4677 / Open-Meteo 的代码表）。
const char *wx_cond(int code);
wx_kind_t wx_kind(int code);
// 像素数字用的温度串："21^"、"-5^"（'^' 是 '°'）。
void wx_temp_text(int temp, char *buf, size_t len);
// 逐小时的标签：第 0 个是「现在」，其余是「N时」。
void wx_hour_label(int i, int hour0, char *buf, size_t len);
// 三天温度条（同模拟页：轨道 x 150、宽 46）：按三天里的最低 / 最高温缩放，
// 给出这一天彩色段的 x 和宽（宽至少 6，圆角 3 才画得出来）。
void wx_day_bar(int lo, int hi, int min_all, int max_all, int *x, int *w);

/* ---------- 提醒事项 ---------- */
#define REMIND_MAX       20
#define REMIND_ID_MAX    48
#define REMIND_TITLE_MAX 64
#define REMIND_DUE_MAX   8

typedef struct {
    char id[REMIND_ID_MAX];              // Mac「提醒事项」里的 ID，完成时回传
    char title[REMIND_TITLE_MAX];
    char due[REMIND_DUE_MAX];            // 像素数字显示的到期："15:00"、逾期的 "12.08"、没有时间则空
    bool done;
} remind_item_t;

typedef struct {
    uint8_t count;
    remind_item_t items[REMIND_MAX];
} remind_data_t;

int remind_done_count(const remind_data_t *d);
// 进入时选中第一个没完成的（都完成了选第一个）。
int remind_first_open(const remind_data_t *d);
// 列表滚动目标（同模拟页：行高 42、可视高 210，选中行停在第 4 行）。
int remind_scroll(int sel, int count);

/* ---------- 日历 ---------- */
#define CAL_MAX       12
#define CAL_TITLE_MAX 64
#define CAL_LOC_MAX   48
#define CAL_NO_ALARM  (-1)

typedef struct {
    int64_t start;                       // Unix 秒
    int32_t dur_min;
    int32_t alarm_min;                   // 提前几分钟提醒；CAL_NO_ALARM = 不提醒
    char title[CAL_TITLE_MAX];
    char loc[CAL_LOC_MAX];
} cal_event_t;

typedef struct {
    uint8_t count;                       // 按开始时间排好
    cal_event_t ev[CAL_MAX];
    int64_t server_now;                  // 小服务回包时的 Unix 秒（设备没对时就用它推算现在）
} cal_data_t;

// 下一个还没开始的日程；没有返回 -1。
int cal_next(const cal_data_t *d, int64_t now);
// 已经结束的日程画成灰色。
bool cal_past(const cal_event_t *e, int64_t now);
// 「现在」红线画在哪一行下面：最后一个已开始、且下一个还没开始的日程；没有返回 -1。
int cal_now_line(const cal_data_t *d, int64_t now);
// 进入时选中下一个日程（没有则第一个）。
int cal_first_sel(const cal_data_t *d, int64_t now);
// 距开始还有多久（同模拟页 untilText）："25 分钟后"、"2 小时 5 分后"。
void cal_until(int64_t start, int64_t now, char *buf, size_t len);
// 列表滚动目标（同模拟页：行高 38、可视高 152，选中行停在第 2 行）。
int cal_scroll(int sel, int count);
// 详情里的提醒说明："提前 10 分钟提醒"、"开始时提醒"、"不提醒"。
void cal_alarm_text(int alarm_min, char *buf, size_t len);
