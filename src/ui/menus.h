#pragma once
// What the game's "Options" were, and more: audio, video, cheats, time and weather, as menus that look like the game's own (menu.h). They open
// from its pause menu and from the wheel in its main menu.
#include "../game/scene.h"
void menus_setup(uintptr_t app);
void menus_tick(const Scene *s);                 // at every tick, open or not
void menus_controls(void);                       // the button "Controls" (controls_screen.c)
