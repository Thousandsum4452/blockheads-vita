#pragma once
// Shaders and pictures the game looks up by name for every single thing it draws (names.c).
#include <stdint.h>
void names_setup(uintptr_t app);                 // after linking
void names_thread(void);                         // said by the thread that draws, once
