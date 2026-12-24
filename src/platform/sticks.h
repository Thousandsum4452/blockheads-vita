#pragma once
// A stick that pushes by itself. After the Vita has slept (or when a stick is worn) it can say "all the way up and to the right"
// while nobody touches it, and the marker flies off. So a stick is only believed once it has been seen at rest; and when it rests
// somewhere else than in the middle, that place becomes its middle.
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    bool sure;                                   // it has been seen at rest since it woke up
    bool moved;                                  // its middle is somewhere else than it should be
    uint8_t mid[2], still[2];                    // its middle; where it has been resting lately
    uint64_t since;                              // microseconds: when it came to rest there
} Stick;
void stick_woke(Stick *s);                       // at the start, and after sleep
// The raw position (0 to 255, y down) in, -1 to 1 out (y up). doubt: nobody holds this one still for seconds, so then it is a fault as
// well. True when it has just found out that its middle has moved, or is back.
bool stick_read(Stick *s, uint8_t x, uint8_t y, uint64_t now, bool doubt, float out[2]);
