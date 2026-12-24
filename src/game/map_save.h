#pragma once
// The pictures of the big map: written by a thread of ours (map_save.c), with a few lines in the log about how it goes.
#include <stdbool.h>
void map_save_setup(void);                       // once the libraries are running (it asks for a class)
void map_save_tick(void *world, bool shown);     // world: NULL while there is none; shown: the map is on the screen
extern unsigned g_map_asked, g_map_blocks, g_map_files, g_map_failed;                   // times a block was asked for its picture; blocks drawn for it; files written; files that could not be
