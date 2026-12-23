// main/main.c —— AI Passport Launcher：首页（像素太阳 + GitHub 二维码）→ 应用列表 → 应用页。
//
// 按键与换屏规则见 launcher_nav.h；界面见 launcher.c / app_*.c。按键回调只入队，导航和
// LVGL 操作都在 launcher_input 任务里完成（持 bsp_lvgl_lock()）；写 flash（累计功德、设置）也在
// 这个任务里、锁外进行；音效在独立音频任务里合成播放。
#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "bsp_battery.h"
#include "bsp_pins.h"      // 错误日志里要打印 BSP_LCD_* 引脚号
#include "app_page.h"
#include "app_store.h"
#include "key_guard.h"
#include "launcher.h"
#include "launcher_assets.h"
#include "launcher_nav.h"
#include "net.h"
#include "sfx.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "launcher";

#define INPUT_QUEUE_DEPTH 8
#define SAVE_AFTER_MS     1000          // 按键停下多久后写 flash
#define LVGL_LOCK_MS      2000
#define KEY_FISH_TOTAL    "fish_total"
#define KEY_BRIGHT        "bright"
#define KEY_VOLUME        "volume"

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static QueueHandle_t s_input_queue;
static TaskHandle_t s_input_task;
static volatile bool s_input_ready;
static launcher_nav_t s_nav;
static launcher_keymap_t s_keymap;

static launcher_key_t to_key(bsp_btn_t btn) {
    switch (btn) {
    case BSP_BTN_UP:   return LAUNCHER_KEY_UP;
    case BSP_BTN_DOWN: return LAUNCHER_KEY_DOWN;
    default:           return LAUNCHER_KEY_OK;
    }
}

static launcher_key_ev_t to_key_ev(bsp_btn_ev_t ev) {
    switch (ev) {
    case BSP_BTN_PRESS:   return LAUNCHER_EV_PRESS;
    case BSP_BTN_LONG:    return LAUNCHER_EV_LONG;
    case BSP_BTN_RELEASE: return LAUNCHER_EV_RELEASE;
    default:              return LAUNCHER_EV_OTHER;
    }
}

static void apply(launcher_step_t step) {
    if (step.effect == LAUNCHER_FX_NONE) return;
    if (!bsp_lvgl_lock(LVGL_LOCK_MS)) {
        ESP_LOGE(TAG, "LVGL 锁超时，本次界面更新丢弃");
        return;
    }
    launcher_ui_apply(&s_nav, step);
    bsp_lvgl_unlock();
}

static void play_step_sound(launcher_step_t step) {
    static const sfx_id_t MAP[] = {
        [LAUNCHER_SND_MOVE] = SFX_MOVE, [LAUNCHER_SND_OK] = SFX_OK, [LAUNCHER_SND_BACK] = SFX_BACK,
    };
    const launcher_sound_t snd = launcher_step_sound(&s_nav, step);
    if (snd != LAUNCHER_SND_NONE) sfx_play(MAP[snd]);
}

// 按键停下 1 s 后把有变化的累计功德和设置写进 NVS：连按时不反复写 flash，最多丢最后一串。
static void save_dirty(void) {
    uint32_t total = 0, bright = 0, volume = 0;
    if (!bsp_lvgl_lock(LVGL_LOCK_MS)) return;
    const bool fish = app_fish_take_dirty(&total);
    const bool settings = app_settings_take_dirty(&bright, &volume);
    bsp_lvgl_unlock();
    if (fish) app_store_set_u32(KEY_FISH_TOTAL, total);
    if (settings) {
        app_store_set_u32(KEY_BRIGHT, bright);
        app_store_set_u32(KEY_VOLUME, volume);
    }
}

// 长按返回：应用页里还有下一层（如日历详情）时先回那一层。
static bool page_back(void) {
    if (!bsp_lvgl_lock(LVGL_LOCK_MS)) return false;
    const bool handled = launcher_ui_page_back(&s_nav);
    bsp_lvgl_unlock();
    return handled;
}

static void input_task(void *arg) {
    (void)arg;
    input_event_t input;
    for (;;) {
        if (xQueueReceive(s_input_queue, &input, pdMS_TO_TICKS(SAVE_AFTER_MS)) == pdTRUE) {
            const bool instant = launcher_ui_instant_ok(&s_nav);
            const launcher_input_t in =
                launcher_keymap_feed(&s_keymap, to_key(input.btn), to_key_ev(input.event), instant);
            if (in == LAUNCHER_IN_BACK && page_back()) {
                sfx_play(SFX_BACK);
                continue;
            }
            const launcher_step_t step = launcher_nav_input(&s_nav, in);
            play_step_sound(step);
            apply(step);
        } else {
            save_dirty();
        }
    }
}

static esp_err_t input_dispatch_init(void) {
    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (!s_input_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(input_task, "launcher_input", 4096, NULL, 5, &s_input_task) != pdPASS) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void input_dispatch_deinit(void) {
    s_input_ready = false;
    if (s_input_task) {
        vTaskDelete(s_input_task);
        s_input_task = NULL;
    }
    if (s_input_queue) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
    }
}

// Waking from deep sleep by key reboots the chip while that key is still held: the
// button component starts a few hundred milliseconds later, registers a press that
// is already down, and grades it a long press once it has been down for its
// threshold (500 ms here), so an unintended action fires almost immediately. Drop
// key actions until that press comes up; the deadline is only a safety net so a
// stuck key cannot leave the pad dead. The state machine lives in key_guard.h so it
// can be unit-tested without the rest of the app.
#define KEY_GUARD_MAX_US (10LL * 1000 * 1000)
static key_guard_t s_key_guard;

// button callbacks run on the shared esp_timer task; enqueue only and return immediately.
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user) {
    (void)user;
    // Consume the guard before the readiness check: a release can arrive after the
    // post-init voltage sample but before input dispatch is ready, and dropping it
    // here would leave the guard armed to swallow the next real press.
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "唤醒键已松手,按键恢复响应");
        }
        return;
    }
    if (!s_input_ready || !s_input_queue) return;
    const input_event_t input = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &input, 0);
}

void app_main(void) {
    ESP_LOGI(TAG, "AI Passport Launcher 启动");
    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
        ESP_LOGI(TAG, "按键唤醒:先屏蔽按键动作,直到那颗键松手");
    }

    bsp_i2c_init();
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "显示/LVGL 初始化失败。检查 SPI 接线(MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    // 没有存储不影响使用：累计功德和设置只在本次开机内有效。先读设置再开背光，免得开机先闪一下最亮。
    const bool store_ok = app_store_init();
    app_settings_restore(app_store_get_u32(KEY_BRIGHT, UINT32_MAX), app_store_get_u32(KEY_VOLUME, UINT32_MAX));

    const bool battery_ok = bsp_battery_init() == ESP_OK;
    if (!battery_ok) ESP_LOGW(TAG, "电量计不可用,右上角显示灰色电池框");

    (void)sfx_init();   // 没有声音不影响使用：静音运行
    app_fish_restore(app_store_get_u32(KEY_FISH_TOTAL, 0));
    net_init();   // 有已保存的 Wi-Fi 就在后台连；联网失败不影响离线应用

    launcher_nav_init(&s_nav, LAUNCHER_APP_COUNT);
    if (!bsp_lvgl_lock(LVGL_LOCK_MS)) {
        ESP_LOGE(TAG, "LVGL 锁超时,无法创建界面");
        return;
    }
    launcher_ui_create(battery_ok);
    bsp_lvgl_unlock();

    esp_err_t err = input_dispatch_init();
    if (err == ESP_OK) err = bsp_button_init(on_key, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "按键初始化失败: %s", esp_err_to_name(err));
        input_dispatch_deinit();
        return;
    }
    if (s_key_guard.armed) {
        // 若唤醒键在按键驱动启动前就已松手,组件不会产生 release 事件,守卫会一直
        // 拦到兜底。初始化完成后按真实电压同步一次:已松手立即撤防。
        const bool released = bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN;
        key_guard_sync_released(&s_key_guard, released);
    }
    s_input_ready = true;
    ESP_LOGI(TAG, "就绪: battery=%d store=%d free_heap=%u", battery_ok, store_ok,
             (unsigned)esp_get_free_heap_size());
}
