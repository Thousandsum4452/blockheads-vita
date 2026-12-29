#pragma once
// The sky, the stars, the sun, the moon and the clouds are painted first by the game, and then the ground over them: under the ground all of that work of the
// graphics chip is thrown away. Here the game's calls for them are kept back (a tape, queue.h) until the solid part of the ground is there, and then made
// with a depth behind everything: the chip looks for each pixel whether something solid is in front of it and only paints where nothing is. That is decided
// by the very picture that is being made, not by what we know about the world: a wall that is gone in this picture has the sky behind it in this picture.
#include <stdbool.h>
#include <stdint.h>
extern bool g_cover_off;                         // settings.txt, behindmenu=draw: the world is drawn behind a large menu, too
extern bool g_behind_off;                        // settings.txt, sky=first
void behind_setup(uintptr_t app);
