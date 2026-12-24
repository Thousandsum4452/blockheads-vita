#pragma once
// Quick draw: L and R stop at the first slot of each basket only, the one beside the basket, and that slot is gold instead of blue.
#include "scene.h"
#define QUICK_PART 0                             // of a basket's four
void quick_gold(const Scene *s);                 // at every tick in a world, on the thread that draws
