#pragma once
// What the graphics may leave out, on the player's word (GRAPHICS in the video menu). Three of the game's effects have a second, simpler version
// (lean_simple); it is made beside the first one, and each value the game gives to the one goes to the other as well, so they can change
// places between two pictures. Three other effects are only a finish over the picture: their draws are left out.
#include "../loader/symbols.h"
#include <stdbool.h>
typedef struct { bool shine, glow, clouds, edges; } GfxParts;              // true: as the game has it
void gfx_parts(GfxParts p);                      // any thread; from the next picture on
void gfx_parts_picture(void);                    // the game's thread, before a picture
int gfx_parts_now(void);                         // changes when something else is left out; any thread
bool gfx_left_out(unsigned program);             // the game's thread: a draw with it is not wanted
// On the thread that draws:
void pair_shader(unsigned shader, const char *text);                       // the game's text, before anything is put in its place
void pair_linked(unsigned program, unsigned (*make)(unsigned like, const char *vertex, const char *fragment));      // make: a program of these two, with the arrays at the same numbers as in "like"; 0: not possible
void pair_gone(unsigned program);                // it is deleted
void pair_use(unsigned program);                 // instead of glUseProgram, for the game's own
extern const SymEntry g_pair_syms[];             // glUniform..., as the game calls them
