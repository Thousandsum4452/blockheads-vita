#pragma once
// The game's camera. A phone keeps the picture in its photos; here it becomes a PNG file in the folder "photos", written by a thread.
#include "../loader/symbols.h"
#include <stdint.h>
extern const SymEntry g_photo_syms[];            // OpenGL's reading back, watched
void photo_setup(uintptr_t app);                 // after linking
const char *photo_words(const char *message);    // what the pop-up says instead of "saved to your photos"
