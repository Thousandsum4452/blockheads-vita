#pragma once
// What this console's graphics chip really can: measured once per version, before the game's first picture, and written to the log ("[test]"). So the
// next version can be made for what is slow on a Vita and not for what is slow on the computer it is made on.
// It also decides something: pictures in the chip's own order (turn.h) are only used when they come out the same here, and are quicker.
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    unsigned (*link)(const char *vertex, const char *fragment);            // a program, or 0
    bool (*plain)(const uint32_t *px, int w, int h);                       // puts a picture with all its sizes into the bound texture, as always
    bool (*turned)(const uint32_t *px, int w, int h);                      // the same in the chip's own order; NULL: cannot be done
} Measure;
bool gfx_measure(const char *folder, const Measure *m);                    // folder/measured.txt keeps the answer. True: turned pictures
// Is what is painted with this depth, for near and far alike, behind the ground and in front of nothing? Every start, four small draws.
#define MEASURE_FAR 0.99999f
bool gfx_measure_sky(const Measure *m);
