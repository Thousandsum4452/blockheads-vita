#pragma once
// The Vita's graphics chip calculates twice as fast with half as many digits, and it fetches a picture without waiting when the place to look is known
// beforehand. The game's effects say where few digits are enough (lowp), but vitaGL has to drop that. So the eight that paint nearly all of the screen
// are written anew here: the same sums, with 16 bits where colours are meant (they end as 8 bits), and the places worked out per corner, not per pixel.
// Nothing of the game's text is in here: names and lists are taken from the player's own copy, and only when that is the text we know.
#include <stdbool.h>
#include <stddef.h>
#define LEAN 8
int lean_find(const char *name);                 // which one of ours belongs to this effect; -1: none
char *lean_text(int which, const char *text, bool fragment);               // to be freed; NULL: the text is not the one we know
void lean_allow(int which);                      // it could be made: from now on it is used
char *lean_for(const char *text);                // what the game wants to use: ours in its place, or NULL. To be freed
char *lean_simple(int which, const char *text, bool fragment);             // the same without rough and shining blocks; NULL: this one has no such version
bool lean_has_simple(int which);
void lean_allow_simple(int which);
bool lean_simple_allowed(int which);
int lean_which(const char *text, bool *fragment);                          // which effect this is a half of; -1: none of ours
extern const char *const lean_sums;              // the calculations, for vitaGL to put before each text that uses them
