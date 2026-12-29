#pragma once
// The blocks of the world that are ready to be drawn: when they have to be built again (ground.c).
#include <stdbool.h>
#include <stdint.h>
void ground_setup(uintptr_t app, int width, int parts, int zoom);          // after linking; offsets of World's fields
void ground_forget(void);                                                  // another world, or none: stops the building and gives the memory back
typedef struct { unsigned built, aside, spared, us, why[4], early, waited, dark_was, dark_is; } GroundUse;         // blocks built since the last call; how many of them by another processor; those that would have come out the same; how long it took; why not aside: the map is shown, the block is new, a neighbour is not loaded, what stands in it is not
GroundUse ground_use(void);
bool ground_is_copy(const void *world);                                    // the world a helper builds from: nothing may be loaded into it
char *ground_nothing(void);                                                // what it gets then: a part of the world with nothing but air
