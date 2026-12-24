#pragma once
// The blocks of the world that are ready to be drawn: when they have to be built again (ground.c).
#include <stdint.h>
void ground_setup(uintptr_t app, int width, int parts, int zoom);          // after linking; offsets of World's fields
void ground_forget(void);                                                  // another world, or none: stops the building and gives the memory back
typedef struct { unsigned built, aside, spared, us; } GroundUse;           // blocks built since the last call; how many of them by another processor; those that would have come out the same; how long it took
GroundUse ground_use(void);
