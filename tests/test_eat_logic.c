// tests/test_eat_logic.c —— host tests for main/eat_logic.c.
#include "eat_logic.h"

#include <stdio.h>
#include <stdlib.h>

static int s_failures;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                      \
        }                                                                      \
    } while (0)

// Two meals: 8 items and 4 items; item 3 is shared (like 烧烤 in 晚餐 and 夜宵).
static const uint8_t ITEMS[2][10] = { { 0, 1, 2, 3, 4, 5, 6, 7 }, { 3, 8, 9, 10 } };
static const uint8_t COUNT[2] = { 8, 4 };
static const eat_menu_t MENU = { ITEMS, COUNT, 2 };

static uint32_t s_script[16];
static int s_script_len, s_script_pos;
static uint32_t scripted(uint32_t n) {
    const uint32_t v = s_script_pos < s_script_len ? s_script[s_script_pos++] : 0;
    return v % n;
}
static void script(int len, const uint32_t *v) {
    for (int i = 0; i < len; i++) s_script[i] = v[i];
    s_script_len = len;
    s_script_pos = 0;
}

static int spin_to_end(eat_state_t *st, int64_t t0, int *ticks) {
    *ticks = 0;
    for (int64_t t = t0; t <= t0 + EAT_SPIN_MS; t += 16) {
        const eat_update_t u = eat_update(st, t);
        *ticks += u.ticks;
        if (u.done) return 1;
    }
    const eat_update_t u = eat_update(st, t0 + EAT_SPIN_MS);
    *ticks += u.ticks;
    return u.done;
}

int main(void) {
    eat_state_t st;
    eat_init(&st, &MENU, 0);
    CHECK(st.phase == EAT_IDLE && eat_row(&st, 0).item == 0 && eat_row(&st, 0).big);
    CHECK(eat_row(&st, -1).item == 7 && eat_row(&st, -1).tone == 1 && eat_row(&st, 2).tone == 2);
    CHECK(eat_row(&st, 1).y == 200 && eat_row(&st, -3).y == 40);

    // Spin lands exactly on the scripted target after 3 full turns plus the offset.
    script(1, (const uint32_t[]){ 5 });
    CHECK(eat_key(&st, LAUNCHER_IN_OK, 1000, scripted) == EAT_EV_SPIN && st.phase == EAT_SPIN);
    CHECK(st.dist == 8 * 3 + 5);
    CHECK(eat_key(&st, LAUNCHER_IN_DOWN, 1100, scripted) == EAT_EV_NONE);  // locked while spinning
    int ticks;
    CHECK(spin_to_end(&st, 1000, &ticks));
    CHECK(st.phase == EAT_DONE && eat_result(&st) == 5 && ticks == 29 && st.recent[0] == 5);
    CHECK(eat_row(&st, 0).item == 5 && eat_row(&st, 0).y == EAT_CENTER_Y);

    // A recent result is skipped while the meal has more than 4 items.
    script(3, (const uint32_t[]){ 5, 5, 2 });
    eat_key(&st, LAUNCHER_IN_OK, 5000, scripted);
    spin_to_end(&st, 5000, &ticks);
    CHECK(eat_result(&st) == 2 && st.recent[0] == 2 && st.recent[1] == 5);

    // Switching meals resets the wheel; with <= 4 items repeats are allowed.
    CHECK(eat_key(&st, LAUNCHER_IN_DOWN, 9000, scripted) == EAT_EV_MEAL && st.meal == 1 && st.pos == 0);
    CHECK(st.phase == EAT_IDLE);
    script(1, (const uint32_t[]){ 0 });  // item 3 is not recent here; pick it, then pick it again
    eat_key(&st, LAUNCHER_IN_OK, 9000, scripted);
    spin_to_end(&st, 9000, &ticks);
    CHECK(eat_result(&st) == 3 && st.dist == 12);
    script(1, (const uint32_t[]){ 0 });
    eat_key(&st, LAUNCHER_IN_OK, 12000, scripted);
    spin_to_end(&st, 12000, &ticks);
    CHECK(eat_result(&st) == 3 && st.recent[0] == 3 && st.recent[1] == 3);
    CHECK(eat_key(&st, LAUNCHER_IN_UP, 15000, scripted) == EAT_EV_MEAL && st.meal == 0);
    CHECK(eat_key(&st, LAUNCHER_IN_UP, 15000, scripted) == EAT_EV_MEAL && st.meal == 1);  // wraps

    // A random source stuck on recent items cannot hang the spin.
    eat_init(&st, &MENU, 0);
    st.recent[0] = 0;
    script(0, NULL);  // always returns 0 → always the recent item
    CHECK(eat_key(&st, LAUNCHER_IN_OK, 0, scripted) == EAT_EV_SPIN);

    if (s_failures) {
        fprintf(stderr, "test_eat_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_eat_logic: OK");
    return EXIT_SUCCESS;
}
