#pragma once
// Loose items, those lying about on the ground, drawn by our own code (items.c).
#include <stdbool.h>
#include <stdint.h>
typedef struct { const float *projection, *view; uint32_t dt; int x0, x1, y0, y1; } ItemsView;    // dt: the bits of a float; the squares on the screen
void items_setup(uintptr_t app);                 // after things_setup()
bool items_ready(void);
void items_begin(void *dynamic_world, const ItemsView *v);                // before the first item of a picture
bool items_draw(char *item);                     // false: this one is not for us, and nothing has been done
void items_end(void);                            // after the last; and before the game draws anything itself
bool items_too_many(int x, int type);            // the game draws no more than eight of a kind in a column; counts this one
