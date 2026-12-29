// See graphics.h.
#include "graphics.h"
#include "controls.h"
#include "../core/log.h"
#include "../gfx/pairs.h"

typedef struct { int size; GfxParts p; } Set;                              // p: shine, glow, clouds, edges
static const Set g_sets[GRAPHICS_OWN] = {
    [GRAPHICS_AUTO] = { 0, { 1, 1, 1, 1 } }, [GRAPHICS_HIGH] = { 0, { 1, 1, 1, 1 } }, [GRAPHICS_MEDIUM] = { 0, { 0, 1, 1, 0 } },
    [GRAPHICS_LOW] = { 1, { 0, 0, 0, 0 } }, [GRAPHICS_BATTERY] = { 0, { 0, 0, 0, 0 } },
};
static int g_step, g_size, g_which;
static GfxParts g_parts = { 1, 1, 1, 1 };
static void now(void) {
    const int step = g_which == GRAPHICS_AUTO ? __atomic_load_n(&g_step, __ATOMIC_RELAXED) : 0;
    const Set *low = &g_sets[step >= 2 ? GRAPHICS_LOW : step == 1 ? GRAPHICS_MEDIUM : GRAPHICS_HIGH];
    gfx_parts(step ? low->p : g_parts);
    if (step) __atomic_store_n(&g_size, step == 3 ? 2 : low->size, __ATOMIC_RELAXED); else __atomic_store_n(&g_size, g_layout.picture > PICTURE_SHARP ? g_layout.picture - PICTURE_SHARP : 0, __ATOMIC_RELAXED);
}
void graphics_use(void) {
    static const char *const name[] = { "auto", "high", "medium", "low", "battery", "his own" };
    if (g_which != g_layout.graphics) __atomic_store_n(&g_step, 0, __ATOMIC_RELAXED);
    g_which = g_layout.graphics;
    g_parts = (GfxParts){ g_layout.shine, g_layout.glow, g_layout.clouds, g_layout.edges };
    now();
    LOGI("gl", "graphics: %s; size %d, shine %d, glow %d, clouds %d, edges %d", name[g_which], g_size, g_parts.shine, g_parts.glow, g_parts.clouds, g_parts.edges);
}
void graphics_choose(int which) {
    const int was = g_layout.graphics;
    g_layout.graphics = (uint8_t)which;
    if (which != GRAPHICS_OWN) {
        const Set *s = &g_sets[which];
        g_layout.picture = (uint8_t)(PICTURE_SHARP + s->size);
        g_layout.shine = s->p.shine; g_layout.glow = s->p.glow; g_layout.clouds = s->p.clouds; g_layout.edges = s->p.edges;
        if (which == GRAPHICS_BATTERY) { g_layout.fps = FPS_30; g_layout.battery = 1; } else if (was == GRAPHICS_BATTERY) g_layout.fps = FPS_60;
    }
    graphics_use();
}
void graphics_own(void) { g_layout.graphics = GRAPHICS_OWN; graphics_use(); }
void graphics_step(int step) { __atomic_store_n(&g_step, step, __ATOMIC_RELAXED); now(); }
int graphics_size(void) { return __atomic_load_n(&g_size, __ATOMIC_RELAXED); }
