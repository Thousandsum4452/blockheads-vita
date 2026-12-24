#pragma once
#include <stdint.h>
void noise_setup(uintptr_t app);                 // after linking
int noise_check(int times);                      // for the bench: the same questions to the game's own code; how many answers differ
