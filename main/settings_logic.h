// main/settings_logic.h —— 设置页的纯逻辑（host 可测）：亮度、音量的档位、加减和从存储恢复。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_STEP        10
#define SETTINGS_BRIGHT_MIN  10    // 最低一档也要看得见，不能调到全黑
#define SETTINGS_BRIGHT_DEF  100
#define SETTINGS_VOLUME_DEF  70

typedef enum { SETTING_BRIGHT = 0, SETTING_VOLUME, SETTING_COUNT } setting_id_t;

typedef struct {
    uint8_t value[SETTING_COUNT];   // 百分比，都是 SETTINGS_STEP 的整数倍；音量 0 = 静音
} settings_t;

uint8_t settings_default(setting_id_t id);
// 存储里的值 → 有效档位；超范围或不是整档（没存过、数据坏了）时用默认值。
uint8_t settings_from_store(setting_id_t id, uint32_t stored);
// dir > 0 加一档，< 0 减一档；到头返回 false，值不变。
bool settings_adjust(settings_t *s, setting_id_t id, int dir);
// 亮着几格（共 10 格）。
int settings_bars(uint8_t value);
