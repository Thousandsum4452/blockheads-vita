#pragma once
// The page about a Blockhead (hold Triangle, or a tap on his picture): the crystals are in its corner, so that they can be reached with the buttons as well.
// Meanwhile the button for them at the top of the screen is gone.
#include "scene.h"
bool page_setup(uintptr_t app);
void page_tick(const Scene *s);
void page_forget(void);                          // the world is about to go
bool page_top(float *x, float *y);               // where the page about him begins on the screen (hud.c puts the clock there)
