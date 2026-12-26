#pragma once
#include <stddef.h>
#define GAME_PICTURES "/data/app/com.noodlecake.blockheads-1/base.apk/GameResources/"                      // where the game looks for them
// Loading the game's pictures quickly. The iOS layer reads a PNG with code that calls a function for every pixel, several
// times over: 9.5 seconds on the Vita for the 2048x2048 picture of all blocks. Bigger pictures are read here instead and
// given to the game as a finished image; drawing it whole and unscaled into memory is then a copy. The pixels are the same
// (on the bench, the lists of BH_PNG=old and BH_PNG=new must agree); anything unusual takes the old way.
#include <stdbool.h>
#include <stdint.h>
void fast_png_setup(uintptr_t app);              // after linking
bool fast_png_busy(void);                        // a thread of ours is reading ahead
void fast_png_ahead(bool world);                  // begins to read the largest pictures on a thread: those of the start, or those of a world
extern uint32_t g_fast_png_wanted;               // malloc() of just so many bytes: ask fast_png_lend() first
void *fast_png_lend(size_t n);
// A place for one picture of 16 MB at a time, for when the look is changed while a world is open: all large pictures use it, one after the other.
// It comes from the heap, or from memory outside it. False: there is none anywhere. Main thread.
bool fast_png_area_open(void);
void fast_png_area_close(void);
extern void *g_fast_png_area;                    // free() of this address goes to fast_png_area_back()
void fast_png_area_back(void *p);
uint8_t *fast_png_read(const char *path, int *w, int *h);                 // a picture of the APK as premultiplied RGBA (free() it); NULL: not a plain one
