// See look.h. Main thread only.
#include "look.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdlib.h>

#define FIELDS(F) F(WorldUI, cache) F(GameView, mainMenuUI) F(MainMenuUI, cache)
FIELDS(DECLARE_FIELD)
static const char *g_large;                      // the game's own switch
static void *g_cache;
static bool g_world;
static int g_wanted = -1;                        // classic: 1
static int g_waited;                             // pictures in the menu without room for it

static bool now_classic(void) { return g_large && !*g_large; }
bool look_ready(void) { return g_large && g_cache; }
bool look_waits(void) { return g_wanted >= 0; }
bool look_classic(void) { return g_wanted >= 0 ? g_wanted : now_classic(); }
static void do_it(bool classic) {
    const uint64_t t = plat_us();
    g_wanted = -1;
    if (classic == now_classic()) return;
    SEND(g_cache, "changeHDTextures:", !classic);
    LOGI("look", "%s look, in %u ms", classic ? "classic" : "new", (unsigned)((plat_us() - t) / 1000));
}
static void keep(const char *key, bool is) {     // among the game's own settings
    static void *(*get)(const char *);
    if (!get) *(void **)&get = so_symbol_any("objc_getClass");
    void *c = get ? get("NSUserDefaults") : NULL, *d = c ? SEND(c, "standardUserDefaults") : NULL, *k = objc_text(key);
    if (d) SEND(d, "setBool:forKey:", is, k);
    SEND(k, "release");
}
// The large pictures are 16 MB each, and the game holds on to the ones it has just read until all of them are done: three at a time. With a world
// open there is not that much left in one piece (0.11.1 on a real Vita: 104 of 144 MB in use, and it was out of memory at the second one). So
// the new look only comes in the main menu, and there not before the world has given its memory back.
static bool room_for_large(void) {
    void *p[3];
    bool all = true;
    for (int i = 0; i < 3; i++) all &= (p[i] = malloc((16u << 20) + 4096)) != NULL;
    for (int i = 0; i < 3; i++) free(p[i]);
    return all;
}
void look_set(bool classic) {
    if (!look_ready()) return;
    if (classic == now_classic()) { g_wanted = -1; keep("hdTexturesDisabled", classic); return; }
    if (!classic && (g_world || !room_for_large())) {
        g_wanted = classic;
        g_waited = 0;
        keep("hdTexturesDisabled", classic);     // if he closes the game before that, it starts with it
        LOGI("look", "the new look waits for the menu");
        return;
    }
    do_it(classic);
}
void look_tick(const Scene *s) {
    static int state;
    int missing = 0;
    if (!state) { FIELDS(FIND_FIELD) g_large = so_symbol_any("HD_TEXTURES"); state = missing || !g_large ? -1 : 1; if (state < 0) g_large = NULL; }
    if (state < 0) return;
    void *menu = s->view && !s->world ? AT(void *, s->view, GameView_mainMenuUI) : NULL;
    g_world = s->world != NULL;
    g_cache = s->wui ? AT(void *, s->wui, WorldUI_cache) : menu ? AT(void *, menu, MainMenuUI_cache) : NULL;
    if (g_wanted < 0 || !menu || !g_cache) return;
    if (g_wanted || room_for_large()) do_it(g_wanted);
    else if (++g_waited == 600) { LOGW("look", "no room for the large pictures; they come with the next start"); g_wanted = -1; }
}
