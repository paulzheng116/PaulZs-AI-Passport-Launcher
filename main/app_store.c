// main/app_store.c —— 见 app_store.h。
#include "app_store.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "store";
static const char *NS = "launcher";
static bool s_ready;

bool app_store_init(void) {
    const esp_err_t err = nvs_flash_init();
    s_ready = err == ESP_OK;
    if (!s_ready) ESP_LOGW(TAG, "NVS 不可用(%s),数据只在本次开机内有效", esp_err_to_name(err));
    return s_ready;
}

uint32_t app_store_get_u32(const char *key, uint32_t fallback) {
    if (!s_ready) return fallback;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return fallback;
    uint32_t v = fallback;
    if (nvs_get_u32(h, key, &v) != ESP_OK) v = fallback;
    nvs_close(h);
    return v;
}

bool app_store_set_u32(const char *key, uint32_t value) {
    if (!s_ready) return false;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u32(h, key, value);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "写入 %s 失败: %s", key, esp_err_to_name(err));
    return err == ESP_OK;
}

bool app_store_get_str(const char *key, char *buf, size_t len) {
    if (len == 0) return false;
    buf[0] = '\0';
    if (!s_ready) return false;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t n = len;
    const esp_err_t err = nvs_get_str(h, key, buf, &n);
    nvs_close(h);
    if (err != ESP_OK) buf[0] = '\0';
    return err == ESP_OK;
}

bool app_store_set_str(const char *key, const char *value) {
    if (!s_ready) return false;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_str(h, key, value);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "写入 %s 失败: %s", key, esp_err_to_name(err));  // 不打印值
    return err == ESP_OK;
}

bool app_store_erase(const char *key) {
    if (!s_ready) return false;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_key(h, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "删除 %s 失败: %s", key, esp_err_to_name(err));
    return err == ESP_OK;
}
