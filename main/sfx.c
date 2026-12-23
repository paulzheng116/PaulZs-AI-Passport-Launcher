// main/sfx.c —— 见 sfx.h。
#include "sfx.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sfx";

#define CHUNK       SFX_RESYNC  // 16 ms @ 16 kHz：两块之间检查是否有新音效
// 最多比估算的播放位置超前写 2 块：I2S DMA 本身能缓冲 90 ms，全写满的话连敲时新音效
// 要等旧的放完才响；限住超前量，打断就只滞后几十毫秒。
#define AHEAD       (2 * CHUNK)

static TaskHandle_t s_task;
static volatile uint8_t s_volume = 70;

static void sfx_task(void *arg) {
    (void)arg;
    static int16_t chunk[CHUNK];
    uint32_t id, next;
    int applied = -1;
    for (;;) {
        xTaskNotifyWait(0, UINT32_MAX, &id, portMAX_DELAY);
        const uint8_t volume = s_volume;
        if (volume == 0) continue;
        if (volume != applied) {
            bsp_audio_set_volume(volume);
            applied = volume;
        }
        const int64_t t0 = esp_timer_get_time();
        int64_t written = 0;  // 这一串连续播放里已写出的采样数
        size_t pos = 0;
        while (id < SFX_COUNT && pos < sfx_length((sfx_id_t)id)) {
            const int64_t played = (esp_timer_get_time() - t0) * SFX_RATE / 1000000;
            const int64_t ahead = written - played;
            if (ahead > AHEAD) {
                // 超前太多：等到播放追上来，期间来了新音效就立刻换。
                TickType_t wait = pdMS_TO_TICKS((ahead - AHEAD) * 1000 / SFX_RATE);
                if (wait == 0) wait = 1;
                if (xTaskNotifyWait(0, UINT32_MAX, &next, wait) == pdTRUE) {
                    id = next;
                    pos = 0;
                }
                continue;
            }
            sfx_render((sfx_id_t)id, pos, chunk, CHUNK);
            bsp_audio_write(chunk, sizeof(chunk));
            pos += CHUNK;
            written += CHUNK;
            if (xTaskNotifyWait(0, UINT32_MAX, &next, 0) == pdTRUE) {
                id = next;
                pos = 0;
            }
        }
    }
}

esp_err_t sfx_init(void) {
    esp_err_t err = bsp_audio_init();
    if (err == ESP_OK) err = bsp_audio_set_format(SFX_RATE, 16, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "音频不可用,静音运行: %s", esp_err_to_name(err));
        return err;
    }
    if (xTaskCreate(sfx_task, "sfx", 3072, NULL, 6, &s_task) != pdPASS) {
        s_task = NULL;
        ESP_LOGW(TAG, "音频任务创建失败,静音运行");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void sfx_set_volume(uint8_t percent) {
    s_volume = percent;
}

void sfx_play(sfx_id_t id) {
    if (s_task) xTaskNotify(s_task, (uint32_t)id, eSetValueWithOverwrite);
}
