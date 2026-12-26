#pragma once
// The backups of a world, one step at a time, on the menu's own background: make one, pick one, go back to it (or open it as a world of
// its own, or delete it), and one question to be sure. The work itself is in setup/worlds.h.
#include <stdbool.h>
#include <stdint.h>
void backups_show(const char *world, const char *name);                    // its ID and its name
bool backups_open(void);
void backups_tick(bool menu);                    // at every tick, open or not: what the work has come to. menu: no world is open
void backups_before_creative(const char *world); // creative mode is switched on: a backup first, without a screen
bool backups_before_rules(const char *world);    // the same before custom rules, but it waits until it is made. False: there is none
