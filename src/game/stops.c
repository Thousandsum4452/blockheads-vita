// See stops.h.
#include "stops.h"
#include "autosave.h"
#include "ground.h"
#include "../android/bionic.h"
#include "../core/log.h"
#include "../core/waits.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
static uint32_t g_long_us = 120000;              // three or four pictures long: that can be seen
#define SETTLE_US 4000000                        // a world that was just opened may take its time
static uint32_t g_us[STOPS], g_n[STOPS];         // of the picture that is being made
void took(int what, uint64_t since) { g_us[what] += (uint32_t)(plat_us() - since); g_n[what]++; }
// Three functions of the game that do a lot at once. Loading a part of the world loads its neighbours: only the outermost call counts.
#define SAVE 0x555a84
#define LAND 0x5b4a00
#define THINGS 0x5b3e78
#define COMMIT 0x663044                          // the open transaction of a database is closed: its changes go to the card
#define CHESTS 0x9593d8                          // portal chests, kept outside the world
#define SOUND 0xb620a0                           // -[MJSound initWithFile:]: a sound is read the first time it is heard
static void *(*g_save)(void *, void *), *(*g_things)(void *, void *, void *, int);
static uint32_t (*g_land)(void *, void *, void *, int, int, int, int);
static void *save(void *self, void *cmd) { uint64_t t = plat_us(); void *r = g_save(self, cmd); took(STOP_SAVE, t); return r; }
static uint32_t (*g_commit)(void *, void *), (*g_chests)(void *, void *);
static void *(*g_sound)(void *, void *, void *);
static uint32_t commit(void *self, void *cmd) { uint64_t t = plat_us(); uint32_t r = g_commit(self, cmd); took(STOP_COMMIT, t); return r; }
static uint32_t chests(void *self, void *cmd) { uint64_t t = plat_us(); uint32_t r = g_chests(self, cmd); took(STOP_CHESTS, t); return r; }
static void *sound(void *self, void *cmd, void *file) { uint64_t t = plat_us(); void *r = g_sound(self, cmd, file); took(STOP_SOUND, t); return r; }
// What the world does when a square goes, and the way to a goal (at most 32 steps a picture). Light and sunlight say it themselves.
#define DIG 0x576878                             // -[World removeTileAtWorldX:worldY:...], the longest of the three
#define PATH 0xc9deb0                            // -[PathCreator updatePath]
static uint32_t (*g_dig)(void *, void *, int, int, int, int, void *, int, int, int, int), (*g_path)(void *, void *);
static uint32_t dig(void *self, void *cmd, int x, int y, int contents, int front, void *who, int only, int only_front, int tell, int keep) {
    const uint64_t t = plat_us();
    const uint32_t r = g_dig(self, cmd, x, y, contents, front, who, only, only_front, tell, keep);
    took(STOP_DIG, t);
    return r;
}
static uint32_t path(void *self, void *cmd) { const uint64_t t = plat_us(); const uint32_t r = g_path(self, cmd); took(STOP_PATH, t); static int say = -1; if (say < 0) say = plat_is_bench() && getenv("BH_WAY"); if (say && plat_us() - t > 500) LOGI("way", "%u us", (unsigned)(plat_us() - t)); return r; }
static int g_deep;
static uint32_t land(void *self, void *cmd, void *part, int x, int y, int around, int create) {
    if (ground_is_copy(self)) return 0;
    uint64_t t = plat_us();
    g_deep++;
    uint32_t r = g_land(self, cmd, part, x, y, around, create);
    if (!--g_deep) took(STOP_LAND, t); else g_n[STOP_LAND]++;
    return r;
}
static void *things(void *self, void *cmd, void *part, int surface) {
    uint64_t t = plat_us();
    void *r = g_things(self, cmd, part, surface);
    if (plat_us() - t > 200 && !g_deep) took(STOP_THINGS, t);
    return r;
}
void stops_picture(void) {
    static uint64_t last, waits_were[WAITS], playing_since, ran_were;
    static unsigned told, all, longest;
    const uint64_t now = plat_us(), us = now - last;
    uint32_t w[WAITS];
    const uint64_t ran_now = bionic_drawing_thread_us(), ran = ran_now - ran_were;
    ran_were = ran_now;
    for (int i = 0; i < WAITS; i++) { uint64_t v = waits(i); w[i] = (uint32_t)((v - waits_were[i]) / 1000); waits_were[i] = v; }
    if (!autosave_playing()) playing_since = 0; else if (!playing_since) { playing_since = now; all = longest = 0; }
    if (last && playing_since && now - playing_since > SETTLE_US && us > g_long_us && us < 60000000) {
        all++;
        if (us / 1000 > longest) longest = (unsigned)(us / 1000);
        #define MS(what) (unsigned)(g_us[what] / 1000)
        if (told++ < 300) LOGI("stop", "a picture took %u ms (this thread had a processor for %u of them): the world %u, drawing %u; in there: saving %u (to the card %u, portal chests %u), %u sounds read %u, %u parts of the world loaded %u, what stands in them %u, ground %u (%u built here), menus and buttons %u, beforehand for later pictures %u, fingers and keys given to the game %u, %u squares taken away %u, sunlight %u, %u lamps %u, finding a way %u; waiting for files %u, shaders %u, pictures %u",
                               (unsigned)(us / 1000), (unsigned)(ran / 1000), MS(STOP_UPDATE), MS(STOP_RENDER), MS(STOP_SAVE), MS(STOP_COMMIT), MS(STOP_CHESTS), g_n[STOP_SOUND], MS(STOP_SOUND), g_n[STOP_LAND], MS(STOP_LAND), MS(STOP_THINGS), MS(STOP_GROUND), g_n[STOP_GROUND], MS(STOP_BUTTONS), MS(STOP_AHEAD), MS(STOP_INPUT), g_n[STOP_DIG], MS(STOP_DIG), MS(STOP_SUN), g_n[STOP_LIGHT], MS(STOP_LIGHT), MS(STOP_PATH), w[WAIT_FILES], w[WAIT_SHADERS], w[WAIT_TEXTURES]);
    }
    memset(g_us, 0, sizeof g_us); memset(g_n, 0, sizeof g_n);
    last = now;
}
void stops_setup(uintptr_t app) {
    if (plat_is_bench() && getenv("BH_STOP")) g_long_us = (uint32_t)atoi(getenv("BH_STOP")) * 1000;
    static const struct { uint32_t at; void *with, *original; const char *name; } hooks[] = { { SAVE, (void *)save, &g_save, "saveAll" }, { LAND, (void *)land, &g_land, "loadPhysicalBlock" }, { THINGS, (void *)things, &g_things, "loadDynamicObjects" },
        { COMMIT, (void *)commit, &g_commit, "finishBulkTransaction" }, { CHESTS, (void *)chests, &g_chests, "saveAnyPendingDataToDisk" }, { SOUND, (void *)sound, &g_sound, "initWithFile" },
        { DIG, (void *)dig, &g_dig, "removeTile" }, { PATH, (void *)path, &g_path, "updatePath" } };
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) {
        const uint32_t *at = (const uint32_t *)(app + hooks[i].at);
        if ((at[0] & 0xffff4800u) != 0xe92d4800u || ((at[1] & 0xfffff000u) != 0xe28db000u && at[1] != 0xe1a0b00du)) { LOGW("stop", "%s is not the code expected (%08x %08x)", hooks[i].name, (unsigned)at[0], (unsigned)at[1]); continue; }
        *(void **)hooks[i].original = so_hook_arm_keep(app + hooks[i].at, hooks[i].with);
    }
}
