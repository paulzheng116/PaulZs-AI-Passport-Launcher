// tests/test_pixel_num.c —— host tests for main/pixel_num.c (positions match sim pnum()).
#include "pixel_num.h"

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
    int xs[12];
    CHECK(pixel_num_glyph('0') == 0 && pixel_num_glyph('9') == 9);
    CHECK(pixel_num_glyph(',') == 10 && pixel_num_glyph(':') == 11 && pixel_num_glyph('x') == 12);
    CHECK(pixel_num_glyph('.') == 13 && pixel_num_glyph('M') == 14 && pixel_num_glyph('K') == 15);
    CHECK(pixel_num_glyph('^') == 16 && pixel_num_glyph('-') == 17 && pixel_num_glyph('%') == 18);
    CHECK(pixel_num_glyph('a') == -1);
    // Token "2.84M" at 6x like the sim's pnum(v.total, 120, 84, 6): 5+1+5+5+5 + 4 = 25 cols → 120 - 75 = 45.
    CHECK(pixel_num_layout("2.84M", PIXEL_F5, 6, 120, PIXEL_ALIGN_CENTER, xs, 12) == 5);
    CHECK(xs[0] == 45 && xs[1] == 81 && xs[2] == 93 && xs[3] == 129 && xs[4] == 165);
    // The widest token count still fits.
    pixel_num_layout("99,999M", PIXEL_F5, 6, 120, PIXEL_ALIGN_CENTER, xs, 12);
    CHECK(xs[0] >= 0 && xs[6] + 30 <= 240);

    // pnum("0", 120, 74, 5): w = 5 → round(120 - 12.5) = 108 (JS rounds .5 up); top = round(74 - 17.5) = 57.
    CHECK(pixel_num_layout("0", PIXEL_F5, 5, 120, PIXEL_ALIGN_CENTER, xs, 12) == 1 && xs[0] == 108);
    CHECK(pixel_num_top(PIXEL_F5, 5, 74) == 57);
    // "1,280": 26 cols → x0 = 55; advances (cols + 1) * 5.
    CHECK(pixel_num_layout("1,280", PIXEL_F5, 5, 120, PIXEL_ALIGN_CENTER, xs, 12) == 5);
    CHECK(xs[0] == 55 && xs[1] == 85 && xs[2] == 100 && xs[3] == 130 && xs[4] == 160);
    // Pomodoro "25:00" at (120, 146): 5+5+1+5+5 + 4 = 25 cols → round(120 - 62.5) = 58; top = round(128.5) = 129.
    CHECK(pixel_num_layout("25:00", PIXEL_F5, 5, 120, PIXEL_ALIGN_CENTER, xs, 12) == 5);
    CHECK(xs[0] == 58 && xs[1] == 88 && xs[2] == 118 && xs[3] == 128 && xs[4] == 158);
    CHECK(pixel_num_top(PIXEL_F5, 5, 146) == 129);
    // Status pill "24:59" in F3 at 2x centred on 120: 3+3+1+3+3 + 4 = 17 cols → 120 - 17 = 103; top = 13 - 5 = 8.
    CHECK(pixel_num_layout("24:59", PIXEL_F3, 2, 120, PIXEL_ALIGN_CENTER, xs, 12) == 5);
    CHECK(xs[0] == 103 && xs[1] == 111 && xs[2] == 119 && xs[3] == 123 && xs[4] == 131);
    CHECK(pixel_num_top(PIXEL_F3, 2, 13) == 8);
    // Combo "x12" left aligned at 3x from 126.
    CHECK(pixel_num_layout("x12", PIXEL_F5, 3, 126, PIXEL_ALIGN_LEFT, xs, 12) == 3);
    CHECK(xs[0] == 126 && xs[1] == 144 && xs[2] == 162);
    // The widest fish count still fits the 240 px screen.
    pixel_num_layout("9,999,999", PIXEL_F5, 5, 120, PIXEL_ALIGN_CENTER, xs, 12);
    CHECK(xs[0] >= 0 && xs[8] + 25 <= 240);
    // Weather "21°" at 6x centred on 172 (sim pnum(`${now}°`, 172, 90, 6)): 5+5+3 + 2 = 15 cols → 172 - 45 = 127.
    CHECK(pixel_num_layout("21^", PIXEL_F5, 6, 172, PIXEL_ALIGN_CENTER, xs, 12) == 3);
    CHECK(xs[0] == 127 && xs[1] == 163 && xs[2] == 199);
    // "-5°" in F5: 3+5+3 + 2 = 13 cols → 172 - 39 = 133.
    CHECK(pixel_num_layout("-5^", PIXEL_F5, 6, 172, PIXEL_ALIGN_CENTER, xs, 12) == 3);
    CHECK(xs[0] == 133 && xs[1] == 157 && xs[2] == 193);
    // Reminder due "10:00" right aligned at 222 in F3 2x: 3+3+1+3+3 + 4 = 17 cols → 222 - 34 = 188.
    CHECK(pixel_num_layout("10:00", PIXEL_F3, 2, 222, PIXEL_ALIGN_RIGHT, xs, 12) == 5);
    CHECK(xs[0] == 188 && xs[4] + 6 == 222);
    // Day high "24°" right aligned at 220 in F3 2x: '°' is 2 columns → 3+3+2 + 2 = 10 cols → 200.
    CHECK(pixel_num_layout("24^", PIXEL_F3, 2, 220, PIXEL_ALIGN_RIGHT, xs, 12) == 3);
    CHECK(xs[0] == 200 && xs[2] + 4 == 220);
    // Truncation never writes past max.
    CHECK(pixel_num_layout("123456", PIXEL_F5, 1, 0, PIXEL_ALIGN_LEFT, xs, 3) == 3);

    if (s_failures) {
        fprintf(stderr, "test_pixel_num: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_pixel_num: OK");
    return EXIT_SUCCESS;
}
