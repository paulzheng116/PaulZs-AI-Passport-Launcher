// main/fish_logic.c —— 见 fish_logic.h。
#include "fish_logic.h"

#include <string.h>

void fish_init(fish_state_t *st, uint32_t saved_total) {
    memset(st, 0, sizeof(*st));
    st->total = saved_total;
    st->last_hit_ms = INT64_MIN / 2;
}

void fish_knock(fish_state_t *st, int64_t now_ms) {
    st->combo = now_ms - st->last_hit_ms < FISH_COMBO_GAP_MS ? st->combo + 1 : 1;
    st->last_hit_ms = now_ms;
    if (st->session < UINT32_MAX) st->session++;
    if (st->total < UINT32_MAX) st->total++;
    st->dirty = true;
}

void fish_toggle_view(fish_state_t *st) {
    st->view = st->view == FISH_VIEW_SESSION ? FISH_VIEW_TOTAL : FISH_VIEW_SESSION;
}

uint32_t fish_shown_count(const fish_state_t *st) {
    return st->view == FISH_VIEW_SESSION ? st->session : st->total;
}

bool fish_combo_visible(const fish_state_t *st, int64_t now_ms) {
    return st->combo >= FISH_COMBO_SHOW_MIN && now_ms - st->last_hit_ms <= FISH_COMBO_GAP_MS;
}

size_t fish_format_count(uint32_t n, char *buf, size_t len) {
    if (len == 0) return 0;
    if (n > FISH_DISPLAY_MAX) n = FISH_DISPLAY_MAX;
    char digits[11];
    size_t nd = 0;
    do {
        digits[nd++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    size_t out = 0;
    for (size_t i = nd; i-- > 0;) {
        if (out + 1 >= len) break;
        buf[out++] = digits[i];
        if (i > 0 && i % 3 == 0 && out + 1 < len) buf[out++] = ',';
    }
    buf[out] = '\0';
    return out;
}
