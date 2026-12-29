// See behind.h. The game's drawing thread only.
#include "behind.h"
#include "../core/log.h"
#include "../gfx/measure.h"
#include "../gfx/queue.h"
#include "../gfx/still.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool g_behind_off, g_cover_off;
uintptr_t g_behind_from_next, g_behind_end_next, g_behind_show_next;       // where the game's code goes on (patches.S)
extern void behind_from(void), behind_end(void), behind_show(void);
static void (*g_array_on)(unsigned), (*g_off)(unsigned), (*g_unit)(unsigned);                 // the game's own way to these
static bool g_runs;
static GqTape *g_sky;

#define ROOM (96 * 1024)                         // the stars are 32 KB
#define FAR MEASURE_FAR                             // the ground is in front of this for every distance of the camera, an empty place (1) is not
void glDepthRangef(float, float); void glDepthFunc(int);
extern int g_depth_func;
static void far_away(GqWord yes) {               // on the thread that draws. The sky, the sun and the clouds all lie at that one depth: each may cover the one before (GL_LEQUAL)
    if (yes) { glDepthRangef(FAR, FAR); glDepthFunc(0x0203); } else { glDepthRangef(0, 1); glDepthFunc(g_depth_func); }
}

// The bench, BH_BEHIND=1: the ground goes on a tape as well, and each picture that is looked at is made both ways from the same calls: the sky first, and
// behind. Every pixel must be the same.
void bench_same_picture(int which) __attribute__((weak));                  // 0: empty it, 1: remember it, 2: compare
static bool g_both;
extern bool g_tape_takes_all;                    // the new shape of the ground, too: that is the picture that matters most
static void bench_step(GqWord which) { bench_same_picture((int)which); }

static bool no_cover(void) {                     // the bench, BH_NOCOVER=1: never; 2: only in every second picture, so that two in a row can be compared
    static int is = -1;
    static unsigned n;
    if (is < 0) is = plat_is_bench() && getenv("BH_NOCOVER") ? atoi(getenv("BH_NOCOVER")) : 0;
    return g_cover_off || is == 1 || (is == 2 && (++n & 1));
}
__attribute__((used)) void behind_from_c(void) {                          // before the sky, instead of its first call
    if (g_sky) { gq_tape_drop(g_sky); g_sky = NULL; }                      // cannot be: nobody showed the last one
    if (!no_cover()) ui_before_world();
    if (!g_behind_off && gq_on() && !gq_tape_runs()) { still_forget(); g_runs = gq_tape_begin(ROOM); }
    g_array_on(0);
}
__attribute__((used)) void behind_end_c(void) {                           // after the clouds
    if (g_runs) {
        g_runs = false;
        if ((g_sky = gq_tape_end(false))) gq_tape_play(g_sky, TAPE_STATE);                    // what the ground finds switched on is as ever
        still_forget();
        if (g_both && g_sky) g_tape_takes_all = gq_tape_begin(8 << 20);
    }
    g_off(0x0BE2 /* GL_BLEND */);
}
__attribute__((used)) void behind_show_c(void) {                          // the solid ground is there; what is seen through comes next
    g_unit(0x84c0 /* GL_TEXTURE0 */);
    if (!g_sky) return;
    if (g_both) {
        GqTape *ground = gq_tape_end(false);
        g_tape_takes_all = false;
        if (!ground) printf("BH_BEHIND: a picture that could not be made twice\n");
        if (ground) {
            static const char order[] = "0SG10TGB2";
            for (const char *p = order; *p; p++) switch (*p) {
                case 'S': gq_tape_play(g_sky, TAPE_ALL); break;
                case 'T': gq_tape_play(g_sky, TAPE_STATE); break;
                case 'G': gq_tape_play(ground, TAPE_ALL); break;
                case 'B': gq_post((void *)far_away, 1, (const GqWord[]){ 1 }); gq_tape_play(g_sky, TAPE_ALL); gq_post((void *)far_away, 1, (const GqWord[]){ 0 }); break;
                default: gq_post((void *)bench_step, 1, (const GqWord[]){ (GqWord)(*p - '0') });
            }
            gq_tape_drop(ground);
        }
    }
    gq_post((void *)far_away, 1, (const GqWord[]){ 1 });
    gq_tape_play(g_sky, TAPE_ALL);
    gq_post((void *)far_away, 1, (const GqWord[]){ 0 });
    gq_tape_drop(g_sky);
    g_sky = NULL;
    overlay_state_tell();
}

void behind_setup(uintptr_t app) {
    if (plat_is_bench() && getenv("BH_SKY_FIRST")) g_behind_off = true;
    g_both = plat_is_bench() && getenv("BH_BEHIND") && bench_same_picture;
    if (g_behind_off) { LOGI("behind", "the sky is painted first, by settings.txt"); return; }
    // movw r0, #0; bl glEnableVertexAttribArray | bl glDisable; movw r0, #1 | movw r0, #0x84c0; bl glActiveTexture
    static const struct { uint32_t at, first, second; void *to; uintptr_t *next; } p[3] = {
        { 0x58e5ec, 0xe3000000u, 0, (void *)behind_from, &g_behind_from_next },
        { 0x591c1c, 0, 0xe3000001u, (void *)behind_end, &g_behind_end_next },
        { 0x597e90, 0xe30804c0u, 0, (void *)behind_show, &g_behind_show_next } };
    static const uint32_t stub[3] = { 0x1c2d5c, 0x1c2c48, 0x1c2dc8 };      // where those calls go
    *(void **)&g_array_on = so_symbol_any("__wrap_glEnableVertexAttribArray");
    *(void **)&g_off = so_symbol_any("__wrap_glDisable");
    *(void **)&g_unit = so_symbol_any("__wrap_glActiveTexture");
    bool ok = g_array_on && g_off && g_unit;
    for (int i = 0; i < 3 && ok; i++) {
        const uint32_t *w = (const uint32_t *)(app + p[i].at);
        const int call = p[i].first ? 1 : 0;
        const uint32_t from = p[i].at + (uint32_t)call * 4, bl = 0xeb000000u | (((stub[i] - from - 8) >> 2) & 0xffffffu);
        ok = w[call] == bl && w[!call] == (p[i].first ? p[i].first : p[i].second);
    }
    if (!ok) { LOGW("behind", "not the code expected; the sky is painted first"); return; }
    for (int i = 0; i < 3; i++) {
        const uint32_t jump[2] = { 0xe51ff004u /* ldr pc, [pc, #-4] */, (uint32_t)(uintptr_t)p[i].to };
        *p[i].next = app + p[i].at + 8;
        plat_code_write((void *)(app + p[i].at), jump, sizeof jump);
        plat_flush_code((void *)(app + p[i].at), sizeof jump);
    }
    LOGI("behind", "the sky is painted behind the ground");
}
