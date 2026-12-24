#pragma once
// Where the time of a picture goes, for the log: there is no profiler for a real Vita. The world's life (update), making the picture
// (render), and of that the graphics library with its draws.
#include <stdbool.h>
#include <stdint.h>
typedef struct { float update_ms, render_ms, draws_ms; unsigned draws; } Parts;                    // of one picture, on average since the last call
void parts_setup(uintptr_t app);
Parts parts_use(void);
