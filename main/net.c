// main/net.c —— 见 net.h。
//
// 蓝牙配网部分改编自 FoloToy/ai-passport demo/blufi-provisioning（commit 9c039cc）的
// main/demo_blufi.c：保留它的 BLUFI 事件处理、NimBLE 启停顺序和安全协商，改成由 net 任务
// 串行处理（Wi-Fi / BLUFI 事件回调只投递消息），并把凭据改为「连上才保存」。
#include "net.h"

#include "app_store.h"
#include "net_blufi_security.h"

#include "cJSON.h"
#include "esp_blufi.h"
#include "esp_blufi_api.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "net";

#define KEY_SSID            "wifi_ssid"
#define KEY_PASS            "wifi_pass"
#define TIMEZONE            "CST-8"             // 北京时间
#define NTP_SERVER_CN       "ntp.aliyun.com"
#define NTP_SERVER_GLOBAL   "pool.ntp.org"
#define BEACON_PORT         47821               // Mac 小服务的局域网广播端口（见 tools/passport_bridge.py）
#define BRIDGE_WAIT_MS      8000                // 请求时最多等多久的广播
#define BRIDGE_STALE_MS     30000               // 广播多久没收到就当服务不在了
#define HTTP_TIMEOUT_MS     4000
#define HTTP_BODY_MAX       8192                // 日历 / 提醒的 JSON 最长（小服务会截短标题、限条数）
#define PROV_LINGER_MS      3000                // 配网成功后再留一会儿蓝牙，让小程序收到结果
#define PROV_START_MS       10000               // 打开蓝牙后这么久还没就绪就算失败（不再一直卡着）
#define SWITCH_GUARD_MS     3000                // 换网时等断开事件的兜底时间
#define LOOP_MS             200
#define QUEUE_DEPTH         16
#define TASK_STACK          6144
#define TASK_PRIO           3
#define BLUFI_AP_LIST_COUNT 16

typedef enum {
    MSG_PROV_START, MSG_PROV_STOP, MSG_FORGET, MSG_RETRY, MSG_FETCH, MSG_REMIND_DONE,
    MSG_WIFI_START, MSG_WIFI_DISCONNECTED, MSG_GOT_IP, MSG_SCAN_DONE,
    MSG_BLE_READY, MSG_BLE_CONNECT, MSG_BLE_DISCONNECT, MSG_BLE_FAIL,
    MSG_BLUFI_SSID, MSG_BLUFI_PASS, MSG_BLUFI_BSSID, MSG_BLUFI_CONNECT, MSG_BLUFI_DISCONNECT_AP,
    MSG_BLUFI_STATUS, MSG_BLUFI_LIST,
} msg_type_t;

typedef struct {
    msg_type_t type;
    int arg;
    uint8_t len;
    uint8_t data[64];
} msg_t;

/* ---------- 共享快照（s_lock 保护） ---------- */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static net_status_t s_status = { .wifi = NET_WIFI_OFF, .prov = NET_PROV_OFF };
static char s_shown_ssid[NET_SSID_MAX];

// Mac 小服务的每份数据：最近一次成功的数据和请求状态（s_lock 保护），pending / deadline 只在 net 任务里用。
typedef struct {
    const char *path;
    bool (*parse)(const cJSON *j, void *out);
    size_t size;
    void *data;
    bool has;
    int64_t ms;
    bridge_state_t state;
    net_setup_t setup;
    bool pending;
    int64_t deadline;
} res_t;

static bool parse_token(const cJSON *j, void *out);
static bool parse_weather(const cJSON *j, void *out);
static bool parse_remind(const cJSON *j, void *out);
static bool parse_cal(const cJSON *j, void *out);

static token_data_t s_token;
static weather_data_t s_weather;
static remind_data_t s_remind;
static cal_data_t s_cal;
static res_t s_res[NET_RES_COUNT] = {
    [NET_RES_TOKEN] = { "/v1/quota", parse_token, sizeof s_token, &s_token },
    [NET_RES_WEATHER] = { "/v1/weather", parse_weather, sizeof s_weather, &s_weather },
    [NET_RES_REMIND] = { "/v1/remind", parse_remind, sizeof s_remind, &s_remind },
    [NET_RES_CAL] = { "/v1/cal", parse_cal, sizeof s_cal, &s_cal },
};
static uint32_t s_sync_seq;          // 提醒完成状态每同步完一次加一
static bool s_sync_ok;

/* ---------- 只在 net 任务里用 ---------- */
static QueueHandle_t s_q;
static esp_netif_t *s_sta;
static bool s_wifi_init;
static bool s_wifi_started;
static wifi_config_t s_cfg;          // 当前使用的 Wi-Fi
static wifi_config_t s_pending;      // 小程序发来、还没连的 Wi-Fi
static bool s_connected;
static bool s_connecting;
static bool s_switching;             // 为换网主动断开，等断开事件后用新配置连
static int64_t s_switch_deadline;
static bool s_prov_join;             // 当前这次连接来自配网
static int s_failures;
static int64_t s_retry_at;           // 0 = 没有排队的重连
static bool s_sntp_started;

static bool s_ble_on;
static bool s_ble_connected;
static bool s_host_running;
static bool s_gatt_initialized;
static bool s_btc_initialized;
static volatile bool s_profile_initialized;
static SemaphoreHandle_t s_host_stopped;
static int64_t s_prov_done_at;
static int64_t s_prov_start_at;

static int s_sock = -1;
static uint32_t s_bridge_ip;         // 网络字节序
static uint16_t s_bridge_port;
static int64_t s_bridge_seen;

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

static void post(msg_type_t type, int arg, const void *data, size_t len) {
    if (!s_q) return;
    msg_t m = { .type = type, .arg = arg };
    if (data && len) {
        if (len > sizeof m.data) len = sizeof m.data;
        memcpy(m.data, data, len);
        m.len = (uint8_t)len;
    }
    if (xQueueSend(s_q, &m, 0) != pdTRUE) ESP_LOGW(TAG, "消息队列满，丢弃 %d", type);
    memset(&m, 0, sizeof m);  // 可能含密码
}

static void set_wifi(net_wifi_t w) {
    taskENTER_CRITICAL(&s_lock);
    s_status.wifi = w;
    taskEXIT_CRITICAL(&s_lock);
}

static void set_prov(net_prov_t p) {
    taskENTER_CRITICAL(&s_lock);
    s_status.prov = p;
    taskEXIT_CRITICAL(&s_lock);
}

static net_prov_t get_prov(void) {
    taskENTER_CRITICAL(&s_lock);
    const net_prov_t p = s_status.prov;
    taskEXIT_CRITICAL(&s_lock);
    return p;
}

static void set_shown_ssid(const uint8_t *ssid) {
    taskENTER_CRITICAL(&s_lock);
    strlcpy(s_shown_ssid, ssid ? (const char *)ssid : "", sizeof s_shown_ssid);
    taskEXIT_CRITICAL(&s_lock);
}

static void set_res_state(net_res_t r, bridge_state_t st, net_setup_t setup) {
    taskENTER_CRITICAL(&s_lock);
    s_res[r].state = st;
    s_res[r].setup = setup;
    taskEXIT_CRITICAL(&s_lock);
}

static bool has_ssid(const wifi_config_t *cfg) {
    return cfg->sta.ssid[0] != '\0';
}

/* ======================= Wi-Fi ======================= */

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        post(MSG_WIFI_START, 0, NULL, 0);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *e = data;
        post(MSG_WIFI_DISCONNECTED, e->reason, NULL, 0);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        post(MSG_SCAN_DONE, 0, NULL, 0);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        post(MSG_GOT_IP, (int)e->ip_info.ip.addr, NULL, 0);
    }
}

static esp_err_t wifi_start(void) {
    if (!s_wifi_init) {
        s_sta = esp_netif_create_default_wifi_sta();
        if (!s_sta) return ESP_ERR_NO_MEM;
        wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
        esp_err_t err = esp_wifi_init(&init);
        if (err != ESP_OK) return err;
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL);
        if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL);
        if (err == ESP_OK) err = esp_wifi_set_storage(WIFI_STORAGE_RAM);  // 凭据由我们自己存
        if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err != ESP_OK) return err;
        s_wifi_init = true;
    }
    if (!s_wifi_started) {
        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
        if (err == ESP_OK) err = esp_wifi_start();
        if (err != ESP_OK) return err;
        s_wifi_started = true;
    }
    return ESP_OK;
}

static void wifi_stop(void) {
    if (!s_wifi_started) return;
    esp_wifi_scan_stop();
    esp_wifi_disconnect();
    esp_wifi_stop();
    s_wifi_started = false;
    s_connected = false;
    s_connecting = false;
}

static void connect_now(void) {
    if (!has_ssid(&s_cfg) || !s_wifi_started) return;
    s_connecting = true;
    set_wifi(net_after_failures(s_failures));
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_connect: %s", esp_err_to_name(err));
        s_connecting = false;
        s_failures++;
        set_wifi(net_after_failures(s_failures));
        s_retry_at = now_ms() + net_retry_delay_ms(s_failures);
    }
}

// 用已保存的 Wi-Fi 作当前配置；返回是否有。
static bool load_saved(void) {
    char ssid[NET_SSID_MAX], pass[65];
    memset(&s_cfg, 0, sizeof s_cfg);
    const bool ok = app_store_get_str(KEY_SSID, ssid, sizeof ssid) && ssid[0];
    if (ok) {
        app_store_get_str(KEY_PASS, pass, sizeof pass);
        memcpy(s_cfg.sta.ssid, ssid, strlen(ssid));
        memcpy(s_cfg.sta.password, pass, strlen(pass));
        s_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;  // 同参考实现：不限制加密方式
    }
    memset(pass, 0, sizeof pass);
    return ok;
}

static void start_with_saved(void) {
    if (!load_saved()) {
        set_wifi(NET_WIFI_NO_CONFIG);
        set_shown_ssid(NULL);
        return;
    }
    set_shown_ssid(s_cfg.sta.ssid);
    s_failures = 0;
    set_wifi(NET_WIFI_CONNECTING);
    const esp_err_t err = wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi 启动失败: %s", esp_err_to_name(err));
        set_wifi(NET_WIFI_OFF);
        return;
    }
    if (s_wifi_started) {
        esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
        if (!s_connecting && !s_connected) connect_now();
    }
}

static void bridge_close(void) {
    if (s_sock >= 0) {
        close(s_sock);
        s_sock = -1;
    }
    s_bridge_seen = 0;
}

static void bridge_open(void) {
    if (s_sock >= 0) return;
    const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return;
    const int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(BEACON_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0 || fcntl(s, F_SETFL, O_NONBLOCK) != 0) {
        ESP_LOGW(TAG, "广播端口 %d 打不开", BEACON_PORT);
        close(s);
        return;
    }
    s_sock = s;
}

static void send_wifi_report(esp_blufi_sta_conn_state_t state);

static void on_got_ip(uint32_t ip) {
    s_connected = true;
    s_connecting = false;
    s_failures = 0;
    s_retry_at = 0;
    set_wifi(NET_WIFI_CONNECTED);
    ESP_LOGI(TAG, "已联网，IP " IPSTR, IP2STR((esp_ip4_addr_t *)&ip));
    if (!s_sntp_started) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST(NTP_SERVER_CN, NTP_SERVER_GLOBAL));
        s_sntp_started = esp_netif_sntp_init(&cfg) == ESP_OK;
    }
    bridge_open();
    if (s_prov_join) {
        s_prov_join = false;
        const bool saved = app_store_set_str(KEY_SSID, (const char *)s_cfg.sta.ssid) &&
                           app_store_set_str(KEY_PASS, (const char *)s_cfg.sta.password);
        if (!saved) ESP_LOGW(TAG, "Wi-Fi 已连上，但没能保存，重启后需要重新配网");
        if (s_ble_connected) send_wifi_report(ESP_BLUFI_STA_CONN_SUCCESS);
        set_prov(NET_PROV_DONE);
        s_prov_done_at = now_ms();
    }
}

static void on_disconnected(int reason) {
    s_connected = false;
    s_connecting = false;
    bridge_close();
    if (s_switching) {   // 换网：用新配置连
        s_switching = false;
        connect_now();
        return;
    }
    if (!has_ssid(&s_cfg)) {
        set_wifi(NET_WIFI_NO_CONFIG);
        return;
    }
    ESP_LOGW(TAG, "Wi-Fi 断开 reason=%d", reason);
    if (s_prov_join) {   // 小程序发来的 Wi-Fi 连不上：告诉手机，退回已保存的
        s_prov_join = false;
        if (s_ble_connected) send_wifi_report(ESP_BLUFI_STA_CONN_FAIL);
        set_prov(NET_PROV_JOIN_FAILED);
        if (!load_saved()) {
            esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
            set_shown_ssid(NULL);
            set_wifi(NET_WIFI_NO_CONFIG);
            return;
        }
        esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
        set_shown_ssid(s_cfg.sta.ssid);
        s_failures = 0;
    }
    s_failures++;
    set_wifi(net_after_failures(s_failures));
    s_retry_at = now_ms() + net_retry_delay_ms(s_failures);
}

static void forget_wifi(void) {
    app_store_erase(KEY_SSID);
    app_store_erase(KEY_PASS);
    memset(&s_cfg, 0, sizeof s_cfg);
    s_retry_at = 0;
    s_failures = 0;
    s_switching = false;
    s_prov_join = false;
    set_shown_ssid(NULL);
    if (s_wifi_started) {
        esp_wifi_disconnect();
        esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
        if (!s_ble_on) wifi_stop();   // 配网界面还开着时留着 Wi-Fi 给小程序扫描
    }
    s_connected = false;
    s_connecting = false;
    bridge_close();
    set_wifi(NET_WIFI_NO_CONFIG);
    ESP_LOGI(TAG, "已清除保存的 Wi-Fi");
}

/* ======================= 蓝牙配网（BLUFI over NimBLE） ======================= */

// 配网时 Wi-Fi、蓝牙和界面同时在跑，内部 RAM 很紧：关键步骤打出余量，看是哪一步不够。
static size_t largest_block(void) {
    return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static void log_heap(const char *where) {
    ESP_LOGI(TAG, "内存（%s）: free=%u largest=%u min=%u", where, (unsigned)esp_get_free_heap_size(),
             (unsigned)largest_block(), (unsigned)esp_get_minimum_free_heap_size());
}

static void send_wifi_report(esp_blufi_sta_conn_state_t state) {
    esp_blufi_extra_info_t info = { 0 };
    const size_t n = strnlen((const char *)s_cfg.sta.ssid, sizeof s_cfg.sta.ssid);
    if (n > 0) {
        info.sta_ssid = s_cfg.sta.ssid;
        info.sta_ssid_len = n;
    }
    esp_blufi_send_wifi_conn_report(WIFI_MODE_STA, state, 0, &info);
}

static void send_wifi_list(void) {
    uint16_t count = BLUFI_AP_LIST_COUNT;
    wifi_ap_record_t *records = calloc(BLUFI_AP_LIST_COUNT, sizeof *records);
    esp_blufi_ap_record_t *list = calloc(BLUFI_AP_LIST_COUNT, sizeof *list);
    if (!records || !list || esp_wifi_scan_get_ap_records(&count, records) != ESP_OK) {
        esp_blufi_send_error_info(ESP_BLUFI_WIFI_SCAN_FAIL);
    } else {
        for (uint16_t i = 0; i < count; i++) {
            list[i].rssi = records[i].rssi;
            memcpy(list[i].ssid, records[i].ssid, sizeof list[i].ssid);
        }
        if (s_ble_connected) esp_blufi_send_wifi_list(count, list);
    }
    free(records);
    free(list);
}

// 以下回调在 BTC / NimBLE 任务里执行：只做参考实现里必须当场做的 BLE 动作，其余投递给 net 任务。
static void blufi_event(esp_blufi_cb_event_t event, esp_blufi_cb_param_t *param) {
    switch (event) {
    case ESP_BLUFI_EVENT_INIT_FINISH:
        esp_blufi_adv_start_with_name(NET_PROV_DEVICE_NAME);
        post(MSG_BLE_READY, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_BLE_CONNECT:
        esp_blufi_adv_stop();
        if (net_blufi_security_init() != 0) {
            post(MSG_BLE_FAIL, 0, NULL, 0);
            break;
        }
        post(MSG_BLE_CONNECT, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_BLE_DISCONNECT:
        net_blufi_security_deinit();
        esp_blufi_adv_start_with_name(NET_PROV_DEVICE_NAME);
        post(MSG_BLE_DISCONNECT, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_SET_WIFI_OPMODE:
        break;   // 只支持 STA
    case ESP_BLUFI_EVENT_RECV_STA_BSSID:
        post(MSG_BLUFI_BSSID, 0, param->sta_bssid.bssid, 6);
        break;
    case ESP_BLUFI_EVENT_RECV_STA_SSID:
        if (param->sta_ssid.ssid_len <= 0 || param->sta_ssid.ssid_len >= (int)sizeof s_cfg.sta.ssid) {
            esp_blufi_send_error_info(ESP_BLUFI_DATA_FORMAT_ERROR);
            break;
        }
        post(MSG_BLUFI_SSID, 0, param->sta_ssid.ssid, (size_t)param->sta_ssid.ssid_len);
        break;
    case ESP_BLUFI_EVENT_RECV_STA_PASSWD:
        if (param->sta_passwd.passwd_len < 0 || param->sta_passwd.passwd_len >= (int)sizeof s_cfg.sta.password) {
            esp_blufi_send_error_info(ESP_BLUFI_DATA_FORMAT_ERROR);
            break;
        }
        post(MSG_BLUFI_PASS, 0, param->sta_passwd.passwd, (size_t)param->sta_passwd.passwd_len);
        break;
    case ESP_BLUFI_EVENT_REQ_CONNECT_TO_AP:
        post(MSG_BLUFI_CONNECT, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_REQ_DISCONNECT_FROM_AP:
    case ESP_BLUFI_EVENT_DEAUTHENTICATE_STA:
        post(MSG_BLUFI_DISCONNECT_AP, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_GET_WIFI_STATUS:
        post(MSG_BLUFI_STATUS, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_GET_WIFI_LIST:
        post(MSG_BLUFI_LIST, 0, NULL, 0);
        break;
    case ESP_BLUFI_EVENT_RECV_SLAVE_DISCONNECT_BLE:
        esp_blufi_disconnect();
        break;
    case ESP_BLUFI_EVENT_REPORT_ERROR:
        esp_blufi_send_error_info(param->report_error.state);
        break;
    default:
        break;
    }
}

static esp_blufi_callbacks_t s_callbacks = {
    .event_cb = blufi_event,
    .negotiate_data_handler = net_blufi_negotiate,
    .encrypt_func = net_blufi_encrypt,
    .decrypt_func = net_blufi_decrypt,
    .checksum_func = net_blufi_checksum,
};

static void blufi_reset(int reason) {
    ESP_LOGE(TAG, "NimBLE reset: %d", reason);
    post(MSG_BLE_FAIL, 0, NULL, 0);
}

static void blufi_sync(void) {
    if (esp_blufi_profile_init() == 0) s_profile_initialized = true;
    else post(MSG_BLE_FAIL, 0, NULL, 0);
}

static void host_task(void *arg) {
    (void)arg;
    nimble_port_run();
    if (s_host_stopped) xSemaphoreGive(s_host_stopped);
    nimble_port_freertos_deinit();
}

static void ble_stop(void) {
    if (!s_ble_on) return;
    s_ble_connected = false;
    net_blufi_security_deinit();
    if (s_profile_initialized) esp_blufi_adv_stop();
    if (s_gatt_initialized) {
        esp_blufi_gatt_svr_deinit();
        s_gatt_initialized = false;
    }
    bool host_stopped = !s_host_running;
    if (s_host_running) {
        const int rc = nimble_port_stop();
        if (rc == 0) {
            xSemaphoreTake(s_host_stopped, portMAX_DELAY);
            host_stopped = true;
        } else {
            ESP_LOGE(TAG, "nimble_port_stop failed: %d", rc);
        }
    }
    if (host_stopped) nimble_port_deinit();
    s_host_running = false;
    if (s_profile_initialized) {
        esp_blufi_profile_deinit();
        s_profile_initialized = false;
    }
    if (s_btc_initialized) {
        esp_blufi_btc_deinit();
        s_btc_initialized = false;
    }
    if (s_host_stopped) {
        vSemaphoreDelete(s_host_stopped);
        s_host_stopped = NULL;
    }
    s_ble_on = false;
    ESP_LOGI(TAG, "蓝牙配网已关闭");
}

static esp_err_t ble_start(void) {
    esp_err_t err = esp_blufi_register_callbacks(&s_callbacks);
    if (err != ESP_OK) return err;
    err = nimble_port_init();
    if (err != ESP_OK) return err;
    s_ble_on = true;   // 之后的失败都走 ble_stop() 清理
    s_host_stopped = xSemaphoreCreateBinary();
    if (!s_host_stopped) return ESP_ERR_NO_MEM;
    ble_hs_cfg.reset_cb = blufi_reset;
    ble_hs_cfg.sync_cb = blufi_sync;
    ble_hs_cfg.gatts_register_cb = esp_blufi_gatt_svr_register_cb;
    if (esp_blufi_gatt_svr_init() != 0) return ESP_FAIL;
    s_gatt_initialized = true;
    if (ble_svc_gap_device_name_set(NET_PROV_DEVICE_NAME) != 0) return ESP_FAIL;
    esp_blufi_btc_init();
    s_btc_initialized = true;
    // esp_nimble_enable() 建主机任务失败时不报错（照样返回 ESP_OK），之后永远等不到同步，
    // 界面就一直停在「正在打开蓝牙」。先自己看内存够不够建这个任务。
    if (largest_block() < CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE + 1024) {
        ESP_LOGE(TAG, "内存不够建 NimBLE 主机任务");
        return ESP_ERR_NO_MEM;
    }
    err = esp_nimble_enable(host_task);
    if (err == ESP_OK) s_host_running = true;
    return err;
}

static void prov_start(void) {
    if (s_ble_on) return;
    set_prov(NET_PROV_STARTING);
    s_prov_start_at = now_ms();
    log_heap("配网前");
    esp_err_t err = wifi_start();   // 小程序要设备扫描 Wi-Fi
    if (err == ESP_OK) err = ble_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "蓝牙配网启动失败: %s", esp_err_to_name(err));
        log_heap("启动失败");
        ble_stop();
        set_prov(NET_PROV_ERROR);
        return;
    }
    ESP_LOGI(TAG, "蓝牙配网已打开，设备名 %s", NET_PROV_DEVICE_NAME);
    log_heap("蓝牙已启动");
}

static void prov_stop(void) {
    ble_stop();
    set_prov(NET_PROV_OFF);
    memset(&s_pending, 0, sizeof s_pending);
    if (!has_ssid(&s_cfg)) wifi_stop();   // 没有可连的 Wi-Fi 就不必开着
}

// 小程序要求连接刚发来的 Wi-Fi。
static void blufi_join(void) {
    if (!has_ssid(&s_pending)) {
        esp_blufi_send_error_info(ESP_BLUFI_DATA_FORMAT_ERROR);
        return;
    }
    s_cfg = s_pending;
    memset(&s_pending, 0, sizeof s_pending);
    s_prov_join = true;
    s_failures = 0;
    s_retry_at = 0;
    set_shown_ssid(s_cfg.sta.ssid);
    set_prov(NET_PROV_JOINING);
    esp_wifi_set_config(WIFI_IF_STA, &s_cfg);
    if (s_connected || s_connecting) {
        s_switching = true;
        s_switch_deadline = now_ms() + SWITCH_GUARD_MS;
        esp_wifi_disconnect();
    } else {
        connect_now();
    }
}

/* ======================= Mac 小服务 ======================= */

static void bridge_poll_beacon(void) {
    if (s_sock < 0) return;
    char buf[160];
    for (int i = 0; i < 4; i++) {
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        const int n = recvfrom(s_sock, buf, sizeof buf - 1, 0, (struct sockaddr *)&from, &flen);
        if (n <= 0) return;
        buf[n] = '\0';
        cJSON *j = cJSON_Parse(buf);
        const cJSON *svc = cJSON_GetObjectItemCaseSensitive(j, "svc");
        const cJSON *port = cJSON_GetObjectItemCaseSensitive(j, "port");
        if (cJSON_IsString(svc) && strcmp(svc->valuestring, "passport-bridge") == 0 && cJSON_IsNumber(port) &&
            port->valueint > 0 && port->valueint < 65536) {
            if (s_bridge_ip != from.sin_addr.s_addr || s_bridge_port != port->valueint) {
                ESP_LOGI(TAG, "找到 Mac 小服务 %s:%d", inet_ntoa(from.sin_addr), port->valueint);
            }
            s_bridge_ip = from.sin_addr.s_addr;
            s_bridge_port = (uint16_t)port->valueint;
            s_bridge_seen = now_ms();
        }
        cJSON_Delete(j);
    }
}

static double num_or(const cJSON *o, const char *key, double fallback) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}

static int16_t int16_of(const cJSON *v) {
    if (!cJSON_IsNumber(v)) return 0;
    const double d = v->valuedouble;
    return d < -999 ? -999 : d > 999 ? 999 : (int16_t)(d < 0 ? d - 0.5 : d + 0.5);
}

static void str_of(const cJSON *o, const char *key, char *dst, size_t size) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    info_copy_utf8(dst, size, cJSON_IsString(v) ? v->valuestring : "");
}

static bool arr_u64(const cJSON *a, int n, uint64_t *out) {
    if (cJSON_GetArraySize(a) != n) return false;
    for (int i = 0; i < n; i++) {
        const cJSON *v = cJSON_GetArrayItem(a, i);
        out[i] = cJSON_IsNumber(v) && v->valuedouble > 0 ? (uint64_t)v->valuedouble : 0;
    }
    return true;
}

// {"today_wday", "agents": [{"id", "name", "plan", "age_s", "win": [{"hours", "left", "reset_s"} | null x3],
//  "tok": [x3] | null, "days": [x7] | null, "cost": [x3] | null}]}
static bool parse_token(const cJSON *j, void *dst) {
    token_data_t *out = dst;
    const cJSON *agents = cJSON_GetObjectItemCaseSensitive(j, "agents");
    if (cJSON_GetArraySize(agents) == 0) return false;
    out->today_wday = (uint8_t)(((int)num_or(j, "today_wday", 0) % 7 + 7) % 7);
    const cJSON *a;
    cJSON_ArrayForEach(a, agents) {
        if (out->count >= TOKEN_AGENT_MAX) break;
        token_agent_t *t = &out->agents[out->count++];
        str_of(a, "id", t->id, sizeof t->id);
        str_of(a, "name", t->name, sizeof t->name);
        str_of(a, "plan", t->plan, sizeof t->plan);
        t->age_s = (int32_t)num_or(a, "age_s", -1);
        const cJSON *win = cJSON_GetObjectItemCaseSensitive(a, "win");
        const cJSON *cost = cJSON_GetObjectItemCaseSensitive(a, "cost");
        for (int i = 0; i < TOKEN_PERIODS; i++) {
            const cJSON *w = cJSON_GetArrayItem(win, i);
            token_quota_t *q = &t->quota[i];
            q->has = cJSON_IsObject(w);
            const double left = num_or(w, "left", -1);
            q->known = left >= 0;
            q->left = (uint8_t)(left < 0 ? 0 : left > 100 ? 100 : left);
            q->hours = (uint16_t)num_or(w, "hours", 0);
            q->reset_s = (int32_t)num_or(w, "reset_s", -1);
            const cJSON *c = cJSON_GetArrayItem(cost, i);
            t->cost[i] = cJSON_IsNumber(c) ? (float)c->valuedouble : -1;
        }
        t->has_cost = cJSON_IsArray(cost);
        t->has_tokens = arr_u64(cJSON_GetObjectItemCaseSensitive(a, "tok"), TOKEN_PERIODS, t->tokens) &&
                        arr_u64(cJSON_GetObjectItemCaseSensitive(a, "days"), TOKEN_DAYS, t->days);
    }
    return true;
}

// {"city", "now", "feel", "hi", "lo", "hum", "code", "hour0", "hours": [[code, temp] x6], "days": [[code, lo, hi] x3]}
static bool parse_weather(const cJSON *j, void *dst) {
    weather_data_t *out = dst;
    const cJSON *hours = cJSON_GetObjectItemCaseSensitive(j, "hours");
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(j, "days");
    if (cJSON_GetArraySize(hours) != WX_HOURS || cJSON_GetArraySize(days) != WX_DAYS) return false;
    str_of(j, "city", out->city, sizeof out->city);
    out->now = int16_of(cJSON_GetObjectItemCaseSensitive(j, "now"));
    out->feel = int16_of(cJSON_GetObjectItemCaseSensitive(j, "feel"));
    out->hi = int16_of(cJSON_GetObjectItemCaseSensitive(j, "hi"));
    out->lo = int16_of(cJSON_GetObjectItemCaseSensitive(j, "lo"));
    out->hum = int16_of(cJSON_GetObjectItemCaseSensitive(j, "hum"));
    out->code = int16_of(cJSON_GetObjectItemCaseSensitive(j, "code"));
    out->hour0 = (int8_t)(((int)num_or(j, "hour0", 0) % 24 + 24) % 24);
    for (int i = 0; i < WX_HOURS; i++) {
        const cJSON *h = cJSON_GetArrayItem(hours, i);
        out->hour_code[i] = int16_of(cJSON_GetArrayItem(h, 0));
        out->hour_temp[i] = int16_of(cJSON_GetArrayItem(h, 1));
    }
    for (int i = 0; i < WX_DAYS; i++) {
        const cJSON *d = cJSON_GetArrayItem(days, i);
        out->day_code[i] = int16_of(cJSON_GetArrayItem(d, 0));
        out->day_lo[i] = int16_of(cJSON_GetArrayItem(d, 1));
        out->day_hi[i] = int16_of(cJSON_GetArrayItem(d, 2));
    }
    return true;
}

// {"items": [{"id", "t", "due", "done"}]}
static bool parse_remind(const cJSON *j, void *dst) {
    remind_data_t *out = dst;
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(j, "items");
    if (!cJSON_IsArray(items)) return false;
    const cJSON *it;
    cJSON_ArrayForEach(it, items) {
        if (out->count >= REMIND_MAX) break;
        remind_item_t *r = &out->items[out->count++];
        str_of(it, "id", r->id, sizeof r->id);
        str_of(it, "t", r->title, sizeof r->title);
        str_of(it, "due", r->due, sizeof r->due);
        r->done = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "done"));
    }
    return true;
}

// {"now", "events": [{"s", "dur", "alarm" (null = 不提醒), "t", "loc"}]}
static bool parse_cal(const cJSON *j, void *dst) {
    cal_data_t *out = dst;
    const cJSON *events = cJSON_GetObjectItemCaseSensitive(j, "events");
    if (!cJSON_IsArray(events)) return false;
    out->server_now = (int64_t)num_or(j, "now", 0);
    const cJSON *e;
    cJSON_ArrayForEach(e, events) {
        if (out->count >= CAL_MAX) break;
        cal_event_t *c = &out->ev[out->count++];
        c->start = (int64_t)num_or(e, "s", 0);
        c->dur_min = (int32_t)num_or(e, "dur", 0);
        const cJSON *alarm = cJSON_GetObjectItemCaseSensitive(e, "alarm");
        c->alarm_min = cJSON_IsNumber(alarm) && alarm->valuedouble >= 0 ? (int32_t)alarm->valuedouble : CAL_NO_ALARM;
        str_of(e, "t", c->title, sizeof c->title);
        str_of(e, "loc", c->loc, sizeof c->loc);
    }
    return true;
}

// 阻塞请求（最多 HTTP_TIMEOUT_MS）：post_body 为 NULL 时 GET，否则 POST JSON。
// 返回 200 时的响应体（malloc，调用方 free），其余情况返回 NULL。
static char *http_request(const char *path, const char *post_body) {
    struct in_addr a = { .s_addr = s_bridge_ip };
    char url[80];
    snprintf(url, sizeof url, "http://%s:%u%s", inet_ntoa(a), (unsigned)s_bridge_port, path);
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .disable_auto_redirect = true,
        .method = post_body ? HTTP_METHOD_POST : HTTP_METHOD_GET,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    const int len = post_body ? (int)strlen(post_body) : 0;
    if (post_body) esp_http_client_set_header(c, "Content-Type", "application/json");
    char *body = NULL;
    if (esp_http_client_open(c, len) == ESP_OK && (!len || esp_http_client_write(c, post_body, len) == len)) {
        esp_http_client_fetch_headers(c);
        if (esp_http_client_get_status_code(c) == 200) {
            body = malloc(HTTP_BODY_MAX);
            int total = 0;
            while (body && total < HTTP_BODY_MAX - 1) {
                const int n = esp_http_client_read(c, body + total, HTTP_BODY_MAX - 1 - total);
                if (n <= 0) break;
                total += n;
            }
            if (body) body[total] = '\0';
            if (body && (total == 0 || !esp_http_client_is_complete_data_received(c))) {
                free(body);
                body = NULL;
            }
        }
    }
    esp_http_client_cleanup(c);
    return body;
}

static void res_fetch(net_res_t r) {
    res_t *res = &s_res[r];
    char *body = http_request(res->path, NULL);
    cJSON *j = body ? cJSON_Parse(body) : NULL;
    free(body);
    const cJSON *err = cJSON_GetObjectItemCaseSensitive(j, "error");
    const net_setup_t setup = cJSON_IsString(err) ? net_setup_parse(err->valuestring) : NET_SETUP_NONE;
    void *draft = calloc(1, res->size);   // 解析草稿放堆上，用完就还（省常驻内存）
    const bool ok = draft && j && !err && num_or(j, "v", 0) == 1 && res->parse(j, draft);
    cJSON_Delete(j);
    taskENTER_CRITICAL(&s_lock);
    if (ok) {
        memcpy(res->data, draft, res->size);
        res->has = true;
        res->ms = now_ms();
    }
    res->state = ok ? BRIDGE_OK : setup != NET_SETUP_NONE ? BRIDGE_SETUP : BRIDGE_FAILED;
    res->setup = setup;
    taskEXIT_CRITICAL(&s_lock);
    free(draft);
    if (!ok) ESP_LOGW(TAG, "%s 拉取失败%s", res->path, setup != NET_SETUP_NONE ? "（小服务缺设置）" : "");
}

static bool bridge_alive(void) {
    return s_connected && s_bridge_seen && now_ms() - s_bridge_seen < BRIDGE_STALE_MS;
}

// 把一条提醒的完成状态写回 Mac「提醒事项」（消息队列保证按按键顺序逐条同步）；
// 成功后改本地快照，失败则重新拉一次，界面回到真实状态。
static void remind_sync(const char *id, bool done) {
    bool ok = false;
    if (bridge_alive()) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", id);
        cJSON_AddBoolToObject(o, "done", done);
        char *req = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        char *body = req ? http_request("/v1/remind/done", req) : NULL;
        cJSON_free(req);
        cJSON *j = body ? cJSON_Parse(body) : NULL;
        free(body);
        ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "ok"));
        cJSON_Delete(j);
    }
    taskENTER_CRITICAL(&s_lock);
    if (ok) {   // 改快照并更新时刻，界面会重新拷一份（中途被旧数据覆盖过也能纠正）
        for (int i = 0; i < s_remind.count; i++) {
            if (strcmp(s_remind.items[i].id, id) == 0) s_remind.items[i].done = done;
        }
        s_res[NET_RES_REMIND].ms = now_ms();
    }
    s_sync_ok = ok;
    s_sync_seq++;
    taskEXIT_CRITICAL(&s_lock);
    if (!ok) {
        ESP_LOGW(TAG, "提醒同步失败");
        s_res[NET_RES_REMIND].pending = true;
        s_res[NET_RES_REMIND].deadline = now_ms() + BRIDGE_WAIT_MS;
    }
}

// 每轮最多做一个请求，保持 net 任务对 Wi-Fi / 配网消息的响应。
static void bridge_step(void) {
    bridge_poll_beacon();
    const int64_t now = now_ms();
    for (int r = 0; r < NET_RES_COUNT; r++) {
        res_t *res = &s_res[r];
        if (!res->pending) continue;
        if (s_ble_on) {   // 蓝牙配网还开着时内存只剩约 24 KB，HTTP 会失败：等它关掉再拉
            res->deadline = now + BRIDGE_WAIT_MS;
            continue;
        }
        if (bridge_alive()) {
            res->pending = false;
            res_fetch((net_res_t)r);
            return;
        }
        if (now >= res->deadline) {
            res->pending = false;
            set_res_state((net_res_t)r, BRIDGE_NOT_FOUND, NET_SETUP_NONE);
        }
    }
}

/* ======================= net 任务 ======================= */

static void handle(msg_t *m) {
    switch (m->type) {
    case MSG_PROV_START: prov_start(); break;
    case MSG_PROV_STOP: prov_stop(); break;
    case MSG_FORGET: forget_wifi(); break;
    case MSG_RETRY:
        s_failures = 0;
        s_retry_at = 0;
        if (!s_wifi_started) start_with_saved();
        else if (!s_connected && !s_connecting) connect_now();
        break;
    case MSG_FETCH:
        if (m->arg >= 0 && m->arg < NET_RES_COUNT) {
            s_res[m->arg].pending = true;
            s_res[m->arg].deadline = now_ms() + BRIDGE_WAIT_MS;
        }
        break;
    case MSG_REMIND_DONE: {
        char id[REMIND_ID_MAX];
        m->data[sizeof m->data - 1] = '\0';
        info_copy_utf8(id, sizeof id, (const char *)m->data);
        remind_sync(id, m->arg != 0);
        break;
    }
    case MSG_WIFI_START:
        if (has_ssid(&s_cfg) && !s_connecting && !s_connected) connect_now();
        break;
    case MSG_WIFI_DISCONNECTED: on_disconnected(m->arg); break;
    case MSG_GOT_IP: on_got_ip((uint32_t)m->arg); break;
    case MSG_SCAN_DONE: send_wifi_list(); break;
    case MSG_BLE_READY:
        log_heap("蓝牙就绪");
        if (get_prov() == NET_PROV_STARTING) set_prov(NET_PROV_WAITING);
        break;
    case MSG_BLE_CONNECT:
        s_ble_connected = true;
        if (get_prov() == NET_PROV_WAITING || get_prov() == NET_PROV_JOIN_FAILED) set_prov(NET_PROV_PHONE);
        break;
    case MSG_BLE_DISCONNECT:
        s_ble_connected = false;
        if (get_prov() == NET_PROV_PHONE) set_prov(NET_PROV_WAITING);
        break;
    case MSG_BLE_FAIL:
        if (s_ble_on) {
            ble_stop();
            set_prov(NET_PROV_ERROR);
        }
        break;
    case MSG_BLUFI_SSID:
        memset(&s_pending, 0, sizeof s_pending);
        memcpy(s_pending.sta.ssid, m->data, m->len);
        s_pending.sta.threshold.authmode = WIFI_AUTH_OPEN;
        break;
    case MSG_BLUFI_PASS:
        memset(s_pending.sta.password, 0, sizeof s_pending.sta.password);
        memcpy(s_pending.sta.password, m->data, m->len);
        break;
    case MSG_BLUFI_BSSID:
        memcpy(s_pending.sta.bssid, m->data, 6);
        s_pending.sta.bssid_set = true;
        break;
    case MSG_BLUFI_CONNECT: blufi_join(); break;
    case MSG_BLUFI_DISCONNECT_AP:
        if (s_wifi_started) esp_wifi_disconnect();   // 断开后按退避自动重连
        break;
    case MSG_BLUFI_STATUS:
        send_wifi_report(s_connected    ? ESP_BLUFI_STA_CONN_SUCCESS
                         : s_connecting ? ESP_BLUFI_STA_CONNECTING
                                        : ESP_BLUFI_STA_CONN_FAIL);
        break;
    case MSG_BLUFI_LIST: {
        wifi_scan_config_t scan = { 0 };
        if (!s_wifi_started || esp_wifi_scan_start(&scan, false) != ESP_OK) {
            esp_blufi_send_error_info(ESP_BLUFI_WIFI_SCAN_FAIL);
        }
        break;
    }
    }
    memset(m, 0, sizeof *m);  // 可能含密码
}

static void net_task(void *arg) {
    (void)arg;
    start_with_saved();
    msg_t m;
    for (;;) {
        if (xQueueReceive(s_q, &m, pdMS_TO_TICKS(LOOP_MS)) == pdTRUE) handle(&m);
        const int64_t now = now_ms();
        if (s_switching && now >= s_switch_deadline) {   // 没等到断开事件：直接连
            s_switching = false;
            s_connecting = false;
            connect_now();
        }
        if (s_retry_at && now >= s_retry_at && !s_connected && !s_connecting && !s_switching) {
            s_retry_at = 0;
            connect_now();
        }
        if (get_prov() == NET_PROV_DONE && now - s_prov_done_at >= PROV_LINGER_MS) prov_stop();
        if (get_prov() == NET_PROV_STARTING && now - s_prov_start_at >= PROV_START_MS) {
            ESP_LOGE(TAG, "蓝牙 %d 秒没就绪", PROV_START_MS / 1000);
            log_heap("蓝牙超时");
            ble_stop();
            set_prov(NET_PROV_ERROR);
        }
        bridge_step();
    }
}

/* ======================= 对外接口 ======================= */

void net_init(void) {
    setenv("TZ", TIMEZONE, 1);
    tzset();
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK) {
        err = esp_event_loop_create_default();
        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;   // 别处已经建过
    }
    if (err == ESP_OK) {
        s_q = xQueueCreate(QUEUE_DEPTH, sizeof(msg_t));
        if (!s_q || xTaskCreate(net_task, "net", TASK_STACK, NULL, TASK_PRIO, NULL) != pdPASS) err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "联网服务启动失败: %s", esp_err_to_name(err));
        if (s_q) {
            vQueueDelete(s_q);
            s_q = NULL;
        }
        set_wifi(NET_WIFI_OFF);
        return;
    }
    set_wifi(NET_WIFI_NO_CONFIG);   // net 任务马上按已保存的 Wi-Fi 改成「连接中」
}

net_status_t net_status(void) {
    taskENTER_CRITICAL(&s_lock);
    net_status_t st = s_status;
    taskEXIT_CRITICAL(&s_lock);
    st.time_valid = net_time_plausible((int64_t)time(NULL));
    return st;
}

void net_ssid(char *buf, size_t len) {
    if (!len) return;
    taskENTER_CRITICAL(&s_lock);
    strlcpy(buf, s_shown_ssid, len);
    taskEXIT_CRITICAL(&s_lock);
}

bool net_local_time(struct tm *out) {
    const time_t t = time(NULL);
    if (!net_time_plausible((int64_t)t)) return false;
    localtime_r(&t, out);
    return true;
}

void net_prov_start(void) { post(MSG_PROV_START, 0, NULL, 0); }
void net_prov_stop(void) { post(MSG_PROV_STOP, 0, NULL, 0); }
void net_forget_wifi(void) { post(MSG_FORGET, 0, NULL, 0); }
void net_retry(void) { post(MSG_RETRY, 0, NULL, 0); }

void net_fetch(net_res_t res) {
    if ((unsigned)res >= NET_RES_COUNT) return;
    if (!s_q) {
        set_res_state(res, BRIDGE_FAILED, NET_SETUP_NONE);
        return;
    }
    set_res_state(res, BRIDGE_BUSY, NET_SETUP_NONE);   // 界面马上显示「同步中」
    post(MSG_FETCH, res, NULL, 0);
}

bridge_state_t net_get(net_res_t res, void *out, size_t size, bool *has_data, int64_t *fetched_ms) {
    if ((unsigned)res >= NET_RES_COUNT || size != s_res[res].size) {
        *has_data = false;
        return BRIDGE_FAILED;
    }
    taskENTER_CRITICAL(&s_lock);
    const bridge_state_t st = s_res[res].state;
    *has_data = s_res[res].has;
    if (s_res[res].has) {
        memcpy(out, s_res[res].data, size);
        if (fetched_ms) *fetched_ms = s_res[res].ms;
    }
    taskEXIT_CRITICAL(&s_lock);
    return st;
}

bridge_state_t net_peek(net_res_t res, bool *has_data, int64_t *fetched_ms) {
    if ((unsigned)res >= NET_RES_COUNT) {
        *has_data = false;
        return BRIDGE_FAILED;
    }
    taskENTER_CRITICAL(&s_lock);
    const bridge_state_t st = s_res[res].state;
    *has_data = s_res[res].has;
    if (fetched_ms) *fetched_ms = s_res[res].ms;
    taskEXIT_CRITICAL(&s_lock);
    return st;
}

net_setup_t net_setup(net_res_t res) {
    if ((unsigned)res >= NET_RES_COUNT) return NET_SETUP_NONE;
    taskENTER_CRITICAL(&s_lock);
    const net_setup_t setup = s_res[res].setup;
    taskEXIT_CRITICAL(&s_lock);
    return setup;
}

void net_remind_done(const char *id, bool done) {
    char buf[REMIND_ID_MAX];
    const size_t n = info_copy_utf8(buf, sizeof buf, id);
    post(MSG_REMIND_DONE, done, buf, n + 1);
}

uint32_t net_remind_sync(bool *ok) {
    taskENTER_CRITICAL(&s_lock);
    const uint32_t seq = s_sync_seq;
    *ok = s_sync_ok;
    taskEXIT_CRITICAL(&s_lock);
    return seq;
}
