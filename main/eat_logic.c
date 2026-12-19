// main/eat_logic.c —— 见 eat_logic.h。
#include "eat_logic.h"

#include <math.h>

static int wrap(int v, int n) {
    return ((v % n) + n) % n;
}

static int count_of(const eat_state_t *st) {
    return st->menu->count[st->meal];
}

void eat_init(eat_state_t *st, const eat_menu_t *menu, int meal) {
    st->menu = menu;
    st->meal = wrap(meal, menu->meals);
    st->phase = EAT_IDLE;
    st->pos = 0;
    st->from = st->dist = 0;
    st->t0 = 0;
    st->last_tick = 0;
    for (int i = 0; i < EAT_RECENT; i++) st->recent[i] = -1;
}

static bool is_recent(const eat_state_t *st, int item) {
    for (int i = 0; i < EAT_RECENT; i++) {
        if (st->recent[i] == item) return true;
    }
    return false;
}

eat_event_t eat_key(eat_state_t *st, launcher_input_t in, int64_t now_ms, uint32_t (*rand_below)(uint32_t n)) {
    if (st->phase == EAT_SPIN) return EAT_EV_NONE;
    if (in == LAUNCHER_IN_UP || in == LAUNCHER_IN_DOWN) {
        st->meal = wrap(st->meal + (in == LAUNCHER_IN_UP ? -1 : 1), st->menu->meals);
        st->phase = EAT_IDLE;
        st->pos = 0;
        return EAT_EV_MEAL;
    }
    if (in != LAUNCHER_IN_OK) return EAT_EV_NONE;
    const int n = count_of(st);
    const uint8_t *items = st->menu->items[st->meal];
    int target;
    int guard = 64;  // 模拟页是无界的 do/while；这里给个上限，随机数再差也不会卡死
    do {
        target = (int)rand_below((uint32_t)n);
    } while (n > 4 && is_recent(st, items[target]) && --guard > 0);
    const int cur = wrap((int)lround(st->pos), n);
    st->from = (int)lround(st->pos);
    st->dist = n * 3 + wrap(target - cur, n);
    st->t0 = now_ms;
    st->phase = EAT_SPIN;
    st->last_tick = st->from;
    return EAT_EV_SPIN;
}

eat_update_t eat_update(eat_state_t *st, int64_t now_ms) {
    eat_update_t out = { 0, false };
    if (st->phase != EAT_SPIN) return out;
    double p = (double)(now_ms - st->t0) / EAT_SPIN_MS;
    if (p > 1) p = 1;
    if (p < 0) p = 0;
    const double e = 1 - pow(1 - p, 3);
    st->pos = st->from + st->dist * e;
    const int tick = (int)floor(st->pos);
    if (tick != st->last_tick) {
        out.ticks = tick - st->last_tick;
        st->last_tick = tick;
    }
    if (p >= 1) {
        st->phase = EAT_DONE;
        const int r = eat_result(st);
        for (int i = EAT_RECENT - 1; i > 0; i--) st->recent[i] = st->recent[i - 1];
        st->recent[0] = r;
        out.done = true;
    }
    return out;
}

int eat_result(const eat_state_t *st) {
    return st->menu->items[st->meal][wrap((int)lround(st->pos), count_of(st))];
}

eat_row_t eat_row(const eat_state_t *st, int k) {
    const int n = count_of(st);
    const double base = floor(st->pos), frac = st->pos - base;
    const double y = EAT_CENTER_Y + (k - frac) * EAT_ROW_H;
    const double d = fabs(y - EAT_CENTER_Y) / EAT_ROW_H;
    eat_row_t r;
    r.item = st->menu->items[st->meal][wrap((int)base + k, n)];
    r.y = (int)floor(y + 0.5);
    r.big = d < .5;
    r.tone = r.big ? 0 : d < 1.5 ? 1 : 2;
    return r;
}
