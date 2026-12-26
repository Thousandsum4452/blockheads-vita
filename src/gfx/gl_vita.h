#pragma once
// vitaGL set up for this game. gfx_start() runs on the thread that will draw (the game's main thread).
#include "../loader/symbols.h"
#include <stdbool.h>
extern const SymEntry g_gl_vita_syms[];
extern void (*g_gfx_programs)(int linked);       // told after each shader program is ready
bool gfx_start(int width, int height, int keep_free);     // keep_free: bytes of main memory vitaGL must leave
void gfx_effects(void (*progress)(int done, int all));    // after that, before the game's first picture: makes what the graphics chip will need, once
void gfx_show(void);
void gfx_picture(int step);                      // 0: 960x544, 1: 720x408, 2: 640x368, stretched over the screen by the display; any thread
float gfx_chip_ms(void);                         // the graphics chip's time for one picture, looked at every 20 seconds (0: not yet)
unsigned gfx_video_free_mb(void), gfx_main_free_mb(void);
