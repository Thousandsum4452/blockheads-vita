#pragma once
// When a world is closed, what our threads still hold of it is given back while the world is still there.
#include <stdint.h>
void farewell_setup(uintptr_t app);
