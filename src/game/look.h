#pragma once
// The "Classic look": the small pictures of the first version of the game instead of the large ones. The large ones need 56 MB of video
// memory; when so much is not free with a world open, the choice is kept and done as soon as the player is back in the menu.
#include "scene.h"
void look_tick(const Scene *s);
bool look_ready(void);
bool look_classic(void);                         // what he chose
bool look_waits(void);                           // it is not done yet
void look_set(bool classic);
