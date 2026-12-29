// dark_merge(): what is covered in front, and where there are sides, must be the same as with a cube for every square.
#include "../src/game/dark.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const uint8_t q[20][3] = { { 0, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 }, { 1, 0, 1 }, { 1, 0, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 1, 0, 1 }, { 0, 0, 0 }, { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 1 },
    { 0, 1, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 0, 1, 1 }, { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 }, { 0, 0, 1 } };          // as the game writes them (looked at in its memory)
int main(void) {
    static DarkCorner c[5120 * 4];
    long before = 0, after = 0, bad = 0;
    for (int t = 0; t < 20000; t++) {
        srand((unsigned)t);
        static unsigned char in[34][34], got[34][34], side[4][34][34];
        memset(in, 0, sizeof in); memset(got, 0, sizeof got); memset(side, 0, sizeof side);
        const int kind = t % 5, full = rand() % 100;
        int n = 0;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) in[y + 1][x + 1] = kind == 0 ? 1 : kind == 1 ? rand() % 100 < full : kind == 2 ? y < 10 + rand() % 3 : kind == 3 ? !((x - 16) * (x - 16) + (y - 12) * (y - 12) < full) : x > full / 4 || y > 20;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) if (in[y + 1][x + 1]) for (int k = 0; k < 20; k++) c[n++] = (DarkCorner){ (uint8_t)(x + q[k][0]), (uint8_t)(y + q[k][1]), q[k][2] ? 8 : 5, 0 };
        const int m = dark_merge(c, n / 4);
        if (n < 40) continue;
        before += n / 4; after += m; bad += m > n / 4;
        for (int i = 0; i < m; i++) {
            const DarkCorner *s = c + i * 4;
            int x0 = 99, x1 = 0, y0 = 99, y1 = 0, z0 = 99, z1 = 0;
            for (int k = 0; k < 4; k++) { if (s[k].x < x0) x0 = s[k].x; if (s[k].x > x1) x1 = s[k].x; if (s[k].y < y0) y0 = s[k].y; if (s[k].y > y1) y1 = s[k].y; if (s[k].z < z0) z0 = s[k].z; if (s[k].z > z1) z1 = s[k].z; }
            if (z0 == z1) { bad += z0 != 8; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) got[y + 1][x + 1]++; }
            else if (x0 == x1) { bad += z0 != 5 || z1 != 8; for (int y = y0; y < y1; y++) side[0][y][x0]++; }
            else if (y0 == y1) { bad += z0 != 5 || z1 != 8; for (int x = x0; x < x1; x++) side[1][y0][x]++; }
            else bad++;
        }
        for (int y = 0; y < 34; y++) for (int x = 0; x < 34; x++) bad += in[y][x] != got[y][x];
        for (int y = 0; y < 32; y++) for (int x = 0; x <= 32; x++) bad += side[0][y][x] != (in[y + 1][x] != in[y + 1][x + 1]);
        for (int y = 0; y <= 32; y++) for (int x = 0; x < 32; x++) bad += side[1][y][x] != (in[y][x + 1] != in[y + 1][x + 1]);
    }
    printf("dark: %ld wrong; %ld sides became %ld\n", bad, before, after);
    return bad != 0;
}
