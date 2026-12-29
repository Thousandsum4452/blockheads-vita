#pragma once
// How the picture is made: a ready-made set (HIGH, MEDIUM, LOW, BATTERY), the player's own, or AUTO, which goes down a step when the graphics chip cannot keep up.
#include <stdbool.h>
typedef enum { GRAPHICS_AUTO, GRAPHICS_HIGH, GRAPHICS_MEDIUM, GRAPHICS_LOW, GRAPHICS_BATTERY, GRAPHICS_OWN, GRAPHICS_COUNT } Graphics;
#define GRAPHICS_STEPS 4                         // of AUTO: high, medium, low, low with an even smaller picture
void graphics_choose(int which);                 // fills in what belongs to it (g_layout), and uses it
void graphics_own(void);                         // one thing was changed by hand
void graphics_use(void);                         // what g_layout says, from the next picture on; main thread
void graphics_step(int step);                    // AUTO only, any thread
int graphics_size(void);                         // 0: 960x544, 1: 720x408, 2: 640x368; any thread
