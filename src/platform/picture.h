#pragma once
// How large the picture is drawn when the player leaves it to us ("auto"): as sharp as the screen, unless the graphics chip cannot
// keep up. Smaller only when that helps, and sharp again as soon as there is room. Called after every new measurement (2 seconds).
#include <stdbool.h>
typedef struct { int step, late, room, hold, calls, went; bool in_world; } Picture;            // starts as zero
// 0: high, 1: medium, 2: low, 3: low with the smallest picture (graphics.h). fps and aim: pictures a second; work and chip: milliseconds a picture of the processor and of the
// graphics chip (0: not measured since the last change).
int picture_step(Picture *p, bool in_world, float fps, float aim, float work, float chip);
