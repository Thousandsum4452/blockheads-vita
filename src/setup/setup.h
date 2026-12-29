#pragma once
// First start: takes the game's 25 libraries out of the user's own APK, <data folder>/game.apk (another *.apk there is renamed to
// that), into <data folder>/lib. Pictures, sounds and the rest stay in the APK and are read from there (src/android/vfs.c).
// Later starts only compare sizes. Nothing of the game is in this app.
#include <stdbool.h>
#include <stddef.h>

typedef enum { SETUP_OK, SETUP_NO_APK, SETUP_BAD_APK, SETUP_WRONG_VERSION, SETUP_NO_SPACE, SETUP_FAILED } SetupResult;
typedef void (*SetupProgress)(const char *what, float fraction);
SetupResult setup_run(SetupProgress progress, char *msg, size_t msgn);      // msg: what to tell the user if it is not SETUP_OK

// <data folder>/settings.txt; written with explanations if it is not there.
typedef struct { int fps; bool low_power, detailed_log, one_thread, old_windows, sky_first, hud_each, menu_all; } Settings;          // fps: 0 = automatic, 60, 30
Settings settings_load(void);
