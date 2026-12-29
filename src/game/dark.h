#pragma once
// Where nobody has been yet the world is black: a black cube of five sides for every square of it, 1024 squares to a block. That is up to 20,000
// corners for one block, and the graphics chip works each of them out for every picture. Here cubes that touch become one: large rectangles in
// front, and sides only where the dark ends. What is seen stays the same.
#include <stdint.h>
typedef struct { uint8_t x, y, z, w; } DarkCorner;
int dark_merge(DarkCorner *c, int sides);        // c: four corners for a side; how many sides are left (in the same place). What does not look like such cubes stays as it is
