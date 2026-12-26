// turn_rgba() against the plain definition; half_rgba() against the plain average.
#include "../src/gfx/turn.h"
#include <stdio.h>
#include <stdlib.h>
static uint32_t place(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t side = w < h ? w : h, n = 0;
    for (uint32_t b = 0; 1u << b < side; b++) n |= (y >> b & 1) << (2 * b) | (x >> b & 1) << (2 * b + 1);
    return n + (w > h ? x / side : y / side) * side * side;
}
int main(void) {
    static const int s[][2] = { { 8, 8 }, { 16, 8 }, { 8, 32 }, { 64, 64 }, { 256, 64 }, { 2048, 1024 }, { 512, 2048 } };
    int bad = 0;
    for (unsigned k = 0; k < sizeof s / sizeof *s; k++) {
        const int w = s[k][0], h = s[k][1];
        uint32_t *a = malloc((size_t)(w * h * 4)), *b = malloc((size_t)(w * h * 4));
        for (int i = 0; i < w * h; i++) a[i] = (uint32_t)rand() * 7u;
        turn_rgba(b, a, w, h);
        int wrong = 0;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) wrong += b[place((uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h)] != a[y * w + x];
        half_rgba(b, a, w, h);
        for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) for (int c = 0; c < 32; c += 8) {
            const uint32_t *p = a + 2 * y * w + 2 * x;
            wrong += (b[y * w / 2 + x] >> c & 255) != ((p[0] >> c & 255) + (p[1] >> c & 255) + (p[w] >> c & 255) + (p[w + 1] >> c & 255) + 2) / 4;
        }
        printf("%dx%d: %d wrong\n", w, h, wrong);
        bad += wrong > 0;
        free(a); free(b);
    }
    return bad;
}
