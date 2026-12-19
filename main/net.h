// main/net.h —— Launcher 的联网服务：Wi-Fi 连接与重连、蓝牙配网（BLUFI，配合微信小程序
// 「蓝牙配网-FoloToy AI PASSPORT」）、对时，以及从 Mac 小服务（tools/passport_bridge.py）拉数据
// （Token 用量、天气、提醒事项、日历），并把提醒的完成状态写回 Mac。
//
// 所有联网动作都在一个 "net" 任务里串行完成；本头文件的函数只读快照或投递请求，
// 任何任务都能调用，不阻塞，可以在持有 LVGL 锁时调用。
//
// Wi-Fi 名和密码只在配网连接成功后才写进 NVS（命名空间 launcher），从不打印到日志。
// 没有保存的 Wi-Fi 时不启动 Wi-Fi；蓝牙只在配网界面打开期间运行。
#pragma once

#include "info_logic.h"
#include "net_logic.h"
#include "token_logic.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define NET_PROV_DEVICE_NAME "BLUFI_FoloPassport"  // 小程序只列出以 BLUFI 开头的设备
#define NET_SSID_MAX         33

// 在 app_store_init() 之后调用一次。失败时联网功能不可用（状态为 NET_WIFI_OFF），不影响其它应用。
void net_init(void);

net_status_t net_status(void);
// 正在连 / 已连上 / 正在配的 Wi-Fi 名（没有则空串）。
void net_ssid(char *buf, size_t len);
// 已对时则给出北京时间并返回 true。
bool net_local_time(struct tm *out);

void net_prov_start(void);   // 打开蓝牙配网
void net_prov_stop(void);    // 关闭蓝牙配网
void net_forget_wifi(void);  // 清除已保存的 Wi-Fi 并断开
void net_retry(void);        // 立即重连（清零退避）

/* ---------- Mac 小服务 ---------- */

typedef enum {
    NET_RES_TOKEN = 0,   // token_data_t   /v1/token
    NET_RES_WEATHER,     // weather_data_t /v1/weather
    NET_RES_REMIND,      // remind_data_t  /v1/remind
    NET_RES_CAL,         // cal_data_t     /v1/cal
    NET_RES_COUNT,
} net_res_t;

// 请求刷新一份数据（异步）。
void net_fetch(net_res_t res);
// 当前请求状态；*has_data 表示是否有过成功的数据（有则拷进 out，*fetched_ms 是拉到的时刻，可传 NULL）。
// size 必须是这份数据的结构大小。
bridge_state_t net_get(net_res_t res, void *out, size_t size, bool *has_data, int64_t *fetched_ms);
// 同 net_get，但不拷数据（先看 *fetched_ms 变没变，再决定要不要 net_get）。
bridge_state_t net_peek(net_res_t res, bool *has_data, int64_t *fetched_ms);
// 状态为 BRIDGE_SETUP 时，小服务说缺什么。
net_setup_t net_setup(net_res_t res);

// 把一条提醒标成完成 / 未完成，写回 Mac「提醒事项」（异步）。
void net_remind_done(const char *id, bool done);
// 每次同步结束返回值加一；*ok 是最近一次是否成功。
uint32_t net_remind_sync(bool *ok);

static inline void net_token_refresh(void) {
    net_fetch(NET_RES_TOKEN);
}
static inline bridge_state_t net_token_get(token_data_t *data, bool *has_data, int64_t *fetched_ms) {
    return net_get(NET_RES_TOKEN, data, sizeof *data, has_data, fetched_ms);
}
