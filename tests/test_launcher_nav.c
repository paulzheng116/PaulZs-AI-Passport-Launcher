// tests/test_launcher_nav.c —— host tests for main/launcher_nav.c.
#include "launcher_nav.h"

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

static void test_home_to_list_and_back(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 7);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_UP).effect == LAUNCHER_FX_NONE);
    CHECK(nav.screen == LAUNCHER_HOME);

    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_HOME);
    CHECK(nav.screen == LAUNCHER_LIST && nav.selected == 0);

    s = launcher_nav_input(&nav, LAUNCHER_IN_UP);  // ▲ on the first row stays: only long ▲ locks
    CHECK(s.effect == LAUNCHER_FX_NONE && nav.screen == LAUNCHER_LIST && nav.selected == 0);

    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK);
    CHECK(s.effect == LAUNCHER_FX_GO && nav.screen == LAUNCHER_HOME);
}

static void test_list_selection_clamps(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 3);
    launcher_nav_input(&nav, LAUNCHER_IN_OK);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN).effect == LAUNCHER_FX_SELECT);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN).effect == LAUNCHER_FX_SELECT);
    CHECK(nav.selected == 2);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN).effect == LAUNCHER_FX_NONE);
    CHECK(nav.selected == 2);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_UP).effect == LAUNCHER_FX_SELECT);
    CHECK(nav.selected == 1 && nav.screen == LAUNCHER_LIST);
}

static void test_app_page_forwards_keys_and_leaves_on_long_ok(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 7);
    launcher_nav_input(&nav, LAUNCHER_IN_OK);
    launcher_nav_input(&nav, LAUNCHER_IN_DOWN);
    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_OK);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_LIST && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP);
    CHECK(s.effect == LAUNCHER_FX_APP && s.input == LAUNCHER_IN_UP && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK);
    CHECK(s.effect == LAUNCHER_FX_APP && s.input == LAUNCHER_IN_OK && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_APP && nav.screen == LAUNCHER_LIST);
    CHECK(nav.selected == 1);  // returning keeps the row
}

static void test_list_scroll(void) {
    // 7 rows of 54 px under a 32 px header on a 320 px screen (sim V0.4 numbers).
    CHECK(launcher_list_scroll(0, 7, 54, 32, 320) == 0);
    CHECK(launcher_list_scroll(2, 7, 54, 32, 320) == 0);
    CHECK(launcher_list_scroll(3, 7, 54, 32, 320) == 54);
    CHECK(launcher_list_scroll(6, 7, 54, 32, 320) == 98);  // last row stays fully visible
    CHECK(launcher_list_scroll(1, 3, 54, 32, 320) == 0);   // short list never scrolls
    CHECK(launcher_list_scroll(7, 8, 54, 32, 320) == 152);  // with 设置 as the 8th row
}

static void test_keymap(void) {
    launcher_keymap_t km = { 0 };
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_DOWN, LAUNCHER_EV_PRESS, false) == LAUNCHER_IN_DOWN);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_DOWN, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);
    // ▲: click on release; held to the long threshold it means back, with no click afterwards.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_PRESS, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_UP);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_PRESS, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_LONG, false) == LAUNCHER_IN_BACK);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_LONG, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);  // no press seen
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_UP, LAUNCHER_EV_LONG, false) == LAUNCHER_IN_NONE);

    // Short OK press: click on release.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_PRESS, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_OTHER, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_OK);

    // Long OK press: unbound for now (only long ▲ goes back), and no click on release.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_PRESS, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_LONG, false) == LAUNCHER_IN_NONE);   // long OK: unbound
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_LONG, false) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);

    // A release without a seen press (e.g. key held across boot) is not a click.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);

    // Instant screens (wooden fish): OK fires on press, never again on release; holding does nothing more.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_PRESS, true) == LAUNCHER_IN_OK);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, true) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_PRESS, true) == LAUNCHER_IN_OK);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_LONG, true) == LAUNCHER_IN_NONE);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, true) == LAUNCHER_IN_NONE);
    // A press that started on an instant screen does not turn into a click after leaving it.
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_PRESS, true) == LAUNCHER_IN_OK);
    CHECK(launcher_keymap_feed(&km, LAUNCHER_KEY_OK, LAUNCHER_EV_RELEASE, false) == LAUNCHER_IN_NONE);
}

static void test_step_sounds(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 7);
    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN);   // home → list
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_MOVE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN);                   // select next
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_MOVE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK);                     // list → app
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_OK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK);                     // key inside the app
    CHECK(s.effect == LAUNCHER_FX_APP && launcher_step_sound(&nav, s) == LAUNCHER_SND_NONE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK);                // app → list
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_BACK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK);                // list → home
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_BACK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP);                     // nothing happens on home
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_NONE);
    launcher_nav_input(&nav, LAUNCHER_IN_DOWN);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP);                     // up at the first row: silent, stays
    CHECK(nav.screen == LAUNCHER_LIST && launcher_step_sound(&nav, s) == LAUNCHER_SND_NONE);
}

int main(void) {
    test_step_sounds();
    test_home_to_list_and_back();
    test_list_selection_clamps();
    test_app_page_forwards_keys_and_leaves_on_long_ok();
    test_list_scroll();
    test_keymap();
    if (s_failures) {
        fprintf(stderr, "test_launcher_nav: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_launcher_nav: OK");
    return EXIT_SUCCESS;
}
