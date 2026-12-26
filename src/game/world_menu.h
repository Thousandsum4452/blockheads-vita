#pragma once
// The page of each world in the menu: a BACKUP button between "Options..." and "Play" (ui/backups_screen.c). It is one of the game's
// own buttons, made with the look of its neighbour, so buttons, sticks and fingers find it as they find the others.
#include "scene.h"
bool world_menu_setup(uintptr_t app);
void world_menu_made(void *menu);                 // the menu was just made: before its first picture
void world_menu_tick(const Scene *s);            // at every tick
void world_menu_added(const char *id);           // a world has come in: the menu reads its list again, and gives it a name of its own
void world_menu_changed(void);                   // one of them has changed: the menu reads its list again
