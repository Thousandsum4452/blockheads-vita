#pragma once
// What the thread that draws has been waiting for, in microseconds since the start. Only for the log: it tells why something takes long.
#include <stdint.h>
enum { WAIT_FILES, WAIT_SHADERS, WAIT_TEXTURES, WAITS };
void waits_here(void);                           // this is the thread that draws
void waited(int what, uint64_t since_us);        // since plat_us() was that; from any thread, others are not counted
uint64_t waits(int what);
