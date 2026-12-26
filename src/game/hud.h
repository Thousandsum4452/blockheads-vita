#pragma once
// What lies over the world: all of it hidden for films ("No HUD"), and a small line at the top with the clock, the place or the speed.
#include "scene.h"
#include "game.h"
void hud_setup(uintptr_t app);
void hud_buttons(Scene *s);                      // first of all: Select held and Start: no HUD on or off; Select held and Triangle: the film camera
void hud_tick(const Scene *s, bool playing);     // at the end of a tick; playing: out in the world, nothing is open
bool hud_hidden(void);
void hud_marker(int x, int y, bool used);        // where the marker is. With no HUD it is only seen for a moment after it moved
bool hud_marker_hidden(void);
bool hud_took(TouchKind kind, TouchPoint p);     // a finger on something that is there but cannot be seen: true, nothing happens
void hud_say(const char *text);                  // a few words at the bottom for two seconds
const char *hud_words(void);                     // those, or NULL
extern bool g_hud_save;                         // the battery is nearly empty: save soon (autosave.c)
void hud_draw(void);                             // over the picture
