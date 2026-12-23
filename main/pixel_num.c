// main/pixel_num.c —— 见 pixel_num.h。
#include "pixel_num.h"

#include <string.h>

int pixel_num_glyph(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    switch (c) {
    case ',': return 10;
    case ':': return 11;
    case 'x': return 12;
    case '.': return 13;
    case 'M': return 14;
    case 'K': return 15;
    case '^': return 16;   // °
    case '-': return 17;
    case '%': return 18;
    default:  return -1;
    }
}

int pixel_num_cols(pixel_font_t font, char c) {
    if (c == ':' || c == '.') return 1;
    if (c == ',') return 2;
    if (c == '^') return font == PIXEL_F3 ? 2 : 3;
    if (c == '-') return 3;
    return font == PIXEL_F3 ? 3 : 5;
}

static int js_round_half(int twice) {  // Math.round(twice / 2) for any sign
    return twice >= 0 ? (twice + 1) / 2 : -((-twice) / 2);
}

size_t pixel_num_layout(const char *text, pixel_font_t font, int scale, int x, pixel_align_t align,
                        int *xs, size_t max) {
    size_t n = strlen(text);
    if (n > max) n = max;
    if (n == 0) return 0;
    int cols = (int)n - 1;
    for (size_t i = 0; i < n; i++) cols += pixel_num_cols(font, text[i]);
    int pos = align == PIXEL_ALIGN_CENTER  ? js_round_half(2 * x - cols * scale)
              : align == PIXEL_ALIGN_RIGHT ? x - cols * scale
                                           : x;
    for (size_t i = 0; i < n; i++) {
        xs[i] = pos;
        pos += (pixel_num_cols(font, text[i]) + 1) * scale;
    }
    return n;
}

int pixel_num_top(pixel_font_t font, int scale, int cy) {
    const int rows = font == PIXEL_F3 ? 5 : 7;
    return js_round_half(2 * cy - rows * scale);
}
