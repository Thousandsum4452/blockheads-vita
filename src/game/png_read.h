#pragma once
// A quick reader for the game's large pictures: 8 bits, RGBA, not interlaced. Faster than libpng with zlib: the
// whole picture is unpacked at once (libdeflate) and its lines are put together sixteen bytes at a time.
#include <stddef.h>
#include <stdint.h>
// file: all of it; it is used as scratch space. The answer (malloc) is width * height * 4 bytes, R G B A, the colours multiplied by the
// alpha. NULL: not a picture of that kind, or damaged.
uint8_t *png_read(uint8_t *file, size_t bytes, int *w, int *h);
// The same, with the memory for the picture from the caller. get: of so many bytes, NULL: none; give: it is not needed after all.
uint8_t *png_read_to(uint8_t *file, size_t bytes, int *w, int *h, void *(*get)(size_t), void (*give)(void *));
