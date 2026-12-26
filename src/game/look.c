// See look.h. Main thread only.
#include "look.h"
#include "fast_png.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"

#define FIELDS(F) F(WorldUI, cache) F(GameView, mainMenuUI) F(MainMenuUI, cache) F(CPCache, cache)
FIELDS(DECLARE_FIELD)
#define VIDEO_MB 57                              // of video memory for the large pictures with their smaller copies
static const char *g_large;                      // the game's own switch
static void *g_cache, *g_world;
static int g_wanted = -1;                        // classic: 1
static int g_soon;                               // pictures until it is done, so that he sees "one moment"
static void *g_refused;                          // there was no room with this world open
static bool g_ask;
static void *(*g_push)(void);
static void (*g_pop)(void *);

static bool now_classic(void) { return g_large && !*g_large; }
bool look_ready(void) { return g_large && g_cache; }
bool look_classic(void) { return g_wanted >= 0 ? g_wanted : now_classic(); }
LookState look_state(void) { return g_wanted < 0 ? LOOK_DONE : g_refused ? LOOK_WAITS : LOOK_BUSY; }
bool look_ask(void) { const bool a = g_ask; g_ask = false; return a; }
static void keep(const char *key, bool is) {     // among the game's own settings
    static void *(*get)(const char *);
    if (!get) *(void **)&get = so_symbol_any("objc_getClass");
    void *c = get ? get("NSUserDefaults") : NULL, *d = c ? SEND(c, "standardUserDefaults") : NULL, *k = objc_text(key);
    if (d) SEND(d, "setBool:forKey:", is, k);
    SEND(k, "release");
}
// -[CPCache changeHDTextures:] sends updateForChangeToTexturePack to every picture there is. The ones that were read stay in memory until all of
// them are done: three times 16 MB, and with a world open there is not that much. (Until 0.11.2 the new look therefore had to wait for the main
// menu, and even there it did not always come.) Here each picture is let go before the next one is read, so one place of 16 MB is enough. The two
// that need it come first, because the place may be video memory, which the others want.
static bool new_look(void) {
    if (plat_video_free_mb() < VIDEO_MB) { LOGI("look", "%u MB of video memory free, the large pictures need %d", plat_video_free_mb(), VIDEO_MB); return false; }
    if (!fast_png_area_open()) return false;
    void *all = AT(void *, g_cache, CPCache_cache), *pool = g_push(), *keys = SEND(all, "allKeys");
    const int n = count_of(keys);
    *(char *)g_large = 1;
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < n; i++) {
            void *key = SEND(keys, "objectAtIndex:", i);
            const char *name = SEND(SEND(key, "description"), "UTF8String");
            if ((name && (strstr(name, "TileMap") || strstr(name, "TileDestruct"))) != !round) continue;
            const uint64_t t = plat_us();
            void *inner = g_push();
            SEND(SEND(all, "objectForKey:", key), "updateForChangeToTexturePack");
            g_pop(inner);
            if (plat_us() - t > 100000) LOGI("look", "%s: %u ms", name ? name : "?", (unsigned)((plat_us() - t) / 1000));
        }
        fast_png_area_close();
    }
    g_pop(pool);
    return true;
}
static bool do_it(bool classic) {
    const uint64_t t = plat_us();
    if (classic != now_classic()) {
        if (classic) SEND(g_cache, "changeHDTextures:", 0); else if (!new_look()) return false;
        LOGI("look", "%s look, in %u ms, %s", classic ? "classic" : "new", (unsigned)((plat_us() - t) / 1000), g_world ? "in a world" : "in the main menu");
    }
    return true;
}
void look_set(bool classic) {
    if (!look_ready()) return;
    keep("hdTexturesDisabled", classic);         // if he closes the game before it is done, it starts with it
    g_refused = NULL;
    g_wanted = classic;
    g_soon = classic ? 0 : 8;
    if (classic == now_classic()) g_wanted = -1;
}
void look_tick(const Scene *s) {
    static int state;
    int missing = 0;
    if (!state) {
        FIELDS(FIND_FIELD)
        g_large = so_symbol_any("HD_TEXTURES");
        *(void **)&g_push = so_symbol_any("objc_autoreleasePoolPush"); *(void **)&g_pop = so_symbol_any("objc_autoreleasePoolPop");
        state = missing || !g_large || !g_push || !g_pop ? -1 : 1;
        if (state < 0) { g_large = NULL; LOGW("look", "not the code expected; the look stays as it is"); }
    }
    if (state < 0) return;
    void *menu = s->view && !s->world ? AT(void *, s->view, GameView_mainMenuUI) : NULL;
    g_world = s->world;
    g_cache = s->wui ? AT(void *, s->wui, WorldUI_cache) : menu ? AT(void *, menu, MainMenuUI_cache) : NULL;
    if (g_fast_png_area) fast_png_area_close();  // it was still in use at the end
    if (g_refused && g_refused != g_world && menu) { g_refused = NULL; g_soon = 60; }                    // back in the menu: once more, when the world has given its memory back
    if (g_wanted < 0 || !g_cache || g_refused || g_soon-- > 0) return;
    if (do_it(g_wanted)) { g_wanted = -1; ui_changed(); return; }
    if (g_world) { g_refused = g_world; g_ask = true; ui_changed(); LOGW("look", "no room for the large pictures in this world; they come in the main menu"); }
    else { static int said; if (said++ < 3) LOGW("look", "no room for the large pictures yet"); g_soon = 180; }
}
