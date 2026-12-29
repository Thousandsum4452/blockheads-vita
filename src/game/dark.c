// See dark.h. The camera only moves, it never turns, so all edges stay level or upright on the screen: rectangles of different lengths that meet along
// one line have no gaps between them.
#include "dark.h"
#include <stdbool.h>
#include <string.h>

#define N 32
static const uint8_t g_cube[20][3] = {           // the game's: x, y; 1: in front, 0: at the back
    { 0, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 }, { 1, 0, 1 },   { 1, 0, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 1, 0, 1 },   { 0, 0, 0 }, { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 1 },
    { 0, 1, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 0, 1, 1 },   { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 }, { 0, 0, 1 } };
int dark_merge(DarkCorner *c, int sides) {
    if (sides < 10 || sides % 5 || sides > N * N * 5) return sides;
    uint32_t row[N + 2] = { 0 }, left[N];        // row[y + 1]: a bit for each dark square; one empty row below and one above
    const uint8_t front = c[0].z, back = c[4].z, w = c[0].w;
    for (int i = 0; i < sides / 5; i++) {
        const DarkCorner *q = c + i * 20;
        const int x = q[0].x, y = q[0].y;
        if (x >= N || y >= N || row[y + 1] >> x & 1) return sides;
        for (int k = 0; k < 20; k++) if (q[k].x != x + g_cube[k][0] || q[k].y != y + g_cube[k][1] || q[k].z != (g_cube[k][2] ? front : back) || q[k].w != w) return sides;
        row[y + 1] |= 1u << x;
    }
    int n = 0;
#define SIDE(X0, Y0, X1, Y1, FIRST) do { for (int k_ = 0; k_ < 4; k_++) { const uint8_t *g_ = g_cube[(FIRST) * 4 + k_]; \
        c[n++] = (DarkCorner){ (uint8_t)(g_[0] ? (X1) : (X0)), (uint8_t)(g_[1] ? (Y1) : (Y0)), g_[2] ? front : back, w }; } } while (0)
    memcpy(left, row + 1, sizeof left);
    for (int y = 0; y < N; y++) while (left[y]) {                          // in front: as wide as it goes, then as high
        const int x = __builtin_ctz(left[y]);
        const uint32_t from = left[y] >> x;
        const int wide = ~from ? __builtin_ctz(~from) : N;
        const uint32_t part = (wide == N ? ~0u : (1u << wide) - 1) << x;
        int high = 1;
        while (y + high < N && (left[y + high] & part) == part) high++;
        for (int k = 0; k < high; k++) left[y + k] &= ~part;
        SIDE(x, y, x + wide, y + high, 0);
    }
    for (int k = 0; k < 2; k++) for (int x = 0; x < N; x++) for (int y = 0; y < N;) {                // to the right (0) and to the left (1), where the next square is not dark or not in this block
#define OPEN(Y) (row[(Y) + 1] >> x & 1 && !(k ? x > 0 && row[(Y) + 1] >> (x - 1) & 1 : x < N - 1 && row[(Y) + 1] >> (x + 1) & 1))
        if (!OPEN(y)) { y++; continue; }
        const int y0 = y;
        while (y < N && OPEN(y)) y++;
        SIDE(x, y0, x + 1, y, 1 + k);
    }
    for (int k = 0; k < 2; k++) for (int y = 0; y < N; y++) {              // above (0) and below (1)
        uint32_t open = row[y + 1] & ~row[k ? y : y + 2];
        while (open) {
            const int x = __builtin_ctz(open);
            const uint32_t from = open >> x;
            const int wide = ~from ? __builtin_ctz(~from) : N;
            open &= ~((wide == N ? ~0u : (1u << wide) - 1) << x);
            SIDE(x, y, x + wide, y + 1, 3 + k);
        }
    }
    return n / 4;
}
