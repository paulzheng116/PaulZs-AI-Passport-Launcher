// tests/test_sfx_synth.c —— host tests for main/sfx_synth.c.
#include "sfx_synth.h"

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

static int peak(const int16_t *s, size_t a, size_t b) {
    int p = 0;
    for (size_t i = a; i < b; i++) {
        int v = s[i] < 0 ? -s[i] : s[i];
        if (v > p) p = v;
    }
    return p;
}

int main(void) {
    // Lengths follow the sim's tone timing plus a 20 ms tail.
    CHECK(sfx_length(SFX_MOVE) == 720);    // (25 + 20) ms
    CHECK(sfx_length(SFX_KNOCK) == 2240);  // (120 + 20) ms
    CHECK(sfx_length(SFX_CHIME) == 16000); // last note at 800 ms + 180 ms + 20 ms
    CHECK(sfx_length(SFX_COUNT) == 0);

    static int16_t buf[20000];
    for (int id = 0; id < SFX_COUNT; id++) {
        const size_t n = sfx_length((sfx_id_t)id);
        CHECK(n > 0 && n < sizeof buf / sizeof buf[0]);
        sfx_render((sfx_id_t)id, 0, buf, n + 100);
        CHECK(peak(buf, 0, n) > 500);            // audible
        CHECK(peak(buf, n, n + 100) == 0);       // nothing past the end
        CHECK(peak(buf, n - SFX_RATE / 100, n) < 200);  // decays to near silence in the tail
    }

    // The knock is the loudest effect (sine at 0.35 in the sim) and starts at full level.
    sfx_render(SFX_KNOCK, 0, buf, sfx_length(SFX_KNOCK));
    CHECK(peak(buf, 0, 80) > 15000);
    CHECK(peak(buf, 0, 80) <= 32767);

    // The second tone of OK starts only after its 40 ms delay: the gap holds the decayed first tone.
    sfx_render(SFX_OK, 0, buf, sfx_length(SFX_OK));
    CHECK(peak(buf, (size_t)(0.041 * SFX_RATE), (size_t)(0.045 * SFX_RATE)) > 1500);

    // Streaming in SFX_RESYNC-aligned chunks (as the audio task does) matches one-shot rendering exactly.
    static int16_t whole[20000], part[SFX_RESYNC];
    for (int id = 0; id < SFX_COUNT; id++) {
        const size_t n = sfx_length((sfx_id_t)id);
        sfx_render((sfx_id_t)id, 0, whole, n);
        int mismatches = 0;
        for (size_t off = 0; off < n; off += SFX_RESYNC) {
            sfx_render((sfx_id_t)id, off, part, SFX_RESYNC);
            for (size_t i = 0; i < SFX_RESYNC && off + i < n; i++) mismatches += part[i] != whole[off + i];
        }
        CHECK(mismatches == 0);
    }
    sfx_render(SFX_MOVE, 100000, part, 16);  // far past the end: silence
    CHECK(peak(part, 0, 16) == 0);

    if (s_failures) {
        fprintf(stderr, "test_sfx_synth: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_sfx_synth: OK");
    return EXIT_SUCCESS;
}
