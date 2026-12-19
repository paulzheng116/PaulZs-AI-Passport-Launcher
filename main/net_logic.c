// main/net_logic.c —— 见 net_logic.h。
#include "net_logic.h"

#include <stdio.h>
#include <string.h>

uint32_t net_retry_delay_ms(int attempt) {
    if (attempt < 1) attempt = 1;
    uint32_t d = NET_RETRY_FIRST_MS;
    for (int i = 1; i < attempt && d < NET_RETRY_MAX_MS; i++) d *= 2;
    return d > NET_RETRY_MAX_MS ? NET_RETRY_MAX_MS : d;
}

net_wifi_t net_after_failures(int attempts) {
    return attempts >= NET_FAIL_AFTER ? NET_WIFI_FAILED : NET_WIFI_CONNECTING;
}

net_icon_t net_status_icon(net_wifi_t wifi) {
    switch (wifi) {
    case NET_WIFI_CONNECTED:  return NET_ICON_ON;
    case NET_WIFI_CONNECTING:
    case NET_WIFI_FAILED:     return NET_ICON_DIM;
    default:                  return NET_ICON_HIDDEN;
    }
}

bool net_time_plausible(int64_t epoch_s) {
    return epoch_s >= 1735689600;  // 2025-01-01 00:00:00 UTC
}

void net_format_hhmm(int hour, int minute, char *buf, size_t len) {
    if (hour < 0 || hour > 23) hour = 0;
    if (minute < 0 || minute > 59) minute = 0;
    snprintf(buf, len, "%02d:%02d", hour, minute);
}

void net_offline_hint(int64_t ago_ms, char *buf, size_t len) {
    const int64_t min = ago_ms < 0 ? 0 : ago_ms / 60000;
    if (min < 1) snprintf(buf, len, "未联网 · 刚刚");
    else if (min < 60) snprintf(buf, len, "未联网 · %d 分钟前", (int)min);
    else snprintf(buf, len, "未联网 · %d 小时前", (int)(min / 60));
}

net_gate_kind_t net_gate_kind(const net_status_t *st, bridge_state_t bridge, bool has_data) {
    switch (st->prov) {
    case NET_PROV_STARTING:    return NET_GATE_PROV_STARTING;
    case NET_PROV_WAITING:     return NET_GATE_PROV_WAITING;
    case NET_PROV_PHONE:       return NET_GATE_PROV_PHONE;
    case NET_PROV_JOINING:     return NET_GATE_PROV_JOINING;
    case NET_PROV_DONE:        return NET_GATE_PROV_DONE;
    case NET_PROV_JOIN_FAILED: return NET_GATE_PROV_JOIN_FAILED;
    case NET_PROV_ERROR:       return NET_GATE_PROV_ERROR;
    default:                   break;
    }
    switch (st->wifi) {
    case NET_WIFI_OFF:        return NET_GATE_WIFI_OFF;
    case NET_WIFI_NO_CONFIG:  return NET_GATE_NO_WIFI;
    case NET_WIFI_CONNECTING: return has_data ? NET_GATE_HIDDEN : NET_GATE_CONNECTING;
    case NET_WIFI_FAILED:     return has_data ? NET_GATE_HIDDEN : NET_GATE_FAILED;
    default:                  break;
    }
    if (has_data) return NET_GATE_HIDDEN;
    switch (bridge) {
    case BRIDGE_NOT_FOUND: return NET_GATE_NO_BRIDGE;
    case BRIDGE_FAILED:    return NET_GATE_BRIDGE_ERROR;
    case BRIDGE_SETUP:     return NET_GATE_SETUP;
    case BRIDGE_OK:        return NET_GATE_HIDDEN;
    default:               return NET_GATE_SYNCING;
    }
}

net_setup_t net_setup_parse(const char *error) {
    if (!error) return NET_SETUP_NONE;
    if (strcmp(error, "no_location") == 0) return NET_SETUP_NO_LOCATION;
    if (strcmp(error, "denied") == 0) return NET_SETUP_DENIED;
    if (strcmp(error, "no_tools") == 0) return NET_SETUP_NO_TOOLS;
    return NET_SETUP_NONE;
}
