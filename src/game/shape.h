#pragma once
// The shape of a world (how high the ground is in every column, where lakes, trees, animals and plants begin) is kept after the first time it was
// worked out: the game does it anew each time a world opens, more than 4 seconds for a wide one on the Vita.
#include <stdint.h>
void shape_setup(uintptr_t app);
