// main/settings_logic.c —— 见 settings_logic.h。
#include "settings_logic.h"

static int min_of(setting_id_t id) {
    return id == SETTING_BRIGHT ? SETTINGS_BRIGHT_MIN : 0;
}

uint8_t settings_default(setting_id_t id) {
    return id == SETTING_BRIGHT ? SETTINGS_BRIGHT_DEF : SETTINGS_VOLUME_DEF;
}

uint8_t settings_from_store(setting_id_t id, uint32_t stored) {
    if (stored > 100 || stored % SETTINGS_STEP || (int)stored < min_of(id)) return settings_default(id);
    return (uint8_t)stored;
}

bool settings_adjust(settings_t *s, setting_id_t id, int dir) {
    const int v = s->value[id] + (dir > 0 ? SETTINGS_STEP : -SETTINGS_STEP);
    if (v > 100 || v < min_of(id)) return false;
    s->value[id] = (uint8_t)v;
    return true;
}

int settings_bars(uint8_t value) {
    return value / SETTINGS_STEP;
}
