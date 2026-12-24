// Bench only, BH_REBUILD=1: how often blocks of the world (32 x 32 squares) are built again for drawing, and which flag asked for it.
#include "../src/core/log.h"
#include "../src/loader/so_loader.h"
#include "../src/platform/platform.h"
#include <stdint.h>
#include <stdlib.h>
static void *(*g_org)(void *, void *, char *, void *, int, int, void *, void *);
static unsigned g_n[5], g_calls; static uint64_t g_us, g_from;
static void *reload(void *self, void *cmd, char *b, void *world, int wa, int sa, void *map, void *sky) {
    int f = b[0x17c] ? 0 : b[0x17d] ? 1 : b[0x17e] ? 2 : *(int *)(b + 0x180) == 1 || *(int *)(b + 0x180) == 2 ? 3 : 4;
    g_calls++; g_n[f]++;
    static int said; if (f < 4 && said++ < 60) LOGI("rebuild", "block %d,%d flags %d %d %d %d", *(int *)b, *(int *)(b + 4), b[0x17c], b[0x17d], b[0x17e], *(int *)(b + 0x180));
    extern char *g_study_block[64] __attribute__((weak));
    if (g_study_block) for (int i = 0; i < 64; i++) { if (g_study_block[i] == b) break; if (!g_study_block[i]) { g_study_block[i] = b; break; } }
    uint64_t t = plat_us();
    void *r = g_org(self, cmd, b, world, wa, sa, map, sky);
    if (f < 4) g_us += plat_us() - t;
    if (!g_from) g_from = t;
    if (t - g_from > 5000000) { LOGI("rebuild", "5 s: %u calls; asked by 17c %u, 17d %u, 17e %u, 180 %u; %u ms", g_calls, g_n[0], g_n[1], g_n[2], g_n[3], (unsigned)(g_us / 1000)); g_calls = g_n[0] = g_n[1] = g_n[2] = g_n[3] = g_n[4] = 0; g_us = 0; g_from = t; }
    return r;
}
void rebuild_trace(void) { if (getenv("BH_REBUILD")) g_org = so_hook_arm_keep((uintptr_t)so_symbol_any("_Z15tileIsTreeTrunkP4Tile") - 0xa11390 + 0xa1d730, (void *)reload); }
