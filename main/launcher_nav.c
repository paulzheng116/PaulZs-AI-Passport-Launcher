// main/launcher_nav.c —— 见 launcher_nav.h。
#include "launcher_nav.h"

void launcher_nav_init(launcher_nav_t *nav, int count, int64_t now_ms) {
    nav->screen = LAUNCHER_HOME;
    nav->selected = 0;
    nav->count = count;
    nav->last_input_ms = now_ms;
}

static launcher_step_t go(launcher_nav_t *nav, launcher_screen_t to) {
    launcher_step_t step = { .effect = LAUNCHER_FX_GO, .from = nav->screen };
    nav->screen = to;
    return step;
}

launcher_step_t launcher_nav_input(launcher_nav_t *nav, launcher_input_t in, int64_t now_ms) {
    const launcher_step_t none = { .effect = LAUNCHER_FX_NONE, .from = nav->screen };
    if (in == LAUNCHER_IN_NONE) return none;
    nav->last_input_ms = now_ms;

    switch (nav->screen) {
    case LAUNCHER_HOME:
        if (in == LAUNCHER_IN_DOWN || in == LAUNCHER_IN_OK) {
            nav->selected = 0;
            return go(nav, LAUNCHER_LIST);
        }
        return none;
    case LAUNCHER_LIST:
        if (in == LAUNCHER_IN_BACK) return go(nav, LAUNCHER_HOME);
        if (in == LAUNCHER_IN_OK) return go(nav, LAUNCHER_APP);
        if (in == LAUNCHER_IN_UP) {
            if (nav->selected == 0) return go(nav, LAUNCHER_HOME);
            nav->selected--;
            return (launcher_step_t){ .effect = LAUNCHER_FX_SELECT, .from = nav->screen };
        }
        if (in == LAUNCHER_IN_DOWN && nav->selected < nav->count - 1) {
            nav->selected++;
            return (launcher_step_t){ .effect = LAUNCHER_FX_SELECT, .from = nav->screen };
        }
        return none;
    case LAUNCHER_APP:
        if (in == LAUNCHER_IN_BACK) return go(nav, LAUNCHER_LIST);
        return (launcher_step_t){ .effect = LAUNCHER_FX_APP, .from = nav->screen, .input = in };
    }
    return none;
}

launcher_step_t launcher_nav_idle(launcher_nav_t *nav, int64_t now_ms, int64_t idle_ms) {
    if (nav->screen != LAUNCHER_HOME && now_ms - nav->last_input_ms >= idle_ms) {
        nav->last_input_ms = now_ms;
        return go(nav, LAUNCHER_HOME);
    }
    return (launcher_step_t){ .effect = LAUNCHER_FX_NONE, .from = nav->screen };
}

int launcher_list_scroll(int selected, int count, int row_h, int list_top, int screen_h) {
    int target = selected * row_h - 2 * row_h;
    const int max = count * row_h - (screen_h - list_top - 8);
    if (target > max) target = max;
    if (target < 0) target = 0;
    return target;
}

launcher_sound_t launcher_step_sound(const launcher_nav_t *nav, launcher_step_t step) {
    if (step.effect == LAUNCHER_FX_SELECT) return LAUNCHER_SND_MOVE;
    if (step.effect != LAUNCHER_FX_GO) return LAUNCHER_SND_NONE;
    switch (nav->screen) {
    case LAUNCHER_APP:  return LAUNCHER_SND_OK;
    case LAUNCHER_LIST: return step.from == LAUNCHER_HOME ? LAUNCHER_SND_MOVE : LAUNCHER_SND_BACK;
    default:            return LAUNCHER_SND_BACK;
    }
}

launcher_input_t launcher_keymap_feed(launcher_keymap_t *km, launcher_key_t key, launcher_key_ev_t ev,
                                      bool instant) {
    if (key == LAUNCHER_KEY_UP) {
        switch (ev) {
        case LAUNCHER_EV_PRESS:
            km->up_down = true;
            km->up_long = false;
            return LAUNCHER_IN_NONE;
        case LAUNCHER_EV_LONG:
            if (!km->up_down || km->up_long) return LAUNCHER_IN_NONE;
            km->up_long = true;
            return LAUNCHER_IN_BACK;
        case LAUNCHER_EV_RELEASE: {
            const bool click = km->up_down && !km->up_long;
            km->up_down = false;
            km->up_long = false;
            return click ? LAUNCHER_IN_UP : LAUNCHER_IN_NONE;
        }
        default:
            return LAUNCHER_IN_NONE;
        }
    }
    if (key == LAUNCHER_KEY_DOWN) return ev == LAUNCHER_EV_PRESS ? LAUNCHER_IN_DOWN : LAUNCHER_IN_NONE;

    switch (ev) {
    case LAUNCHER_EV_PRESS:
        km->ok_down = true;
        km->ok_long = false;
        km->ok_fired = instant;
        return instant ? LAUNCHER_IN_OK : LAUNCHER_IN_NONE;
    case LAUNCHER_EV_LONG:   // 长按确定暂不绑定：只记下「长按过」，松手不算单击
        if (km->ok_down) km->ok_long = true;
        return LAUNCHER_IN_NONE;
    case LAUNCHER_EV_RELEASE: {
        const bool click = km->ok_down && !km->ok_long && !km->ok_fired;
        km->ok_down = false;
        km->ok_long = false;
        km->ok_fired = false;
        return click ? LAUNCHER_IN_OK : LAUNCHER_IN_NONE;
    }
    default:
        return LAUNCHER_IN_NONE;
    }
}
