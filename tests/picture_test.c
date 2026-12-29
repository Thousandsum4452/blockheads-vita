// picture_step() in made-up worlds: chip and processor times at full size; what does it settle on, and does it stay there?
#include "../src/platform/picture.h"
#include <stdio.h>
int main(void) {
    static const float pixels[4] = { 1, 0.78f, 0.78f * 0.85f * 720.0f * 408 / (960 * 544), 0.78f * 0.85f * 640.0f * 368 / (960 * 544) };
    static const struct { const char *what; float chip, work; int from, to; int want; } w[] = {
        { "a normal world", 13.4f, 5, 0, 0, 0 }, { "big world, processor late", 23, 30, 0, 0, 0 }, { "chip a little late", 21, 10, 0, 0, 1 },
        { "chip very late", 90, 12, 0, 0, 3 }, { "too much for medium", 26, 10, 0, 0, 2 }, { "just at the limit", 17.5f, 8, 0, 0, 0 }, { "54 a second", 18.6f, 8, 0, 0, 1 }, { "heavy for a minute, then light", 28, 10, 40, 1, 0 },
    };
    int bad = 0;
    for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++) {
        Picture p = { 0 };
        int s = 0, was = 0, changes = 0;
        printf("%-32s", w[i].what);
        for (int t = 0; t < 900; t++) {          // half an hour
            float full = w[i].to && t > w[i].from ? 11 : w[i].chip, chip = full * (0.15f + 0.85f * pixels[s]), most = chip > w[i].work ? chip : w[i].work;
            float fps = 1000 / most > 60 ? 60 : 1000 / most;
            s = picture_step(&p, true, fps, 60, w[i].work, t % 7 == 3 ? 0 : chip);
            if (s != was) { if (changes < 12) printf(" %ds:%d", t * 2, s); changes++; was = s; }
        }
        bool ok = (s == w[i].want || changes > 0) && changes <= 14;
        if (!w[i].to && s != w[i].want && changes <= 2) ok = false;
        printf("  -> %d after %d changes%s\n", s, changes, ok ? "" : "  WRONG");
        bad += !ok;
    }
    return bad;
}
