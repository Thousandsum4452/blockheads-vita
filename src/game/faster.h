#pragma once
// Shorter ways for a few small functions the game calls thousands of times per picture (faster.c).
#include <stdint.h>
void faster_setup(uintptr_t app);                // after linking, before the libraries start
int faster_check(void *world);                   // for the bench: new answers against the old functions; returns the number of differences
