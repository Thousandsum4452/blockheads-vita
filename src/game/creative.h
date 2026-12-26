#pragma once
// Creative mode, a switch for each world (Controls, Options; kept in <data folder>/creative.txt). In such a world Triangle opens a
// chest with every object of the game, eight pages by kind, and the player's own slots beside it: Triangle takes a full stack, X one
// piece, L and R turn the page, and the picker walks from the one into the other. Nobody gets hurt, hungry or tired there, tools do not wear out and digging takes no time: the game has rules of its own for all of that
// but the last two, meant for servers. They are only switched on in memory, so the saved world stays an ordinary one.
#include "game.h"
#include "scene.h"
bool creative_setup(uintptr_t app);
bool creative_world(void);                       // the open world has it switched on
void creative_switch(void);                      // on or off, for the open world
bool creative_has(const char *id);               // any world, by its ID
void creative_mark(const char *id, bool on);     // one that is not open
void creative_tick(const Scene *s);              // at every tick; s->ui NULL: no world is open
void creative_rules_shown(bool on);              // the list of custom rules is open: it shows the world's own, and what he changes there is kept
void creative_forget(void);                      // the world is about to go (farewell.c)

bool creative_open(void);                        // the chest with everything
void creative_show(const Scene *s, bool by_touch);
void creative_hide(const Scene *s);              // s: NULL when the world is gone. His slots close with it, unless bag.c still has them
void creative_buttons(Scene *s);                 // the buttons are for the chest
void creative_hints(void);
bool creative_mine(void);                        // it is open, and the picker is in the player's own slots (bag.c)
int creative_way(void);                          // where the chest is, seen from there: -1 left, 1 right
void creative_enter(float y, int turn);          // the picker goes there; turn: to the page before or after
bool creative_took(TouchKind kind, TouchPoint p);                          // true: this finger was for the chest
void creative_touch_tick(Scene *s);              // while it is open: does what was tapped
