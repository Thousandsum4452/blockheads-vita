#pragma once
#include <stdbool.h>
// Brings parts of the world into memory shortly before they come into view (ahead.c).
void ahead_tick(void *view_controller);          // on the game's main thread, between two pictures
bool ahead_load(void *world, void *part, int x, int y);                     // one step for a part: its squares, or what stands on them
