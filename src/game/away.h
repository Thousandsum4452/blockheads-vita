#pragma once
// The Vita asleep, or its home screen, with a world open. A phone tells the game when it comes back, and the game lets the time that went
// by happen to those who sleep, get better or have work to do ("While you were away, ..."). The Vita simply stops an app and lets it go on,
// so that time was lost, while it did count after closing the game. Here the game is told the same as on a phone.
#include <stdint.h>
void away_setup(void);
void away_picture(void *controller);             // before every picture, on the game's main thread
