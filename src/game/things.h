#pragma once
// Benches, chests, lamps, columns, loose items: the game asks each of them with every picture, twice. Most have nothing to do (things.c).
#include <stdint.h>
void things_setup(uintptr_t app);                // after linking and objc_setup()
