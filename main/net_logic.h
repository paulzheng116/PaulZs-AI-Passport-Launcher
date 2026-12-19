// main/net_logic.h —— 联网状态的纯逻辑（host 可测）：重连退避、状态到界面文案 / 图标的映射、
// 对时有效性与 hh:mm 格式化。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NET_WIFI_OFF = 0,     // Wi-Fi 起不来（如 NVS 不可用）
    NET_WIFI_NO_CONFIG,   // 没有保存的 Wi-Fi
    NET_WIFI_CONNECTING,
    NET_WIFI_CONNECTED,   // 拿到 IP
    NET_WIFI_FAILED,      // 连续失败 NET_FAIL_AFTER 次；后台仍按退避重试
} net_wifi_t;

typedef enum {
    NET_PROV_OFF = 0,
    NET_PROV_STARTING,     // 正在打开蓝牙
    NET_PROV_WAITING,      // 广播中，等手机
    NET_PROV_PHONE,        // 手机已连上
    NET_PROV_JOINING,      // 收到 Wi-Fi，正在连
    NET_PROV_DONE,         // 配网成功（稍后自动关蓝牙）
    NET_PROV_JOIN_FAILED,  // 这次连不上（密码错 / 找不到网络）
    NET_PROV_ERROR,        // 蓝牙起不来
} net_prov_t;

typedef struct {
    net_wifi_t wifi;
    net_prov_t prov;
    bool time_valid;
} net_status_t;

#define NET_FAIL_AFTER      3
#define NET_RETRY_FIRST_MS  2000
#define NET_RETRY_MAX_MS    (5 * 60 * 1000)

// 第 attempt 次失败后（从 1 起）等多久再连：2 s、4 s、8 s …，封顶 5 分钟。
uint32_t net_retry_delay_ms(int attempt);
// 连续失败 attempts 次后应显示的状态（仍有配置时）。
net_wifi_t net_after_failures(int attempts);

typedef enum { NET_ICON_HIDDEN = 0, NET_ICON_DIM, NET_ICON_ON } net_icon_t;
// 状态栏 Wi-Fi 图标：没配置 / 不可用时不显示，连接中或失败时灰色。
net_icon_t net_status_icon(net_wifi_t wifi);

/* ---------- Mac 小服务请求状态 ---------- */
typedef enum {
    BRIDGE_IDLE = 0,    // 还没请求过
    BRIDGE_BUSY,        // 正在找服务 / 拉数据
    BRIDGE_OK,
    BRIDGE_NOT_FOUND,   // 一直没收到服务的局域网广播
    BRIDGE_FAILED,      // 找到了，但请求或解析失败
    BRIDGE_SETUP,       // 服务在，但它还缺设置或 Mac 的权限（见 net_setup_t）
} bridge_state_t;

// BRIDGE_SETUP 时 Mac 小服务说缺什么。
typedef enum {
    NET_SETUP_NONE = 0,
    NET_SETUP_NO_LOCATION,   // 天气：没给城市
    NET_SETUP_DENIED,        // 提醒 / 日历：Mac 没允许访问
    NET_SETUP_NO_TOOLS,      // 提醒 / 日历：Mac 缺 Xcode 命令行工具，编不了读取工具
} net_setup_t;

// 服务回的 "error" 字段 → net_setup_t（不认识的算 NONE，按请求失败处理）。
net_setup_t net_setup_parse(const char *error);

/* ---------- 联网应用的「关卡」：内容出来之前盖在上面的提示页 ---------- */
typedef enum {
    NET_GATE_HIDDEN = 0,      // 显示应用内容
    NET_GATE_WIFI_OFF,        // Wi-Fi 起不来
    NET_GATE_NO_WIFI,         // 还没配网
    NET_GATE_CONNECTING,
    NET_GATE_FAILED,
    NET_GATE_PROV_STARTING,
    NET_GATE_PROV_WAITING,
    NET_GATE_PROV_PHONE,
    NET_GATE_PROV_JOINING,
    NET_GATE_PROV_DONE,
    NET_GATE_PROV_JOIN_FAILED,
    NET_GATE_PROV_ERROR,
    NET_GATE_SYNCING,         // 已联网，第一次拉数据中
    NET_GATE_NO_BRIDGE,       // 没找到 Mac 小服务
    NET_GATE_BRIDGE_ERROR,
    NET_GATE_SETUP,           // Mac 小服务缺设置 / 权限
} net_gate_kind_t;

// 配网界面优先；有过数据时，重连中、连不上（比如出门了）和拉数据失败都继续显示旧数据。
net_gate_kind_t net_gate_kind(const net_status_t *st, bridge_state_t bridge, bool has_data);

// 系统时间是否已经对过（早于 2025-01-01 视为没对时）。
bool net_time_plausible(int64_t epoch_s);
void net_format_hhmm(int hour, int minute, char *buf, size_t len);
// 断网但还显示着旧数据时的底部提示：「未联网 · 刚刚」「未联网 · N 分钟前」「未联网 · N 小时前」。
void net_offline_hint(int64_t ago_ms, char *buf, size_t len);
