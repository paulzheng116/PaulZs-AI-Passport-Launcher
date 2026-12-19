// tests/test_net_logic.c —— host tests for main/net_logic.c.
#include "net_logic.h"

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

int main(void) {
    CHECK(net_retry_delay_ms(0) == 2000 && net_retry_delay_ms(1) == 2000);
    CHECK(net_retry_delay_ms(2) == 4000 && net_retry_delay_ms(3) == 8000);
    CHECK(net_retry_delay_ms(8) == 256000);
    CHECK(net_retry_delay_ms(9) == NET_RETRY_MAX_MS && net_retry_delay_ms(1000) == NET_RETRY_MAX_MS);

    CHECK(net_after_failures(1) == NET_WIFI_CONNECTING && net_after_failures(2) == NET_WIFI_CONNECTING);
    CHECK(net_after_failures(3) == NET_WIFI_FAILED && net_after_failures(50) == NET_WIFI_FAILED);

    CHECK(net_status_icon(NET_WIFI_CONNECTED) == NET_ICON_ON);
    CHECK(net_status_icon(NET_WIFI_CONNECTING) == NET_ICON_DIM && net_status_icon(NET_WIFI_FAILED) == NET_ICON_DIM);
    CHECK(net_status_icon(NET_WIFI_NO_CONFIG) == NET_ICON_HIDDEN && net_status_icon(NET_WIFI_OFF) == NET_ICON_HIDDEN);

    CHECK(!net_time_plausible(0) && !net_time_plausible(1735689599));
    CHECK(net_time_plausible(1735689600) && net_time_plausible(1796860800));

    char buf[8];
    net_format_hhmm(9, 5, buf, sizeof buf);
    CHECK(strcmp(buf, "09:05") == 0);
    net_format_hhmm(23, 59, buf, sizeof buf);
    CHECK(strcmp(buf, "23:59") == 0);
    net_format_hhmm(24, 60, buf, sizeof buf);  // out of range never overflows the field
    CHECK(strcmp(buf, "00:00") == 0);

    char hint[40];
    net_offline_hint(-5, hint, sizeof hint);   // clock oddities count as "just now"
    CHECK(strcmp(hint, "未联网 · 刚刚") == 0);
    net_offline_hint(59999, hint, sizeof hint);
    CHECK(strcmp(hint, "未联网 · 刚刚") == 0);
    net_offline_hint(60000, hint, sizeof hint);
    CHECK(strcmp(hint, "未联网 · 1 分钟前") == 0);
    net_offline_hint(59LL * 60000 + 59999, hint, sizeof hint);
    CHECK(strcmp(hint, "未联网 · 59 分钟前") == 0);
    net_offline_hint(60LL * 60000, hint, sizeof hint);
    CHECK(strcmp(hint, "未联网 · 1 小时前") == 0);
    net_offline_hint(30LL * 3600000, hint, sizeof hint);
    CHECK(strcmp(hint, "未联网 · 30 小时前") == 0);

    // Gate: provisioning wins, then Wi-Fi, then the bridge; old data stays up while reconnecting.
    net_status_t st = { .wifi = NET_WIFI_CONNECTED, .prov = NET_PROV_WAITING };
    CHECK(net_gate_kind(&st, BRIDGE_OK, true) == NET_GATE_PROV_WAITING);
    st.prov = NET_PROV_OFF;
    CHECK(net_gate_kind(&st, BRIDGE_OK, true) == NET_GATE_HIDDEN);
    CHECK(net_gate_kind(&st, BRIDGE_IDLE, false) == NET_GATE_SYNCING);
    CHECK(net_gate_kind(&st, BRIDGE_BUSY, false) == NET_GATE_SYNCING);
    CHECK(net_gate_kind(&st, BRIDGE_NOT_FOUND, false) == NET_GATE_NO_BRIDGE);
    CHECK(net_gate_kind(&st, BRIDGE_NOT_FOUND, true) == NET_GATE_HIDDEN);
    CHECK(net_gate_kind(&st, BRIDGE_FAILED, false) == NET_GATE_BRIDGE_ERROR);
    CHECK(net_gate_kind(&st, BRIDGE_SETUP, false) == NET_GATE_SETUP);
    CHECK(net_gate_kind(&st, BRIDGE_SETUP, true) == NET_GATE_HIDDEN);   // keep showing old data
    CHECK(net_setup_parse("no_location") == NET_SETUP_NO_LOCATION);
    CHECK(net_setup_parse("denied") == NET_SETUP_DENIED);
    CHECK(net_setup_parse("no_tools") == NET_SETUP_NO_TOOLS);
    CHECK(net_setup_parse("upstream") == NET_SETUP_NONE && net_setup_parse(NULL) == NET_SETUP_NONE);
    st.wifi = NET_WIFI_CONNECTING;
    CHECK(net_gate_kind(&st, BRIDGE_OK, true) == NET_GATE_HIDDEN);
    CHECK(net_gate_kind(&st, BRIDGE_IDLE, false) == NET_GATE_CONNECTING);
    st.wifi = NET_WIFI_FAILED;
    CHECK(net_gate_kind(&st, BRIDGE_OK, true) == NET_GATE_HIDDEN);   // out of range: keep old data
    CHECK(net_gate_kind(&st, BRIDGE_IDLE, false) == NET_GATE_FAILED);
    st.wifi = NET_WIFI_NO_CONFIG;
    CHECK(net_gate_kind(&st, BRIDGE_OK, true) == NET_GATE_NO_WIFI);
    st.wifi = NET_WIFI_OFF;
    CHECK(net_gate_kind(&st, BRIDGE_IDLE, false) == NET_GATE_WIFI_OFF);
    st.prov = NET_PROV_ERROR;
    CHECK(net_gate_kind(&st, BRIDGE_IDLE, false) == NET_GATE_PROV_ERROR);

    if (s_failures) {
        fprintf(stderr, "test_net_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_net_logic: OK");
    return EXIT_SUCCESS;
}
