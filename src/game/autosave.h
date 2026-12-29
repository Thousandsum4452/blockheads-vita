#pragma once
// When the world is saved. The game collects every change and writes them together, each time complete, after every 61
// pictures: the changed blocks and twice half a megabyte of text about the world. Every second, on the thread that draws,
// that costs the Vita a large part of its speed. Here it happens every 20 seconds, shortly after the player stops doing
// something, and when the game is paused. (The game itself also saves when a world or the app is left.)
#include <stdbool.h>
#include <stdint.h>
void autosave_setup(uintptr_t app);              // after linking
void autosave_tick(void *view_controller);       // on the game's main thread, 60 times a second
void autosave_hurry(void);                       // everything, with the next picture: the PS button was pressed; any thread
void autosave_input(void);                       // the player did something; any thread
uint32_t autosave_idle_ms(void);                 // how long ago that was
bool autosave_busy(void);                        // pieces of a save are being written, a few with every picture
bool autosave_playing(void);                     // a world is open and loaded
