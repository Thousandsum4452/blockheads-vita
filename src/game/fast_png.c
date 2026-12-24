#include "fast_png.h"
#include "patches.h"
#include "png_read.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../core/waits.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The picture a thread opened last, waiting to be drawn. (No __thread variables: on the Vita they go through code this app
// does not use otherwise.)
typedef struct { uint32_t thread; void *image, *data; int w, h; char path[256]; } Last;       // data: the CFData with the pixels, kept until the drawing
static Last g_lasts[8];
static Last *last_of(bool take) {                // this thread's; take: or a free one. NULL: none
    uint32_t me = plat_thread_id(), none = 0;
    for (int i = 0; i < 8; i++) if (__atomic_load_n(&g_lasts[i].thread, __ATOMIC_ACQUIRE) == me) return &g_lasts[i];
    for (int i = 0; take && i < 8; i++, none = 0) if (__atomic_compare_exchange_n(&g_lasts[i].thread, &none, me, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return &g_lasts[i];
    return NULL;
}

// Reads a picture of at least 128x128 that is plain RGBA (png_read.c); NULL: leave it to the iOS layer.
static uint8_t *decode(const char *path, int *pw, int *ph) {
    int fd = vfs_open(path);
    VfsStat st;
    uint8_t *file = NULL, *px = NULL;
    if (fd < 0) return NULL;
    if (vfs_fstat(fd, &st) && st.size > 60 && st.size < 32u << 20 && (file = malloc(st.size))) {
        uint32_t have = 0;
        for (int r = 1; have < st.size && r > 0; have += r > 0 ? (uint32_t)r : 0) {
            r = vfs_read(fd, file + have, st.size - have < 1u << 18 ? st.size - have : 1u << 18);                     // in pieces, for others who read as well
            if (have < 24 && r >= 24 && (file[16] || file[17] || file[20] || file[21] || (file[18] == 0 && file[19] < 128) || (file[22] == 0 && file[23] < 128))) break;          // small ones are quick anyway
        }
        if (have == st.size) px = png_read(file, st.size, pw, ph);
    }
    free(file);
    vfs_close(fd);
    return px;
}

// ---- the big ones, ahead of time -------------------------------------------------------------------------------------------
// Four pictures of 2048 pixels take seconds, and it is known when they will be asked for: two at the start, two when the first
// world opens. A thread of ours reads them while the game is still busy with other things, on another core. The world also needs 9 MB of
// sounds; those are only brought into memory. All of it is done in the menu already, when the player gives us a second.
static const char *const g_sounds[] = { "rainLight", "wind", "rainHeavy", "rainUnderground", "bird1", "bird2", "bird3", "bird4", "bird5", "bird6", "bird7", "bird8", "bird9", "bird10", "bird11", "bird12", "bird13", "bird14", "crickets1", "crickets2" };
#define NSOUNDS (int)(sizeof g_sounds / sizeof g_sounds[0])
static int g_sounds_state;                       // as the pictures: AHEAD_NOT ...
static int g_reading;                            // threads at work
typedef struct { const char *name; int state, w, h; uint8_t *px; } Ahead;                     // state: see below
enum { AHEAD_NOT, AHEAD_WAITS, AHEAD_WORKS, AHEAD_READY, AHEAD_OVER };
static Ahead g_ahead[] = { { "HDTex/TileMap.png", 0, 0, 0, NULL }, { "HDTex/Items.png", 0, 0, 0, NULL }, { "HDTex/TileDestruct.png", 0, 0, 0, NULL }, { "HDTex/TileReflect.png", 0, 0, 0, NULL } };
#define NAHEAD 4
#define FOLDER GAME_PICTURES
static pthread_mutex_t g_ahead_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ahead_done = PTHREAD_COND_INITIALIZER;
static void *read_ahead(void *unused) {
    pthread_mutex_lock(&g_ahead_m);
    for (;;) {
        int i = 0;
        while (i < NAHEAD && g_ahead[i].state != AHEAD_WAITS) i++;
        if (i == NAHEAD) break;
        Ahead *a = &g_ahead[i];
        a->state = AHEAD_WORKS;
        pthread_mutex_unlock(&g_ahead_m);
        char path[160];
        int w = 0, h = 0;
        snprintf(path, sizeof path, FOLDER "%s", a->name);
        uint8_t *px = decode(path, &w, &h);
        pthread_mutex_lock(&g_ahead_m);
        a->px = px; a->w = w; a->h = h;
        a->state = px ? AHEAD_READY : AHEAD_OVER;
        pthread_cond_broadcast(&g_ahead_done);
    }
    const bool sounds = g_sounds_state == AHEAD_WAITS;
    if (sounds) g_sounds_state = AHEAD_WORKS;
    for (int i = 0; sounds && i < NSOUNDS && g_sounds_state == AHEAD_WORKS; i++) {
        char path[160];
        pthread_mutex_unlock(&g_ahead_m);
        snprintf(path, sizeof path, FOLDER "%s.wav", g_sounds[i]);
        vfs_ahead(path);
        pthread_mutex_lock(&g_ahead_m);
    }
    if (sounds && g_sounds_state == AHEAD_OVER) vfs_ahead_end();           // the world was there first
    g_reading--;
    pthread_mutex_unlock(&g_ahead_m);
    return unused;
}
bool fast_png_busy(void) { return __atomic_load_n(&g_reading, __ATOMIC_ACQUIRE) > 0; }
static void sounds_loaded(void) {                // the game has them all now
    pthread_mutex_lock(&g_ahead_m);
    g_sounds_state = AHEAD_OVER;
    vfs_ahead_end();
    pthread_mutex_unlock(&g_ahead_m);
}
void fast_png_ahead(bool world) {
    pthread_t t;
    pthread_attr_t attr;
    int first = world ? 2 : 0, n = 0;
    pthread_mutex_lock(&g_ahead_m);
    for (int i = first; i < first + 2; i++) if (g_ahead[i].state == AHEAD_NOT) { g_ahead[i].state = AHEAD_WAITS; n++; }
    if (n && world && g_sounds_state == AHEAD_NOT) g_sounds_state = AHEAD_WAITS;
    if (n) g_reading++;
    pthread_mutex_unlock(&g_ahead_m);
    if (!n) return;                              // the game keeps them, so once is enough
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    if (pthread_create(&t, &attr, read_ahead, NULL) == 0) pthread_detach(t);
    else { for (int i = first; i < first + 2; i++) g_ahead[i].state = AHEAD_OVER; g_reading--; }
    pthread_attr_destroy(&attr);
}
static uint8_t *from_ahead(const char *path, int *w, int *h) {             // NULL: not one of them; read it now
    const char *base = strrchr(path, '/');
    uint8_t *px = NULL;
    pthread_mutex_lock(&g_ahead_m);
    for (int i = 0; base && i < NAHEAD; i++) {
        Ahead *a = &g_ahead[i];
        if (strcmp(base, strrchr(a->name, '/'))) continue;
        size_t n = strlen(path), k = strlen(a->name);
        bool same = n > k && !strcmp(path + n - k, a->name);               // or its small sister, for the classic look
        if (a->state == AHEAD_WAITS) a->state = AHEAD_OVER;                // not begun yet: quicker here
        while (same && a->state == AHEAD_WORKS) pthread_cond_wait(&g_ahead_done, &g_ahead_m);
        if (a->state != AHEAD_READY) continue;
        if (same) { px = a->px; *w = a->w; *h = a->h; } else free(a->px);
        a->px = NULL;
        a->state = AHEAD_OVER;
    }
    pthread_mutex_unlock(&g_ahead_m);
    return px;
}

static struct {
    void *(*data)(void *); size_t (*width)(void *), (*height)(void *), (*stride)(void *); uint32_t (*info)(void *); void (*ctm)(float *, void *);      // of a drawing area in memory
    void *(*wrap)(void *, const void *, long, void *), *(*space)(void);
    void *(*image)(size_t w, size_t h, size_t bits, size_t pixel, size_t stride, void *space, uint32_t info, void *provider, const void *decode, int interpolate, int intent);
    const uint8_t *(*bytes)(void *);
    void (*release)(void *);
    void *(*retain)(void *);
    void (*set_pixels)(void *, void *, void *);  // SkBitmap::setPixels(pixels, colours)
    void **by_free;                              // kCFAllocatorMalloc: the pixels end with free()
} g_cg;
static void forget(Last *l) {
    if (l->data) g_cg.release(l->data);
    l->data = l->image = NULL;
    __atomic_store_n(&l->thread, 0, __ATOMIC_RELEASE);
}
static bool plain(void) {                        // the bench can go the old way, to compare
    const char *m = plat_is_bench() ? getenv("BH_PNG") : NULL;
    return m && !strncmp(m, "old", 3);
}

static void *(*g_open)(void *, void *, void *);  // -[UIImage initWithContentsOfFile:]
static void *on_open(void *self, void *cmd, void *path) {
    const char *p = path ? patch_send(path, "UTF8String") : NULL;
    size_t n = p ? strlen(p) : 0;
    Last *l = last_of(false);
    if (l) forget(l);
    if (n < 5 || n >= sizeof l->path || strcmp(p + n - 4, ".png") || strstr(p, "@2x")) return g_open(self, cmd, path);
    uint64_t t = plat_us();
    int w = 0, h = 0;
    uint8_t *px = plain() ? NULL : from_ahead(p, &w, &h);
    const bool ready = px != NULL;
    if (!px && !plain()) px = decode(p, &w, &h);
    if (!px) {
        self = g_open(self, cmd, path);
        if (plat_is_bench() && self && (l = last_of(true))) { l->image = patch_send(self, "CGImage"); strcpy(l->path, p); }
        return self;
    }
    void *space = g_cg.space(), *data = g_cg.wrap(NULL, px, (long)w * h * 4, *g_cg.by_free);
    void *image = g_cg.image((size_t)w, (size_t)h, 8, 32, (size_t)w * 4, space, 0x4001 /* R, G, B, A bytes, premultiplied */, NULL, NULL, 0, 0);
    // CGImageCreate() would copy the pixels (16 MB and more). It is given none, and the image gets ours: a CGImage holds its
    // SkBitmap at 8 and the data it keeps alive at 28 (libCoreGraphics + 0xa7ca0, checked in fast_png_setup).
    g_cg.set_pixels(((void **)image)[2], px, NULL);
    ((void **)image)[7] = g_cg.retain(data);
    self = patch_send1(self, "initWithCGImage:", image);
    g_cg.release(image); g_cg.release(space);
    if (self && (l = last_of(true))) { l->image = patch_send(self, "CGImage"); l->data = data; l->w = w; l->h = h; strcpy(l->path, p); }
    else g_cg.release(data);
    if ((t = plat_us() - t) > 200000 || ready) LOGI("png", "%s %s %u ms", strrchr(p, '/') ? strrchr(p, '/') + 1 : p, ready ? "was read ahead; waited" : "read in", (unsigned)(t / 1000));
    return self;
}

static void (*g_draw)(void *, uint32_t, uint32_t, uint32_t, uint32_t, void *);
static float number(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static bool draw_fast(const Last *l, void *ctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {            // whole, unscaled, into memory of the same kind
    uint8_t *to = g_cg.data(ctx);
    size_t stride = g_cg.stride(ctx), row = (size_t)l->w * 4;
    float m[6];
    if (!to || (int)g_cg.width(ctx) != l->w || (int)g_cg.height(ctx) != l->h || stride < row || g_cg.info(ctx) != 0x4001) return false;
    if (number(x) != 0 || number(y) != 0 || number(w) != (float)l->w || number(h) != (float)l->h) return false;
    g_cg.ctm(m, ctx);
    if (m[0] != 1 || m[1] != 0 || m[2] != 0 || m[3] != 1 || m[4] != 0 || m[5] != 0) return false;
    const uint8_t *from = g_cg.bytes(l->data);
    for (int i = 0; i < l->h; i++) memcpy(to + (size_t)i * stride, from + (size_t)i * row, row);
    return true;
}
static void on_draw(void *ctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *image) {     // CGContextDrawImage(context, rect, image)
    Last *l = image ? last_of(false) : NULL;
    if (l && l->image != image) l = NULL;
    if (!(l && l->data && draw_fast(l, ctx, x, y, w, h))) g_draw(ctx, x, y, w, h, image);
    if (l && plat_is_bench() && getenv("BH_PNG")) {                     // BH_PNG=old and BH_PNG=new must give the same list
        const uint8_t *px = g_cg.data(ctx);
        uint32_t sum = 2166136261u;
        for (size_t i = 0, n = px ? g_cg.stride(ctx) * g_cg.height(ctx) : 0; i < n; i++) sum = (sum ^ px[i]) * 16777619u;
        LOGI("png", "pixels %08x %s", sum, l->path);
    }
    if (l) forget(l);                          // only the first drawing after opening
}

static void (*g_load_step)(void *, void *);
static void load_step(void *self, void *cmd) {                             // -[World incrementalLoad]: a piece of the loading for each picture
    static void *world;
    static int step;
    static bool sounds;
    const uint64_t t0 = plat_us(), files = waits(WAIT_FILES), shaders = waits(WAIT_SHADERS), textures = waits(WAIT_TEXTURES);
    if (self != world) { world = self; step = 0; }
    step++;
    fast_png_ahead(true);
    g_load_step(self, cmd);
    const unsigned ms = (unsigned)((plat_us() - t0) / 1000);
    if (ms > (plat_is_bench() ? 15 : 300)) LOGI("load", "step %d of loading the world: %u ms; of that %u for files, %u for shaders, %u for textures", step, ms, (unsigned)((waits(WAIT_FILES) - files) / 1000), (unsigned)((waits(WAIT_SHADERS) - shaders) / 1000), (unsigned)((waits(WAIT_TEXTURES) - textures) / 1000));
    if (step == 6 && !sounds) { sounds = true; sounds_loaded(); }          // the fourth step loads them
}

void fast_png_setup(uintptr_t app) {
    uintptr_t open = app + 0x25fb7c, draw = (uintptr_t)so_symbol_any("CGContextDrawImage");
    void **const to[] = { (void **)&g_cg.data, (void **)&g_cg.width, (void **)&g_cg.height, (void **)&g_cg.stride, (void **)&g_cg.info, (void **)&g_cg.ctm, (void **)&g_cg.set_pixels,
                          (void **)&g_cg.space, (void **)&g_cg.image, (void **)&g_cg.wrap, (void **)&g_cg.bytes, (void **)&g_cg.release, (void **)&g_cg.retain, (void **)&g_cg.by_free };
    static const char *const name[] = { "CGBitmapContextGetData", "CGBitmapContextGetWidth", "CGBitmapContextGetHeight", "CGBitmapContextGetBytesPerRow", "CGBitmapContextGetBitmapInfo", "CGContextGetCTM",
        "_ZN8SkBitmap9setPixelsEPvP12SkColorTable", "CGColorSpaceCreateDeviceRGB", "CGImageCreate", "CFDataCreateWithBytesNoCopy", "CFDataGetBytePtr", "CFRelease", "CFRetain", "kCFAllocatorMalloc" };
    static const uint32_t open_code[2] = { 0xe92d4800u, 0xe1a0b00du }, draw_code[2] = { 0xe92d4830u, 0xe28db008u };
    static const uint32_t hold[2] = { 0xe5820008u /* str r0, [r2, #8] */, 0xe581001cu /* str r0, [r1, #0x1c] */ };
    uintptr_t make = (uintptr_t)so_symbol_any("_Z30_CGImageCreateWithNativeBitmapP8SkBitmapPK8__CFData");
    bool ok = draw && make && !memcmp((const void *)open, open_code, 8) && !memcmp((const void *)draw, draw_code, 8) && *(const uint32_t *)(make + 0x40) == hold[0] && *(const uint32_t *)(make + 0x5c) == hold[1];
    for (size_t i = 0; i < sizeof to / sizeof to[0]; i++) if (!(*to[i] = so_symbol_any(name[i]))) { LOGW("png", "no %s", name[i]); ok = false; }
    if (!ok) { LOGW("png", "not the code expected; pictures load the slow way"); return; }
    if (*(const uint32_t *)(app + 0x55bac8) >> 16 == 0xe92d) g_load_step = (void (*)(void *, void *))so_hook_arm_keep(app + 0x55bac8, (void *)load_step);
    g_draw = (void (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, void *))so_hook_arm_keep(draw, (void *)on_draw);
    g_open = (void *(*)(void *, void *, void *))so_hook_arm_keep(open, (void *)on_open);
}
