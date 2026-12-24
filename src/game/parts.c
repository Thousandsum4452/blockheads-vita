// See parts.h.
#include "parts.h"
#include "stops.h"
#include "../gfx/still.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"

static void (*g_update)(void *, void *, uint32_t, uint32_t), (*g_render)(void *, void *, uint32_t);
static uint32_t g_update_us, g_render_us, g_pictures;                      // written by the drawing thread only; a torn moment does not matter here
static void update(void *self, void *cmd, uint32_t dt, uint32_t accurate) {                          // -[GameView update:accurateDT:]
    uint64_t t = plat_us();
    g_update(self, cmd, dt, accurate);
    g_update_us += (uint32_t)(plat_us() - t);
    took(STOP_UPDATE, t);
}
static void render(void *self, void *cmd, uint32_t dt) {                  // -[GameView render:]
    uint64_t t = plat_us();
    g_render(self, cmd, dt);
    g_render_us += (uint32_t)(plat_us() - t);
    took(STOP_RENDER, t);
    g_pictures++;
}
Parts parts_use(void) {
    static uint32_t u, r, n;
    uint32_t nu = g_update_us, nr = g_render_us, nn = g_pictures;
    float k = nn > n ? 0.001f / (float)(nn - n) : 0;
    Parts p = { (float)(nu - u) * k, (float)(nr - r) * k, 0, 0 };
    u = nu; r = nr; n = nn;
    p.draws_ms = still_draws(&p.draws);
    return p;
}
void parts_setup(uintptr_t app) {
    if (*(const uint32_t *)(app + 0x9259c0) != 0xe92d4df0u || *(const uint32_t *)(app + 0x9290b0) != 0xe92d4df0u) return;
    *(void **)&g_update = so_hook_arm_keep(app + 0x9259c0, (void *)update);
    *(void **)&g_render = so_hook_arm_keep(app + 0x9290b0, (void *)render);
}
