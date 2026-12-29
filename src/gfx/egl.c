// The few EGL calls the game makes itself. There is one drawing context and it is always current.
#include "egl.h"
#include "pairs.h"
#include "queue.h"
#include "still.h"
#include "../game/controls.h"
#include "../game/kept.h"
#include "../game/game.h"
#include "../platform/platform.h"
#include "../ui/ui.h"

void (*g_show_picture)(void), (*g_picture_done)(void);
int egl_swap(void) {
    still_picture();
    kept_picture();
    controls_draw();
    ui_draw();                                   // the pop-ups go on top
    controls_draw_over();
    uint64_t t = plat_us();
    if (g_show_picture) gq_swap(g_show_picture);
    game_swap_took(plat_us() - t);
    if (g_picture_done) g_picture_done();
    gfx_parts_picture();
    return 1;
}
static void *one(void) { return (void *)0x1001; }
static int ok(void) { return 1; }
static int error(void) { return 0x3000; }        // EGL_SUCCESS
const SymEntry g_egl_syms[] = {
    SYM_AS("eglGetCurrentContext", one), SYM_AS("eglGetCurrentDisplay", one), SYM_AS("eglGetCurrentSurface", one),
    SYM_AS("eglSwapBuffers", egl_swap), SYM_AS("eglSwapInterval", ok), SYM_AS("eglGetError", error), SYM_END
};
