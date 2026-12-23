// tests/test_settings_logic.c —— host tests for main/settings_logic.c.
#include "settings_logic.h"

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

int main(void) {
    // Stored values: valid steps are kept, anything else falls back to the default.
    CHECK(settings_from_store(SETTING_BRIGHT, 40) == 40 && settings_from_store(SETTING_BRIGHT, 100) == 100);
    CHECK(settings_from_store(SETTING_BRIGHT, 0) == 100);   // never boot into a black screen
    CHECK(settings_from_store(SETTING_BRIGHT, 45) == 100 && settings_from_store(SETTING_BRIGHT, 110) == 100);
    CHECK(settings_from_store(SETTING_BRIGHT, UINT32_MAX) == 100 && settings_from_store(SETTING_VOLUME, UINT32_MAX) == 70);
    CHECK(settings_from_store(SETTING_VOLUME, 0) == 0);     // muted is a real choice

    settings_t s = { { 20, 10 } };
    CHECK(settings_adjust(&s, SETTING_BRIGHT, -1) && s.value[SETTING_BRIGHT] == 10);
    CHECK(!settings_adjust(&s, SETTING_BRIGHT, -1) && s.value[SETTING_BRIGHT] == 10);
    CHECK(settings_adjust(&s, SETTING_VOLUME, -1) && s.value[SETTING_VOLUME] == 0);
    CHECK(!settings_adjust(&s, SETTING_VOLUME, -1) && s.value[SETTING_VOLUME] == 0);
    for (int i = 0; i < 10; i++) CHECK(settings_adjust(&s, SETTING_VOLUME, 1));
    CHECK(s.value[SETTING_VOLUME] == 100 && !settings_adjust(&s, SETTING_VOLUME, 1));
    CHECK(s.value[SETTING_BRIGHT] == 10);   // the other row is untouched

    CHECK(settings_bars(0) == 0 && settings_bars(10) == 1 && settings_bars(100) == 10);

    if (s_failures) {
        fprintf(stderr, "test_settings_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_settings_logic: OK");
    return EXIT_SUCCESS;
}
