#pragma once
// The game makes every picture as wide and as high as the next power of two before the graphics chip gets it: the background of a window,
// 528 x 640, becomes 1024 x 1024, and two thirds of its 4 MB are empty. Old phones needed that; the Vita does not. The game's own function
// has a switch for it, which it always leaves on. Here it is off for the large ones: less to clear, to copy and to keep in video memory.
#include <stdbool.h>
#include <stdint.h>
extern bool g_trim_off;                          // settings.txt, windows=old
void trim_setup(uintptr_t app);                  // after linking
