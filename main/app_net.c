// main/app_net.c —— 见 app_net.h。
#include "app_net.h"

#include "app_assets.h"
#include "launcher_assets.h"
#include "sfx.h"

#include <stdio.h>

#define ART_X   40
#define ART_Y   40
#define TITLE_Y 182
#define BODY_Y  208
#define HINT_Y  308

#define MINI_PROGRAM "「蓝牙配网-FoloToy AI PASSPORT」"

typedef struct {
    const char *title;
    const char *body;   // NULL：显示 Wi-Fi 名
    const char *hint;
} gate_copy_t;

static const gate_copy_t COPY[] = {
    [NET_GATE_WIFI_OFF] = { "联网不可用", "Wi-Fi 启动失败，重启后再试", "长按 ▲ 返回" },
    [NET_GATE_NO_WIFI] = { "还没连 Wi-Fi", "用微信小程序\n" MINI_PROGRAM "\n给它配网", "确定 开始配网" },
    [NET_GATE_CONNECTING] = { "正在连接 Wi-Fi", NULL, "确定 重新配网" },
    [NET_GATE_FAILED] = { "连不上 Wi-Fi", NULL, "确定 重新配网 · ▼ 立即重试" },
    [NET_GATE_PROV_STARTING] = { "正在打开蓝牙…", "", "长按 ▲ 返回" },
    [NET_GATE_PROV_WAITING] = { "等手机来连",
                                "打开微信小程序\n" MINI_PROGRAM "\n选择 " NET_PROV_DEVICE_NAME,
                                "▼ 清除已存 Wi-Fi · 长按 ▲ 返回" },
    [NET_GATE_PROV_PHONE] = { "手机已连上", "在小程序里选 Wi-Fi\n输入密码后发送", "▼ 清除已存 Wi-Fi · 长按 ▲ 返回" },
    [NET_GATE_PROV_JOINING] = { "正在连接", NULL, "长按 ▲ 返回" },
    [NET_GATE_PROV_DONE] = { "配网成功", NULL, "" },
    [NET_GATE_PROV_JOIN_FAILED] = { "连不上这个 Wi-Fi", "检查密码，或换一个 2.4GHz 网络\n然后在小程序里重新发送",
                                    "▼ 清除已存 Wi-Fi · 长按 ▲ 返回" },
    [NET_GATE_PROV_ERROR] = { "蓝牙打不开", "可以重启后再试", "确定 重试 · 长按 ▲ 返回" },
    [NET_GATE_SYNCING] = { "正在同步…", "从 Mac 小服务拉数据", "" },
    [NET_GATE_NO_BRIDGE] = { "没找到 Mac 小服务",
                             "在 Mac 上运行\npython3 tools/passport_bridge.py\n并和它连同一个 Wi-Fi", "确定 重试" },
    [NET_GATE_BRIDGE_ERROR] = { "Mac 小服务出错了", "看看 Mac 上的终端输出", "确定 重试" },
};

// NET_GATE_SETUP：Mac 小服务在，但缺设置 / 权限。
static const gate_copy_t SETUP_NO_LOCATION = {
    "天气还没设城市", "重新启动 Mac 小服务时加上城市\npython3 tools/passport_bridge.py\n--city 深圳", "确定 重试"
};
static const gate_copy_t SETUP_DENIED_REMIND = {
    "Mac 没给权限", "在 Mac「系统设置 › 隐私与安全性\n› 提醒事项」里\n允许运行小服务的终端", "确定 重试"
};
static const gate_copy_t SETUP_DENIED_CAL = {
    "Mac 没给权限", "在 Mac「系统设置 › 隐私与安全性\n› 日历」里\n允许运行小服务的终端", "确定 重试"
};
static const gate_copy_t SETUP_NO_TOOLS = {
    "Mac 缺少命令行工具", "在 Mac 终端运行\nxcode-select --install\n装好后重启小服务", "确定 重试"
};

static const gate_copy_t *gate_copy(const net_gate_t *g, net_gate_kind_t kind) {
    if (kind != NET_GATE_SETUP) return &COPY[kind];
    switch (net_setup(g->res)) {
    case NET_SETUP_NO_LOCATION: return &SETUP_NO_LOCATION;
    case NET_SETUP_DENIED:      return g->res == NET_RES_CAL ? &SETUP_DENIED_CAL : &SETUP_DENIED_REMIND;
    case NET_SETUP_NO_TOOLS:    return &SETUP_NO_TOOLS;
    default:                    return &COPY[NET_GATE_BRIDGE_ERROR];
    }
}

void net_gate_create(net_gate_t *g, lv_obj_t *scr, int app, net_res_t res) {
    g->res = res;
    g->root = app_box(scr, 0, 0, 240, 320, 0x000000);
    app_image(g->root, launcher_app_img[app], ART_X, ART_Y);
    g->title = app_text(g->root, &app_f14, APP_COL_FG, 120, TITLE_Y, APP_TEXT_CENTER, 224);
    g->body = app_text(g->root, &app_f11, APP_COL_MUT, 120, BODY_Y, APP_TEXT_CENTER, 224);
    g->hint = app_text(g->root, &app_f10, APP_COL_DIM, 120, HINT_Y, APP_TEXT_CENTER, 236);
    g->kind = NET_GATE_HIDDEN;
    app_show(g->root, false);
}

bool net_gate_update(net_gate_t *g, bridge_state_t bridge, bool has_data) {
    const net_status_t st = net_status();
    const net_gate_kind_t kind = net_gate_kind(&st, bridge, has_data);
    if (kind == NET_GATE_HIDDEN) {
        g->kind = kind;
        app_show(g->root, false);
        return true;
    }
    const gate_copy_t *c = gate_copy(g, kind);
    char ssid[NET_SSID_MAX];
    net_ssid(ssid, sizeof ssid);
    char body[128];
    if (c->body) snprintf(body, sizeof body, "%s", c->body);
    else if (kind == NET_GATE_FAILED) snprintf(body, sizeof body, "%s\n会在后台继续重试", ssid);
    else snprintf(body, sizeof body, "%s", ssid);
    app_text_set(g->title, c->title);
    app_text_set(g->body, body);
    app_text_set(g->hint, c->hint);
    g->kind = kind;
    app_show(g->root, true);
    return false;
}

net_gate_action_t net_gate_input(net_gate_t *g, launcher_input_t in) {
    switch (g->kind) {
    case NET_GATE_NO_WIFI:
    case NET_GATE_CONNECTING:
    case NET_GATE_FAILED:
        if (in == LAUNCHER_IN_OK) {
            net_prov_start();
            sfx_play(SFX_OK);
        } else if (in == LAUNCHER_IN_DOWN && g->kind == NET_GATE_FAILED) {
            net_retry();
            sfx_play(SFX_MOVE);
        }
        break;
    case NET_GATE_PROV_WAITING:
    case NET_GATE_PROV_PHONE:
    case NET_GATE_PROV_JOIN_FAILED:
        if (in == LAUNCHER_IN_DOWN) {
            net_forget_wifi();
            sfx_play(SFX_BACK);
            app_toast("已清除保存的 Wi-Fi", APP_COL_FG);
        }
        break;
    case NET_GATE_PROV_ERROR:
        if (in == LAUNCHER_IN_OK) {
            net_prov_stop();
            net_prov_start();
            sfx_play(SFX_OK);
        }
        break;
    case NET_GATE_NO_BRIDGE:
    case NET_GATE_BRIDGE_ERROR:
    case NET_GATE_SETUP:
        if (in == LAUNCHER_IN_OK) {
            sfx_play(SFX_OK);
            return NET_GATE_ACT_REFRESH;
        }
        break;
    default:
        break;
    }
    return NET_GATE_ACT_NONE;
}

void net_gate_leave(net_gate_t *g) {
    (void)g;
    if (net_status().prov != NET_PROV_OFF) net_prov_stop();
}

bool net_offline_hint_show(lv_obj_t *hint, int64_t fetched_ms) {
    if (net_status().wifi == NET_WIFI_CONNECTED) return false;
    char buf[40];
    net_offline_hint(app_now_ms() - fetched_ms, buf, sizeof buf);
    app_text_set(hint, buf);
    return true;
}

void net_user_refresh(net_res_t res) {
    if (net_status().wifi == NET_WIFI_CONNECTED) net_fetch(res);
    else net_retry();
}

bool net_auto_refresh(net_res_t res, bridge_state_t st, bool has_data, int64_t fetched_ms, int64_t every_ms) {
    static int64_t tried[NET_RES_COUNT];
    if (st == BRIDGE_IDLE || st == BRIDGE_BUSY || net_status().wifi != NET_WIFI_CONNECTED) return false;
    const int64_t now = app_now_ms();
    if (has_data && fetched_ms > tried[res]) tried[res] = fetched_ms;
    if (tried[res] == 0) tried[res] = now;   // 开机后第一次就没拉到：从现在起算
    if (now - tried[res] < every_ms) return false;
    tried[res] = now;
    net_fetch(res);
    return true;
}
