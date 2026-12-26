#pragma once
#include <stdbool.h>
#include <stdint.h>
void shop_setup(uintptr_t app);                  // the crystal shop's packs for nothing
bool shop_double_ready(void), shop_double(void *world);
void shop_double_set(void *world, bool to);
