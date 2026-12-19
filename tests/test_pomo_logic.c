// tests/test_pomo_logic.c —— host tests for main/pomo_logic.c.
#include "pomo_logic.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                      \
        }                                                                      \
    } while (0)

#define MIN(m) ((int64_t)(m) * 60000)

static void test_focus_break_cycle(void) {
    pomo_state_t st;
    pomo_init(&st, 25);
    CHECK(pomo_fresh(&st, 0) && st.mode == POMO_FOCUS && pomo_left_ms(&st, 0) == MIN(25));
    CHECK(pomo_key(&st, LAUNCHER_IN_OK, 1000) == POMO_EV_START && st.run);
    CHECK(pomo_left_ms(&st, 1000 + MIN(10)) == MIN(15));
    CHECK(pomo_tick(&st, 1000 + MIN(25) - 1) == POMO_EV_NONE);
    CHECK(pomo_tick(&st, 1000 + MIN(25)) == POMO_EV_FOCUS_DONE);
    CHECK(!st.run && st.mode == POMO_BREAK && st.done == 1 && pomo_fresh(&st, 0));
    CHECK(pomo_left_ms(&st, 0) == MIN(5));
    // Up/down do nothing on a fresh break.
    CHECK(pomo_key(&st, LAUNCHER_IN_UP, 0) == POMO_EV_NONE && pomo_key(&st, LAUNCHER_IN_DOWN, 0) == POMO_EV_NONE);
    CHECK(pomo_key(&st, LAUNCHER_IN_OK, 0) == POMO_EV_START);
    CHECK(pomo_tick(&st, MIN(5)) == POMO_EV_BREAK_DONE);
    CHECK(st.mode == POMO_FOCUS && st.done == 1 && pomo_left_ms(&st, 0) == MIN(25));
}

static void test_pause_resume_give_up(void) {
    pomo_state_t st;
    pomo_init(&st, 25);
    pomo_key(&st, LAUNCHER_IN_OK, 0);
    CHECK(pomo_key(&st, LAUNCHER_IN_OK, 61500) == POMO_EV_PAUSE && !st.run);
    CHECK(pomo_left_ms(&st, 999999) == MIN(25) - 61500);  // frozen while paused
    CHECK(!pomo_fresh(&st, 0));
    CHECK(pomo_key(&st, LAUNCHER_IN_UP, 0) == POMO_EV_NONE);  // length is locked once started
    CHECK(pomo_key(&st, LAUNCHER_IN_OK, 100000) == POMO_EV_START);
    CHECK(pomo_left_ms(&st, 100000) == MIN(25) - 61500);
    CHECK(pomo_key(&st, LAUNCHER_IN_DOWN, 100000) == POMO_EV_NONE);  // no give-up while running
    pomo_key(&st, LAUNCHER_IN_OK, 160000);
    CHECK(pomo_key(&st, LAUNCHER_IN_DOWN, 160000) == POMO_EV_GIVE_UP);
    CHECK(pomo_fresh(&st, 0) && st.mode == POMO_FOCUS && st.done == 0);
}

static void test_lengths(void) {
    pomo_state_t st;
    pomo_init(&st, 25);
    CHECK(pomo_key(&st, LAUNCHER_IN_UP, 0) == POMO_EV_LENGTH && st.len_min == 45);
    CHECK(pomo_key(&st, LAUNCHER_IN_UP, 0) == POMO_EV_LENGTH && st.len_min == 60);
    CHECK(pomo_key(&st, LAUNCHER_IN_UP, 0) == POMO_EV_LENGTH && st.len_min == 60);  // clamped, still a "move"
    CHECK(pomo_left_ms(&st, 0) == MIN(60));
    for (int i = 0; i < 5; i++) pomo_key(&st, LAUNCHER_IN_DOWN, 0);
    CHECK(st.len_min == 15 && pomo_fresh(&st, 0));
    pomo_init(&st, 7);  // unknown saved value falls back to the default
    CHECK(st.len_min == 25);
}

static void test_display(void) {
    char buf[8];
    CHECK(pomo_display_seconds(MIN(25)) == 1500);
    CHECK(pomo_display_seconds(1) == 1 && pomo_display_seconds(1000) == 1 && pomo_display_seconds(1001) == 2);
    CHECK(pomo_display_seconds(0) == 0);
    pomo_format_mmss(1500, buf, sizeof buf);
    CHECK(strcmp(buf, "25:00") == 0);
    pomo_format_mmss(3600, buf, sizeof buf);
    CHECK(strcmp(buf, "60:00") == 0);
    pomo_format_mmss(59, buf, sizeof buf);
    CHECK(strcmp(buf, "00:59") == 0);
}

static void test_ring(void) {
    static pomo_ring_cell_t cells[POMO_RING_MAX_CELLS];
    const size_t n = pomo_ring_build(cells, POMO_RING_MAX_CELLS);
    CHECK(n > 300 && n < POMO_RING_MAX_CELLS);
    // Same cell set as the sim's pring loop, which scans gx/gy in floor((c - r)/4) .. ceil((c + r)/4).
    size_t sim = 0;
    for (int gy = (152 - 88) / 4; gy <= (152 + 88 + 3) / 4; gy++)
        for (int gx = (120 - 88) / 4; gx <= (120 + 88 + 3) / 4; gx++) {
            const double d = hypot(gx * 4 + 2 - 120.0, gy * 4 + 2 - 152.0);
            if (d >= 74 && d <= 88) sim++;
        }
    CHECK(n == sim);
    int sorted = 1, top_cell = 0;
    for (size_t i = 1; i < n; i++) {
        if (cells[i].gy < cells[i - 1].gy || (cells[i].gy == cells[i - 1].gy && cells[i].gx <= cells[i - 1].gx)) sorted = 0;
    }
    for (size_t i = 0; i < n; i++) {
        // The cell just right of 12 o'clock has a tiny angle; just left of it is almost a full turn.
        if (cells[i].gy == 16 && cells[i].gx == 30) top_cell = cells[i].angle < 1000;
        if (cells[i].gy == 16 && cells[i].gx == 29) top_cell &= cells[i].angle > 64000;
    }
    CHECK(sorted && top_cell);
    CHECK(pomo_ring_frac(MIN(25), MIN(25)) == 65535 && pomo_ring_frac(0, MIN(25)) == 0);
    CHECK(pomo_ring_frac(MIN(25) / 2, MIN(25)) == 32767);
}

int main(void) {
    test_focus_break_cycle();
    test_pause_resume_give_up();
    test_lengths();
    test_display();
    test_ring();
    if (s_failures) {
        fprintf(stderr, "test_pomo_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_pomo_logic: OK");
    return EXIT_SUCCESS;
}
