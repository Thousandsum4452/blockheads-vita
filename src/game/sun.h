#pragma once
// Sunlight, when a square goes or comes: see sun.c.
#include <stdint.h>
typedef struct { unsigned runs, squares; } SunUse;
SunUse sun_use(void);
void sun_setup(uintptr_t app);
