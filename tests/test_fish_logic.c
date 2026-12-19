// tests/test_fish_logic.c —— host tests for main/fish_logic.c.
#include "fish_logic.h"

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

static void test_counts_and_view(void) {
    fish_state_t st;
    fish_init(&st, 41);
    CHECK(st.session == 0 && st.total == 41 && !st.dirty);
    CHECK(fish_shown_count(&st) == 0);
    fish_knock(&st, 1000);
    CHECK(st.session == 1 && st.total == 42 && st.dirty);
    fish_toggle_view(&st);
    CHECK(st.view == FISH_VIEW_TOTAL && fish_shown_count(&st) == 42);
    fish_toggle_view(&st);
    CHECK(fish_shown_count(&st) == 1);
}

static void test_combo(void) {
    fish_state_t st;
    fish_init(&st, 0);
    fish_knock(&st, 0);  // the very first knock is never a continuation
    CHECK(st.combo == 1);
    for (int i = 1; i < 5; i++) fish_knock(&st, i * 899);
    CHECK(st.combo == 5);
    CHECK(fish_combo_visible(&st, 4 * 899));
    CHECK(fish_combo_visible(&st, 4 * 899 + 900));
    CHECK(!fish_combo_visible(&st, 4 * 899 + 901));
    fish_knock(&st, 4 * 899 + 900);  // gap of exactly 900 ms breaks the streak
    CHECK(st.combo == 1 && !fish_combo_visible(&st, 4 * 899 + 900));
}

static void test_format(void) {
    char buf[FISH_TEXT_MAX];
    CHECK(fish_format_count(0, buf, sizeof buf) == 1 && strcmp(buf, "0") == 0);
    fish_format_count(999, buf, sizeof buf);
    CHECK(strcmp(buf, "999") == 0);
    fish_format_count(1280, buf, sizeof buf);
    CHECK(strcmp(buf, "1,280") == 0);
    fish_format_count(1000000, buf, sizeof buf);
    CHECK(strcmp(buf, "1,000,000") == 0);
    fish_format_count(123456789, buf, sizeof buf);  // capped to what fits on screen
    CHECK(strcmp(buf, "9,999,999") == 0);
    char tiny[3];
    fish_format_count(12345, tiny, sizeof tiny);  // never overruns
    CHECK(strlen(tiny) == 2);
}

int main(void) {
    test_counts_and_view();
    test_combo();
    test_format();
    if (s_failures) {
        fprintf(stderr, "test_fish_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_fish_logic: OK");
    return EXIT_SUCCESS;
}
