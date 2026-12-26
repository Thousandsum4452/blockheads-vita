#pragma once
// Playing by touch alone: what otherwise only the Vita's buttons can do gets a button on the screen. SAVE & QUIT takes the place of
// "Links..." in the pause menu and CLOSE GAME that of "More games!" on the world screen (both only open web pages, which an app on
// the Vita cannot show). STORE ALL and THROW AWAY are there while the inventory or a chest has been opened with a finger. The
// option "Touch buttons" puts everything back as it was.
#include "scene.h"
#include "game.h"
void touch_buttons_setup(uintptr_t app);
void touch_buttons_pause(void *pause);            // a pause menu was just made
void touch_buttons_tick(const Scene *s, bool playing);                     // playing: out in the world by touch, nothing in the way
bool touch_buttons_took(TouchKind kind, TouchPoint p);                     // true: this finger was for one of them
void touch_buttons_forget(void);                  // the world is about to go
