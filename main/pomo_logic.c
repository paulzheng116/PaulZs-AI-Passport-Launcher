// main/pomo_logic.c —— 见 pomo_logic.h。
#include "pomo_logic.h"

#include <math.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const int LENGTHS[] = { 15, 25, 45, 60 };
#define LENGTH_COUNT ((int)(sizeof(LENGTHS) / sizeof(LENGTHS[0])))

void pomo_init(pomo_state_t *st, int len_min) {
    st->mode = POMO_FOCUS;
    st->len_min = pomo_step_length(len_min, 0);
    st->run = false;
    st->left_ms = (int64_t)st->len_min * 60000;
    st->end_ms = 0;
    st->done = 0;
}

int pomo_step_length(int len_min, int dir) {
    int i = 0;
    while (i < LENGTH_COUNT && LENGTHS[i] != len_min) i++;
    if (i == LENGTH_COUNT) i = 1;  // 不认识的值回到默认 25
    i += dir > 0 ? 1 : dir < 0 ? -1 : 0;
    if (i < 0) i = 0;
    if (i >= LENGTH_COUNT) i = LENGTH_COUNT - 1;
    return LENGTHS[i];
}

int64_t pomo_full_ms(const pomo_state_t *st) {
    return (int64_t)(st->mode == POMO_FOCUS ? st->len_min : POMO_BREAK_MIN) * 60000;
}

int64_t pomo_left_ms(const pomo_state_t *st, int64_t now_ms) {
    if (!st->run) return st->left_ms;
    const int64_t left = st->end_ms - now_ms;
    return left > 0 ? left : 0;
}

bool pomo_fresh(const pomo_state_t *st, int64_t now_ms) {
    return !st->run && pomo_left_ms(st, now_ms) >= pomo_full_ms(st);
}

pomo_event_t pomo_key(pomo_state_t *st, launcher_input_t in, int64_t now_ms) {
    const bool focus = st->mode == POMO_FOCUS;
    const bool fresh = pomo_fresh(st, now_ms);
    if (in == LAUNCHER_IN_OK) {
        if (st->run) {
            st->left_ms = pomo_left_ms(st, now_ms);
            st->run = false;
            return POMO_EV_PAUSE;
        }
        st->end_ms = now_ms + st->left_ms;
        st->run = true;
        return POMO_EV_START;
    }
    if (in != LAUNCHER_IN_UP && in != LAUNCHER_IN_DOWN) return POMO_EV_NONE;
    if (fresh && focus) {
        // 已到两端时时长不变，但同模拟页一样仍算一次调节（会响一声）。
        const int len = pomo_step_length(st->len_min, in == LAUNCHER_IN_UP ? 1 : -1);
        st->len_min = len;
        st->left_ms = (int64_t)len * 60000;
        return POMO_EV_LENGTH;
    }
    if (!st->run && !fresh && in == LAUNCHER_IN_DOWN) {
        st->mode = POMO_FOCUS;
        st->left_ms = (int64_t)st->len_min * 60000;
        return POMO_EV_GIVE_UP;
    }
    return POMO_EV_NONE;
}

pomo_event_t pomo_tick(pomo_state_t *st, int64_t now_ms) {
    if (!st->run || now_ms < st->end_ms) return POMO_EV_NONE;
    st->run = false;
    if (st->mode == POMO_FOCUS) {
        st->done++;
        st->mode = POMO_BREAK;
        st->left_ms = (int64_t)POMO_BREAK_MIN * 60000;
        return POMO_EV_FOCUS_DONE;
    }
    st->mode = POMO_FOCUS;
    st->left_ms = (int64_t)st->len_min * 60000;
    return POMO_EV_BREAK_DONE;
}

int pomo_display_seconds(int64_t left_ms) {
    if (left_ms <= 0) return 0;
    return (int)((left_ms + 999) / 1000);
}

void pomo_format_mmss(int seconds, char *buf, size_t len) {
    if (seconds < 0) seconds = 0;
    int m = seconds / 60;
    if (m > 99) m = 99;
    snprintf(buf, len, "%02d:%02d", m, seconds % 60);
}

size_t pomo_ring_build(pomo_ring_cell_t *cells, size_t max) {
    size_t n = 0;
    for (int gy = POMO_RING_GY0; gy < POMO_RING_GY0 + POMO_RING_GRID; gy++) {
        for (int gx = POMO_RING_GX0; gx < POMO_RING_GX0 + POMO_RING_GRID; gx++) {
            const double dx = gx * 4 + 2 - POMO_RING_CX, dy = gy * 4 + 2 - POMO_RING_CY;
            const double d = hypot(dx, dy);
            if (d < POMO_RING_RIN || d > POMO_RING_ROUT) continue;
            double a = atan2(dx, -dy);
            if (a < 0) a += 2 * M_PI;
            if (n < max) {
                cells[n].gx = (uint8_t)gx;
                cells[n].gy = (uint8_t)gy;
                cells[n].angle = (uint16_t)lround(a / (2 * M_PI) * 65535.0);
            }
            n++;
        }
    }
    return n < max ? n : max;
}

uint16_t pomo_ring_frac(int64_t left_ms, int64_t full_ms) {
    if (full_ms <= 0 || left_ms <= 0) return 0;
    if (left_ms >= full_ms) return 65535;
    return (uint16_t)(left_ms * 65535 / full_ms);
}
