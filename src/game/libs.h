#pragma once
// The game's libraries, read packed from the APK (libs.c).
#include <stddef.h>
void libs_begin(const char *const *names, int n);                // starts reading; the APK must be open (vfs_init)
void *libs_take(int i, size_t *size);            // number i, unpacked, for the caller to free; in order. NULL: read its own file instead
void libs_end(void);
