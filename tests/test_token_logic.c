// tests/test_token_logic.c —— host tests for main/token_logic.c.
#include "token_logic.h"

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

static int fmt_is(uint64_t n, const char *want) {
    char buf[16];
    token_format(n, buf, sizeof buf);
    if (strcmp(buf, want) != 0) fprintf(stderr, "token_format(%llu) = %s, want %s\n", (unsigned long long)n, buf, want);
    return strcmp(buf, want) == 0;
}

static int cost_is(double usd, const char *want) {
    char buf[16];
    token_format_cost(usd, buf, sizeof buf);
    if (strcmp(buf, want) != 0) fprintf(stderr, "token_format_cost(%f) = %s, want %s\n", usd, buf, want);
    return strcmp(buf, want) == 0;
}

int main(void) {
    // The sim's sample values.
    CHECK(fmt_is(2840000, "2.84M") && fmt_is(17200000, "17.2M") && fmt_is(61800000, "61.8M"));
    CHECK(fmt_is(0, "0") && fmt_is(999, "999") && fmt_is(1000, "1.00K") && fmt_is(12345, "12.3K"));
    CHECK(fmt_is(530000, "530K") && fmt_is(999499, "999K"));
    CHECK(fmt_is(999500, "1.00M") && fmt_is(9995000, "10.0M") && fmt_is(312400000, "312M"));
    CHECK(fmt_is(999499999, "999M") && fmt_is(999500000, "1,000M") && fmt_is(1234000000, "1,234M"));
    CHECK(fmt_is(500000000000000ull, "99,999M"));   // capped to what fits
    char tiny[4];
    token_format(1234000000, tiny, sizeof tiny);  // never overruns
    CHECK(strlen(tiny) == 3);

    CHECK(cost_is(6.12, "$6.12") && cost_is(37.3, "$37.30") && cost_is(132.44, "$132.4"));
    CHECK(cost_is(0, "$0.00") && cost_is(99.994, "$99.99") && cost_is(1234.4, "$1,234"));

    CHECK(token_bar_height(0, 10, 52) == 0 && token_bar_height(5, 0, 52) == 0);
    CHECK(token_bar_height(10, 10, 52) == 52 && token_bar_height(5, 10, 52) == 26);
    CHECK(token_bar_height(1, 1000, 52) == 2);   // a non-zero day stays visible
    CHECK(token_bar_height(20, 10, 52) == 52);

    // Today Wednesday (3): bars run Thu..Wed like the sim's (d0 - 6 + i + 7) % 7.
    CHECK(token_day_wday(3, 6) == 3 && token_day_wday(3, 0) == 4 && token_day_wday(0, 0) == 1);
    CHECK(strcmp(token_wday_label(0), "日") == 0 && strcmp(token_wday_label(6), "六") == 0);

    char buf[48];
    token_window_text(2 * 3600 + 13 * 60 + 59, buf, sizeof buf);
    CHECK(strcmp(buf, "2:13") == 0);
    token_window_text(-5, buf, sizeof buf);
    CHECK(strcmp(buf, "0:00") == 0);

    token_sync_hint(59999, buf, sizeof buf);
    CHECK(strcmp(buf, "刚刚同步 · 确定刷新") == 0);
    token_sync_hint(3 * 60000 + 5, buf, sizeof buf);
    CHECK(strcmp(buf, "3 分钟前同步 · 确定刷新") == 0);
    token_sync_hint(125 * 60000, buf, sizeof buf);
    CHECK(strcmp(buf, "2 小时前同步 · 确定刷新") == 0);

    if (s_failures) {
        fprintf(stderr, "test_token_logic: %d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    puts("test_token_logic: OK");
    return EXIT_SUCCESS;
}
