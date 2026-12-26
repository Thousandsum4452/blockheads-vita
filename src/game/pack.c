// What the game saves is packed (gzip), 64 KB for every block of 32 x 32 squares that changed. The game asks zlib for its middle level, and
// that is most of the half second a big save takes: 11 million cycles a block. libdeflate's quickest level writes the same kind of file ten
// times as fast. It is a little bigger; the game and a phone read it like any other. Unpacking, when a part of the world comes into view,
// goes through the same library.
#include "pack.h"
#include "objc.h"
#include "../../libs/libdeflate/libdeflate.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PACK 0xac7ccc                            // -[NSData gzipDeflate]
#define UNPACK 0xac800c                          // -[NSData gzipInflate]
#define LEVEL 1
static void *(*g_pack)(void *, void *), *(*g_unpack)(void *, void *);
static void *g_data, *g_mutable;                 // NSData and NSMutableData
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static bool classes(void) {
    if (g_data && g_mutable) return true;
    void *(*named)(const char *) = (void *(*)(const char *))so_symbol_any("objc_getClass");
    g_data = named("NSData"); g_mutable = named("NSMutableData");
    return g_data && g_mutable;
}
// Bench, BH_PACK=1: both ways, there and back, must give the same.
static void bench_pack(void *self, void *cmd, const void *in, size_t n, void *mine) {
    static int on = -1, times, wrong;
    static size_t bytes, ours, theirs;
    if (on < 0) on = plat_is_bench() && getenv("BH_PACK") != NULL;
    if (!on) return;
    void *back = g_unpack(mine, NULL), *old = g_pack(self, cmd);
    size_t m = back ? (size_t)SEND(back, "length") : 0;
    times++; bytes += n; ours += (size_t)SEND(mine, "length"); theirs += (size_t)SEND(old, "length");
    wrong += m != n || memcmp(SEND(back, "bytes"), in, n) != 0;
    if (times % 10 == 0 || wrong) printf("BH_PACK: %d packed, %d wrong; %u KB became %u, with the game's own way %u\n", times, wrong, (unsigned)(bytes >> 10), (unsigned)(ours >> 10), (unsigned)(theirs >> 10));
}
// ---- ahead of a save -----------------------------------------------------------------------------------------------
// Which blocks a save will write is known (DynamicWorld's worldChangedMacroPositions). When one is due they are copied, two in a picture, and
// packed by another processor. The save itself then only looks whether the squares are still the same.
#define AHEAD 24
#define SQUARES 65536
typedef struct { uint8_t *copy; void *packed; size_t got; int state; } Ahead;                    // state: 1 copied, 2 packed, 3 it did not work
static Ahead g_ahead[AHEAD];
static int g_nahead, g_nplan, g_calls, g_running;
static struct { int x, y; } g_plan[AHEAD];
static unsigned g_hits, g_misses;
static pthread_mutex_t g_am = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_less = PTHREAD_COND_INITIALIZER;
static bool g_busy;
static void *packer(void *arg) {
    plat_helper_thread("packing");
    (void)arg;
    struct libdeflate_compressor *c = libdeflate_alloc_compressor(LEVEL);
    pthread_mutex_lock(&g_am);
    for (;;) {
        Ahead *a = NULL;
        for (int i = 0; i < g_nahead && !a; i++) if (g_ahead[i].state == 1) a = &g_ahead[i];
        if (!a) { pthread_cond_wait(&g_more, &g_am); continue; }
        g_busy = true;
        pthread_mutex_unlock(&g_am);
        const size_t need = c ? libdeflate_gzip_compress_bound(c, SQUARES + 5) : 0;
        void *room = need ? malloc(need) : NULL;
        const size_t got = room ? libdeflate_gzip_compress(c, a->copy, SQUARES + 5, room, need) : 0;
        void *small = got ? malloc(got) : NULL;
        if (small) memcpy(small, room, got);
        free(room);
        pthread_mutex_lock(&g_am);
        a->packed = small; a->got = got; a->state = small ? 2 : 3;
        g_busy = false;
        pthread_cond_broadcast(&g_less);
    }
    return NULL;
}
void pack_forget(void) {
    if (!g_calls) return;                        // (a plan may have been empty; without forgetting it there would never be another)
    pthread_mutex_lock(&g_am);
    for (int i = 0; i < g_nahead; i++) if (g_ahead[i].state == 1) g_ahead[i].state = 3;
    while (g_busy) pthread_cond_wait(&g_less, &g_am);
    for (int i = 0; i < g_nahead; i++) { free(g_ahead[i].copy); free(g_ahead[i].packed); }
    memset(g_ahead, 0, sizeof g_ahead);
    g_nahead = g_nplan = g_calls = 0;
    pthread_mutex_unlock(&g_am);
}
bool pack_ahead(void *world) {
    static const int *changed, *dynamic, *parts, *width;
    if (!g_pack) return true;
    if (!changed) {
        changed = objc_field("DynamicWorld", "worldChangedMacroPositions"); dynamic = objc_field("World", "dynamicWorld"); parts = objc_field("World", "macroTiles"); width = objc_field("World", "worldWidthMacro");
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 128 * 1024);
        g_running = changed && dynamic && parts && width && !pthread_create(&t, &a, packer, NULL);
        pthread_attr_destroy(&a);
        if (!changed) changed = &g_running;      // not again
    }
    if (g_running != 1) return true;
    const char *d = *(const char *const *)(const void *)((const char *)world + *dynamic), *p = *(const char *const *)(const void *)((const char *)world + *parts);
    const int w = *(const int *)(const void *)((const char *)world + *width);
    if (!d || !p) return true;
    if (!g_calls++) {
        const int *at = *(const int *const *)(const void *)(d + *changed), *end = *(const int *const *)(const void *)(d + *changed + 4);
        for (g_nplan = 0; at < end && g_nplan < AHEAD; at += 2) { g_plan[g_nplan].x = at[0]; g_plan[g_nplan++].y = at[1]; }
    }
    for (int k = 0; k < 2 && g_nahead < g_nplan; k++) {
        const int x = g_plan[g_nahead].x, y = g_plan[g_nahead].y;
        const char *g = (unsigned)y < 32 && (unsigned)x < (unsigned)w ? *(const char *const *)(const void *)(p + (y * w + x) * 20 + 4) : NULL;
        uint8_t *copy = g ? malloc(SQUARES + 5) : NULL;
        if (copy) { memcpy(copy, *(const void *const *)(const void *)(g + 8), SQUARES); copy[SQUARES] = (uint8_t)g[13]; memcpy(copy + SQUARES + 1, g + 24, 4); }                     // as -[WorldTileLoader savePhysicalBlock:...] puts it together
        pthread_mutex_lock(&g_am);
        g_ahead[g_nahead++] = (Ahead){ copy, NULL, 0, copy ? 1 : 3 };
        pthread_cond_signal(&g_more);
        pthread_mutex_unlock(&g_am);
    }
    bool done = g_nahead == g_nplan;
    pthread_mutex_lock(&g_am);
    for (int i = 0; i < g_nahead; i++) done = done && g_ahead[i].state != 1;
    pthread_mutex_unlock(&g_am);
    if (done || g_calls > 90) { LOGD("pack", "%d of %d changed parts packed ahead in %d pictures", g_nahead, g_nplan, g_calls); return true; }
    return false;
}
static void *packed_ahead(const void *in, size_t n) {
    void *made = NULL;
    if (plat_is_bench() && getenv("BH_AHEAD_SAY") && !g_nahead) printf("not ahead: %u bytes\n", (unsigned)n);
    if (n != SQUARES + 5 || !g_nahead) return NULL;
    pthread_mutex_lock(&g_am);
    for (int i = 0; i < g_nahead && !made; i++) if (g_ahead[i].state == 2 && !memcmp(g_ahead[i].copy, in, n)) made = SEND(g_data, "dataWithBytes:length:", g_ahead[i].packed, g_ahead[i].got);
    pthread_mutex_unlock(&g_am);
    if (made) g_hits++; else g_misses++;
    if (plat_is_bench() && getenv("BH_AHEAD_SAY")) printf("packed ahead %u, changed again since %u; %d of %d copied, %d calls\n", g_hits, g_misses, g_nahead, g_nplan, g_calls);
    return made;
}

static void *pack(void *self, void *cmd) {
    static struct libdeflate_compressor *c;
    static char *room;
    static size_t have;
    const size_t n = (size_t)SEND(self, "length");
    if (!n || n > 4 << 20 || !classes()) return g_pack(self, cmd);
    const void *in = SEND(self, "bytes");
    void *made = packed_ahead(in, n);
    if (made) { bench_pack(self, cmd, in, n, made); return made; }
    pthread_mutex_lock(&g_m);
    if (!c) c = libdeflate_alloc_compressor(LEVEL);
    size_t need = c ? libdeflate_gzip_compress_bound(c, n) : 0;
    if (need > have) { free(room); room = malloc(need); have = room ? need : 0; }
    if (need && have >= need) {
        size_t got = libdeflate_gzip_compress(c, in, n, room, have);
        if (got) made = SEND(g_data, "dataWithBytes:length:", room, got);
    }
    pthread_mutex_unlock(&g_m);
    if (!made) return g_pack(self, cmd);
    bench_pack(self, cmd, in, n, made);
    return made;
}
static void *unpack(void *self, void *cmd) {
    const size_t n = (size_t)SEND(self, "length");
    const uint8_t *in = n > 18 ? SEND(self, "bytes") : NULL;
    if (!in || in[0] != 0x1f || in[1] != 0x8b || !classes()) return g_unpack(self, cmd);
    const size_t size = in[n - 4] | in[n - 3] << 8 | in[n - 2] << 16 | (size_t)in[n - 1] << 24;     // the file says how long it was
    if (!size || size > 16 << 20) return g_unpack(self, cmd);
    struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
    void *made = d ? SEND(g_mutable, "dataWithLength:", size) : NULL;
    size_t got = 0;
    bool ok = made && libdeflate_gzip_decompress(d, in, n, SEND(made, "mutableBytes"), size, &got) == LIBDEFLATE_SUCCESS && got == size;
    libdeflate_free_decompressor(d);
    return ok ? made : g_unpack(self, cmd);
}
void pack_setup(uintptr_t app) {
    static const uint32_t start[2] = { 0xe92d4df0u, 0xe28db018u };          // push {r4-r8, sl, fp, lr}; add fp, sp, #24
    if (memcmp((const void *)(app + PACK), start, 8) || memcmp((const void *)(app + UNPACK), start, 8)) { LOGW("pack", "packing is not the code expected"); return; }
    *(void **)&g_pack = so_hook_arm_keep(app + PACK, (void *)pack);
    *(void **)&g_unpack = so_hook_arm_keep(app + UNPACK, (void *)unpack);
}
