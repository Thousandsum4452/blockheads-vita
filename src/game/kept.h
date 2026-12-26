#pragma once
// The buttons that lie around the world: the round ones with a portrait of each Blockhead (17 draws each, a small person is dressed for it), and his slots.
// The game works all of it out again for every picture, a sixth of its thread's time in a busy place, and nearly always the outcome is the same. Here the
// calls it makes for a button are written down once (a tape, queue.h) and made again from that. A button is drawn by the game itself again
//   - at once, when anything in it is not as it was after the last time (chosen, pressed, another item, moved, flashing ...),
//   - and in any case every fourth picture or so, a few of them with each picture: people move, get hurt, and it becomes dark.
#include <stdbool.h>
#include <stdint.h>
extern bool g_kept_off;                          // settings.txt, hud=each
void kept_setup(uintptr_t app);
void kept_picture(void);                         // once a picture
typedef struct { unsigned drawn, repeated; } KeptUse;
KeptUse kept_use(void);                          // since the last call
