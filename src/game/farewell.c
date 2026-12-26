// See farewell.h. A workbench that a job of ground.c still held outlived its world; then it let go of its lamp, the lamp took its light away
// from squares that no longer existed, and the game stopped.
#include "farewell.h"
#include "bag.h"
#include "creative.h"
#include "ground.h"
#include "light.h"
#include "pack.h"
#include "page.h"
#include "sky.h"
#include "touch_buttons.h"
#include "../core/log.h"
#include "../loader/so_loader.h"

#define DEALLOC 0x5650d8                         // -[World dealloc]
static void (*g_dealloc)(void *, void *);
static void world_dealloc(void *self, void *cmd) {
    ground_forget();
    pack_forget();
    creative_forget();
    bag_forget();
    touch_buttons_forget();
    page_forget();
    sky_forget(self);
    g_dealloc(self, cmd);
    light_world_gone(self);
}
void farewell_setup(uintptr_t app) {
    if (*(const uint32_t *)(app + DEALLOC) != 0xe92d4df0u) { LOGW("game", "the end of a world is not the code expected"); return; }
    g_dealloc = (void (*)(void *, void *))so_hook_arm_keep(app + DEALLOC, (void *)world_dealloc);
}
