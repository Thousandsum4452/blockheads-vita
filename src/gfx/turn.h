#pragma once
// A picture of RGBA pixels in the order the Vita's graphics chip likes best: neighbours above and below are close in memory too (Morton order: the
// numbers of column and row interleaved, the row's lowest bit first). Width and height are powers of two, 8 or more.
#include <stdbool.h>
#include <stdint.h>
void turn_rgba(uint32_t *to, const uint32_t *from, int w, int h);
void half_rgba(uint32_t *to, const uint32_t *from, int w, int h);          // the average of each four pixels; the width is a multiple of 8
static inline bool turn_fits(int w, int h) { return w >= 8 && h >= 8 && !(w & (w - 1)) && !(h & (h - 1)); }
