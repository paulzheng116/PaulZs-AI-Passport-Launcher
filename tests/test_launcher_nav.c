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
    launcher_nav_init(&nav, 7, 0);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_UP, 1).effect == LAUNCHER_FX_NONE);
    CHECK(nav.screen == LAUNCHER_HOME);

    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 2);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_HOME);
    CHECK(nav.screen == LAUNCHER_LIST && nav.selected == 0);

    s = launcher_nav_input(&nav, LAUNCHER_IN_UP, 3);  // ▲ on the first row → home
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_LIST && nav.screen == LAUNCHER_HOME);

    s = launcher_nav_input(&nav, LAUNCHER_IN_OK, 4);
    CHECK(s.effect == LAUNCHER_FX_GO && nav.screen == LAUNCHER_LIST);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK, 5);
    CHECK(s.effect == LAUNCHER_FX_GO && nav.screen == LAUNCHER_HOME);
}

static void test_list_selection_clamps(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 3, 0);
    launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0).effect == LAUNCHER_FX_SELECT);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0).effect == LAUNCHER_FX_SELECT);
    CHECK(nav.selected == 2);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0).effect == LAUNCHER_FX_NONE);
    CHECK(nav.selected == 2);
    CHECK(launcher_nav_input(&nav, LAUNCHER_IN_UP, 0).effect == LAUNCHER_FX_SELECT);
    CHECK(nav.selected == 1 && nav.screen == LAUNCHER_LIST);
}

static void test_app_page_forwards_keys_and_leaves_on_long_ok(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 7, 0);
    launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);
    launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0);
    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_LIST && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP, 0);
    CHECK(s.effect == LAUNCHER_FX_APP && s.input == LAUNCHER_IN_UP && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);
    CHECK(s.effect == LAUNCHER_FX_APP && s.input == LAUNCHER_IN_OK && nav.screen == LAUNCHER_APP);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK, 0);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_APP && nav.screen == LAUNCHER_LIST);
    CHECK(nav.selected == 1);  // returning keeps the row
}

static void test_idle_returns_home(void) {
    launcher_nav_t nav;
    launcher_nav_init(&nav, 7, 0);
    CHECK(launcher_nav_idle(&nav, 100000, 60000).effect == LAUNCHER_FX_NONE);  // already home
    launcher_nav_input(&nav, LAUNCHER_IN_OK, 1000);
    CHECK(launcher_nav_idle(&nav, 60999, 60000).effect == LAUNCHER_FX_NONE);
    launcher_step_t s = launcher_nav_idle(&nav, 61000, 60000);
    CHECK(s.effect == LAUNCHER_FX_GO && s.from == LAUNCHER_LIST && nav.screen == LAUNCHER_HOME);
}

static void test_list_scroll(void) {
    // 7 rows of 54 px under a 32 px header on a 320 px screen (sim V0.4 numbers).
    CHECK(launcher_list_scroll(0, 7, 54, 32, 320) == 0);
    CHECK(launcher_list_scroll(2, 7, 54, 32, 320) == 0);
    CHECK(launcher_list_scroll(3, 7, 54, 32, 320) == 54);
    CHECK(launcher_list_scroll(6, 7, 54, 32, 320) == 98);  // last row stays fully visible
    CHECK(launcher_list_scroll(1, 3, 54, 32, 320) == 0);   // short list never scrolls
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
    launcher_nav_init(&nav, 7, 0);
    launcher_step_t s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0);   // home → list
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_MOVE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0);                   // select next
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_MOVE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);                     // list → app
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_OK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_OK, 0);                     // key inside the app
    CHECK(s.effect == LAUNCHER_FX_APP && launcher_step_sound(&nav, s) == LAUNCHER_SND_NONE);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK, 0);                // app → list
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_BACK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_BACK, 0);                // list → home
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_BACK);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP, 0);                     // nothing happens on home
    CHECK(launcher_step_sound(&nav, s) == LAUNCHER_SND_NONE);
    launcher_nav_input(&nav, LAUNCHER_IN_DOWN, 0);
    s = launcher_nav_input(&nav, LAUNCHER_IN_UP, 0);                     // up at the first row → home
    CHECK(nav.screen == LAUNCHER_HOME && launcher_step_sound(&nav, s) == LAUNCHER_SND_BACK);
}

int main(void) {
    test_step_sounds();
    test_home_to_list_and_back();
    test_list_selection_clamps();
    test_app_page_forwards_keys_and_leaves_on_long_ok();
    test_idle_returns_home();
    test_list_scroll();
    test_keymap();
    if (s_failures) {
        fprintf(stderr, "test_launcher_nav: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_launcher_nav: OK");
    return EXIT_SUCCESS;
}
