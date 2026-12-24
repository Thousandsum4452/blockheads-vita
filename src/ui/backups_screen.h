#pragma once
// The backups of a world: make one now, put one back as a second world, remove one (setup/worlds.h). Shown over the menu, the same way as
// the controls screen, for buttons and by touch.
#include <stdbool.h>
#include <stdint.h>
void backups_show(const char *world, const char *name);                    // its ID and its name
bool backups_open(void);
void backups_buttons(uint32_t pressed, uint32_t held, float dt);           // bits as in game/controls.h; also what the work has come to
void backups_touch(int kind, float x, float y);
void backups_paint(void);                        // from ui_draw()
void backups_before_creative(const char *world); // creative mode is switched on: a backup first, without a screen
