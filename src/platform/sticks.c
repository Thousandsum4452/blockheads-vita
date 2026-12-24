// See sticks.h.
#include "sticks.h"
#include <math.h>
#include <stdlib.h>

#define NEAR 40                                  // of 128: this close to the middle is a good rest
#define SHAKE 5                                  // a stick at rest still changes by a few
#define QUIET_US 250000                          // at rest in the middle for so long: all is well
#define FOUND_US 800000                          // at rest elsewhere, after sleep
#define DOUBT_US 4000000                         // at rest elsewhere, in the middle of the game

void stick_woke(Stick *s) { *s = (Stick){ .mid = { 128, 128 }, .still = { 128, 128 } }; }

static float part(int v, int mid) {              // of the way it can go in that direction, without the first fifth
    int d = v - mid, room = d > 0 ? 255 - mid : mid;
    float f = room < 48 ? 0 : (float)d / (float)room, a = fabsf(f);                             // no room: it cannot say anything there
    return a < 0.2f ? 0 : f / a * fminf(1, (a - 0.2f) / 0.8f);
}
bool stick_read(Stick *s, uint8_t x, uint8_t y, uint64_t now, bool doubt, float out[2]) {
    bool news = false;
    if (abs(x - s->still[0]) > SHAKE || abs(y - s->still[1]) > SHAKE || !s->since) { s->still[0] = x; s->still[1] = y; s->since = now ? now : 1; }
    uint64_t rest = now - s->since;
    bool centre = abs(x - 128) <= NEAR && abs(y - 128) <= NEAR, there = abs(x - s->mid[0]) <= SHAKE * 2 && abs(y - s->mid[1]) <= SHAKE * 2;
    if (centre && rest >= QUIET_US) {
        news = s->moved;
        s->moved = false; s->sure = true;
        s->mid[0] = s->mid[1] = 128;
    } else if (!centre && !(s->moved && there) && rest >= (s->sure ? DOUBT_US : FOUND_US) && (!s->sure || doubt)) {
        news = true;
        s->moved = s->sure = true;
        s->mid[0] = x; s->mid[1] = y;
    }
    out[0] = s->sure ? part(x, s->mid[0]) : 0;
    out[1] = s->sure ? -part(y, s->mid[1]) : 0;
    return news;
}
