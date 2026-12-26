#pragma once
// The "Classic look": the small pictures of the first version of the game instead of the large ones, which need 54 MB of video memory and 16 MB of
// main memory while they are read.
#include "scene.h"
void look_tick(const Scene *s);
bool look_ready(void);
bool look_classic(void);                         // what he chose
void look_set(bool classic);
typedef enum { LOOK_DONE, LOOK_BUSY, LOOK_WAITS } LookState;               // BUSY: it is done after the next picture, and takes seconds. WAITS: no room while this world is open
LookState look_state(void);
bool look_ask(void);                             // true once: there is no room now, and the player should know
