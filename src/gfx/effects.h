#pragma once
// The game's effects (rain, snow, fire, eggs, paintings, ...) are small programs for the graphics chip, 46 of them, and the Vita has to make each from
// its text: about a second, in the middle of the game, the first time one is needed. They are kept on the memory card (gl_vita.c), so here all
// are made once, one after the other, before the game's first picture. The texts come from the player's own copy of the game.
#include <stdbool.h>
#include <stddef.h>
// folder: where the kept ones are. make: makes and keeps one; false: it cannot be made (the game will see that for itself). progress: may be NULL.
// Returns how many were made or looked up; 0 when all of that was done at an earlier start.
int effects_prepare(const char *folder, bool (*make)(const char *name, const char *vertex, const char *fragment), void (*progress)(int done, int all));
void effects_text(const char *text, unsigned long picture);                // the bench, BH_EFFECTS=1: the game has just asked for this one
char *effects_file(const char *name, const char *kind);                    // the text of one, ".vsh" or ".fsh", from the player's copy; to be freed
