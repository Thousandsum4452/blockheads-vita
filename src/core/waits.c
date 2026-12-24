#include "waits.h"
#include "../platform/platform.h"
static uint32_t g_thread;
static uint64_t g_us[WAITS];
void waits_here(void) { g_thread = plat_thread_id(); }
void waited(int what, uint64_t since) { if (g_thread && plat_thread_id() == g_thread) g_us[what] += plat_us() - since; }
uint64_t waits(int what) { return g_us[what]; }
