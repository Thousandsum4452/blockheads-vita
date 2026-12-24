#pragma once
// The screen where the player changes what each stick and button does. It lies over the game's pause menu, works with
// buttons and by touch, and is painted with the pop-ups (ui.c). All calls on the game's main thread.
#include <stdbool.h>
#include <stdint.h>
void controls_screen_show(void);
bool controls_screen_open(void);
void controls_screen_buttons(uint32_t pressed, uint32_t held, float dt);   // bits as in game/controls.h
void controls_screen_touch(int kind, float x, float y);                    // kind: TouchKind
void controls_screen_paint(void);                                          // from ui_draw(), with ui.h's painting
