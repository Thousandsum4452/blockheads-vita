#pragma once
// Fixes inside the game's libraries, applied after linking and before their start-up code (patches.c).
#include <stdbool.h>
void patches_apply(void);

void *patch_send(void *obj, const char *message);  // Objective-C: [obj message]
void *patch_send1(void *obj, const char *message, void *with);        // [obj message:with]
