#pragma once
#include <stdint.h>
void light_world_gone(const void *world);          // its squares are gone; a light that is still there has nothing to take its light away from
void light_setup(uintptr_t app);                 // the light of torches and lamps, without the long stops
typedef struct { unsigned spread, same, slow; } LightUse;
extern LightUse g_light_use;                     // how often a light was worked out, and how often it did not have to be
