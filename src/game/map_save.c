// The big map is made of small pictures, one for each 32 x 32 squares: the ground is drawn into 32 x 32 pixels while its block is built
// (faster.c), and every now and then the game writes the new ones to saves/<world>/map/default as PNG files, in a queue of the
// system's (NSOperationQueue). On the Vita no picture ever got there and the map stayed black, while the same code works on the
// bench. So that queue is not used here: one thread of ours takes its work, in order. And until the map has been seen working on a
// real Vita, the log tells how far it got.
#include "map_save.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdlib.h>

#define FIELDS(F) F(World, saveQueue) F(World, latestMapData) F(World, mapPixelData) F(World, mapUpdateTimer) F(World, uiManager) F(UIManager, mapUI) F(MapUI, loadedCount) F(MapUI, loadedTextures) F(MapUI, texturesToLoad)
FIELDS(DECLARE_FIELD)
typedef struct Work { struct Work *next; void *block; } Work;
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER;
static Work *g_first, **g_last = &g_first;
static int g_waiting, g_running;                 // running: 0 not yet, 1 yes, -1 there is no thread
static unsigned g_given, g_done;
static void *g_queue;                            // the present world's
static void *(*g_copy)(const void *), (*g_release)(const void *), *(*g_push)(void), (*g_pop)(void *);
static void (*g_add)(void *, void *, void *);
static uint32_t (*g_count)(void *, void *);
unsigned g_map_asked, g_map_blocks, g_map_files, g_map_failed;

static void run(void *block) {
    void *pool = g_push ? g_push() : NULL;
    (*(void (**)(void *))((char *)block + 12))(block);                    // a block: class, flags, reserved, its function
    if (g_pop) g_pop(pool);
    g_release(block);
}
static void *worker(void *unused) {
    plat_helper_thread("the map");
    pthread_mutex_lock(&g_m);
    for (;;) {
        while (!g_first) pthread_cond_wait(&g_more, &g_m);
        Work *w = g_first;
        if (!(g_first = w->next)) g_last = &g_first;
        pthread_mutex_unlock(&g_m);
        run(w->block);
        free(w);
        pthread_mutex_lock(&g_m);
        g_waiting--;
        g_done++;
    }
    return unused;
}
static void add_block(void *self, void *cmd, void *block) {               // -[NSOperationQueue addOperationWithBlock:]
    if (!g_queue || self != g_queue || g_running < 0) { g_add(self, cmd, block); return; }
    pthread_mutex_lock(&g_m);
    if (!g_running) {
        pthread_attr_t a;
        pthread_t t;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 512 * 1024);
        g_running = pthread_create(&t, &a, worker, NULL) ? -1 : 1;
        pthread_attr_destroy(&a);
        if (g_running < 0) LOGW("map", "no thread for the map's pictures");
    }
    Work *w = g_running > 0 ? malloc(sizeof *w) : NULL;
    if (w) {
        *w = (Work){ NULL, g_copy(block) };
        *g_last = w;
        g_last = &w->next;
        g_waiting++;
        g_given++;
        pthread_cond_signal(&g_more);
    }
    pthread_mutex_unlock(&g_m);
    if (!w) g_add(self, cmd, block);
}
static uint32_t count(void *self, void *cmd) {                            // -[NSOperationQueue operationCount]: the game waits until all are done
    if (!g_queue || self != g_queue || g_running <= 0) return g_count(self, cmd);
    pthread_mutex_lock(&g_m);
    uint32_t n = (uint32_t)g_waiting;
    pthread_mutex_unlock(&g_m);
    return n;
}

void map_save_tick(void *world, bool shown) {
    static void *was;
    static uint64_t next;
    static int said;
    static bool shown_was;
    if (!World_saveQueue) return;
    if (world != was) { was = world; g_queue = world ? AT(void *, world, World_saveQueue) : NULL; next = plat_ms() + 30000; said = 0; }
    if (!world || (!shown && (plat_ms() < next || said >= 3))) { shown_was = false; return; }
    static uint64_t opened;
    if (shown && !shown_was) { shown_was = true; opened = plat_ms(); }
    if (shown && (!opened || plat_ms() - opened < 2500)) return;
    if (shown) opened = 0; else { said++; next = plat_ms() + 60000; }
    void *ui = AT(void *, world, World_uiManager), *map = ui ? AT(void *, ui, UIManager_mapUI) : NULL;
    LOGI("map", "%s: %u times asked, %u blocks drawn for it, %d wait to be written; given to our thread %u, done %u; files %u, failed %u; colours %s; loaded %d in %d rows, %d rows to load",
         shown ? "open" : "closed", g_map_asked, g_map_blocks, (&AT(int, world, World_latestMapData))[2], g_given, g_done, g_map_files, g_map_failed, AT(void *, world, World_mapPixelData) ? "yes" : "NO",
         map ? AT(int, map, MapUI_loadedCount) : -1, map ? (&AT(int, map, MapUI_loadedTextures))[2] : -1, map ? (&AT(int, map, MapUI_texturesToLoad))[2] : -1);
}

void map_save_setup(void) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    void *(*get)(const char *), *(*method)(void *, void *), *(*replace)(void *, void *);
    *(void **)&get = so_symbol_any("objc_getClass");
    *(void **)&method = so_symbol_any("class_getInstanceMethod");
    *(void **)&replace = so_symbol_any("method_setImplementation");
    *(void **)&g_copy = so_symbol_any("_Block_copy");
    *(void **)&g_release = so_symbol_any("_Block_release");
    *(void **)&g_push = so_symbol_any("objc_autoreleasePoolPush");
    *(void **)&g_pop = so_symbol_any("objc_autoreleasePoolPop");
    void *cls = get ? get("NSOperationQueue") : NULL, *add = cls && method ? method(cls, g_sel("addOperationWithBlock:")) : NULL, *n = add ? method(cls, g_sel("operationCount")) : NULL;
    if (missing || !n || !replace || !g_copy || !g_release || !g_push || !g_pop) { LOGW("map", "the map's pictures go the system's way"); World_saveQueue = NULL; return; }
    *(void **)&g_add = replace(add, (void *)add_block);
    *(void **)&g_count = replace(n, (void *)count);
    LOGI("map", "the map's pictures are written by our own thread");
}
