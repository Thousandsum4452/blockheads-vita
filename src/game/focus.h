#pragma once
// Menus with buttons. One of the things that can be touched is the selected one: it glows, the D-pad or the left stick goes to
// the next, X presses it as a finger would. That works in every screen of the game, because it only needs to know what is drawn
// (spots.c) and which buttons a pop-up has (ui.c).
#include "scene.h"
bool focus_setup(void);
typedef enum { WINDOW_NONE, WINDOW_LIGHT, WINDOW_FULL } FocusWindow;       // light: one that only tells how something goes on
FocusWindow focus_window(const Scene *s);        // in a world: which kind of the game's windows is open
void focus_tick(Scene *s);                       // for a menu or a full window; s->ui may be NULL: the main menu
void focus_light(Scene *s);                      // for a light one: takes what it needs out of the Scene, the rest is for the world
bool focus_close_window(const Scene *s, bool only_look);                    // Circle, while the world has the buttons: a window without any; false: there is none
void focus_lost(void);                           // nothing to select at the moment
bool focus_draw(void);                           // false: what could be selected is gone from the picture just drawn, so no word about it either
bool focus_window_size(void *ui, float zoom, const float at[2], uint32_t size[2]);                     // of the open window with its middle there (floats, as bits)
bool focus_window_top(void *ui, float zoom, float x, float *top);           // how high (in blocks) the small windows over a head or a bench reach; false: there are none
void focus_watch(void);                          // at every tick, before all others
void focus_clear(const Scene *s);                // the small windows that only tell something: away, so that a tap in the world counts
void focus_hide(const Scene *s);                 // closes what is open, as a tap beside it does: whoever stood at a chest lets go of it
bool focus_window_again(const Scene *s);          // the view goes to the open window once more; false: there is none that stands in the world
