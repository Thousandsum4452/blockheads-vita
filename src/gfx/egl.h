#pragma once
#include "../loader/symbols.h"
extern const SymEntry g_egl_syms[];
extern void (*g_picture_done)(void);            // the bench: after each picture, on the game's thread
extern void (*g_show_picture)(void);             // the platform shows the finished picture (and waits for the screen)
int egl_swap(void);
