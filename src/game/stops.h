#pragma once
// Why did a picture take so long? A line in the log for every one that took more than 120 ms while playing, with what was done in it.
#include <stdint.h>
enum { STOP_UPDATE, STOP_RENDER, STOP_SAVE, STOP_LAND, STOP_THINGS, STOP_GROUND, STOP_BUTTONS, STOP_AHEAD, STOP_COMMIT, STOP_CHESTS, STOP_SOUND, STOP_INPUT, STOP_LIGHT, STOP_SUN, STOP_DIG, STOP_PATH, STOPS };
void stops_setup(uintptr_t app);                 // after linking
void took(int what, uint64_t since_us);          // the thread that draws did this since plat_us() was that
void stops_picture(void);                        // a picture is finished
