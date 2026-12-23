// main/app_net.h —— 联网应用共用的「关卡」页：没联网、正在蓝牙配网、找不到 Mac 小服务时盖住
// 应用内容，并处理这些状态下的按键（确定 开始配网 / 重试，▼ 清除已存 Wi-Fi 等）。
// 线程约定同 app_page.h：只在 LVGL 任务里或持有 bsp_lvgl_lock() 时调用。
#pragma once

#include "app_page.h"
#include "net.h"

typedef enum { NET_GATE_ACT_NONE = 0, NET_GATE_ACT_REFRESH } net_gate_action_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *title;
    lv_obj_t *body;
    lv_obj_t *hint;
    net_gate_kind_t kind;
    net_res_t res;
} net_gate_t;

// app 是 LAUNCHER_APP_* 下标（关卡上方显示这个应用的大图标和名字）；res 是这个应用要的数据
// （Mac 小服务缺设置时按它给出对应的说明）。
void net_gate_create(net_gate_t *g, lv_obj_t *scr, int app, net_res_t res);
// 按当前联网状态刷新；返回 true 表示关卡已隐藏，可以显示应用内容。
bool net_gate_update(net_gate_t *g, bridge_state_t bridge, bool has_data);
// 关卡显示时的按键；返回应用需要做的事。
net_gate_action_t net_gate_input(net_gate_t *g, launcher_input_t in);
// 离开应用：配网界面开着就关掉蓝牙。
void net_gate_leave(net_gate_t *g);

// 断网时（有旧数据，关卡没盖上）把 hint 写成「未联网 · N 分钟前」并返回 true；联网时返回 false，
// 由应用写自己的提示。fetched_ms 是正在显示的那份数据的拉取时间。
bool net_offline_hint_show(lv_obj_t *hint, int64_t fetched_ms);
// 应用里按 确定 刷新：联网就拉 res；断网就立即重连一次（这时拉数据只会白等几秒再报「没找到 Mac 小服务」）。
void net_user_refresh(net_res_t res);
// 页面一直开着（放桌上看）时，在 tick 里调用：联网且离上次拉取超过 every_ms 就再拉一次，拉了返回 true。
// st / has_data / fetched_ms 是 net_peek / net_get 刚给的值。拉失败了也等 every_ms 再试。
bool net_auto_refresh(net_res_t res, bridge_state_t st, bool has_data, int64_t fetched_ms, int64_t every_ms);
