#pragma once
// Starting The Blockheads the way its Android app does (Apportable's Java code, read from the APK).
#include <stdbool.h>
#include <stdint.h>
#define GAME_LIBRARIES 25
const char *game_library(int i);                // "v", "cxx", ... in loading order; NULL after the last
extern void (*g_game_progress)(const char *what, float fraction);        // while game_load() works
extern void (*g_game_on_main_thread)(void);     // set before game_load: runs first on the game's main thread
typedef struct { const char *lib_dir; int width, height; int fps; } GameSetup;    // fps: 30, or anything else for as many as go, up to the screen's 60
bool game_load(const GameSetup *s);              // load, link and initialise the 25 libraries
bool game_start(void);                           // the iOS app's main() on its own thread, then the activity's life cycle

void game_background(bool away);                 // true: the user leaves (the game saves); false: comes back

// Input, from any thread; queued for the game's main thread, which takes it in game_tick() (Java's MainThread.tick()).
void game_tick(void);
typedef enum { TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP, TOUCH_CANCEL } TouchKind;
typedef struct { int id; float x, y; } TouchPoint;                       // screen pixels
void game_touch(TouchKind kind, const TouchPoint *p, int count);         // several points only for MOVE and CANCEL
unsigned game_fingers(void);                      // those the game has on its screen now, a bit for each; ours as well. Main thread
void game_own_touch(TouchKind kind, TouchPoint p);                       // from our buttons: does not count as the player using the screen
void game_key(int android_key, bool down);                               // e.g. 4 = back

// How it goes, over the last 120 pictures (worst_us: longest work for one picture since the last call).
typedef struct { float fps, work_ms; int aim; uint32_t worst_us; unsigned count; } GameSpeed;      // count: goes up with every new measurement
GameSpeed game_speed(void);
void *game_view_controller(void);                 // the game's EvolutionViewController, for study tools
void game_swap_took(uint64_t us);                // the platform's swap reports how long it waited for the screen
void game_aim(int fps);                          // 30, or anything else for up to 60; main thread
