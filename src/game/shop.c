// The game's shop for time crystals sells through Google Play, which is long gone for it: its buttons say "..." for ever, and nothing is
// changed about that. Only the two buttons for advertisements are taken away: there are none here.
#include "shop.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"

#define FIELDS(F) F(TCUI, freeOffersButton) F(TCUI, heyzapTestButton) F(TCUI, freeOffersTextView)
FIELDS(DECLARE_FIELD)
static void *(*g_init)(void *, void *, void *, void *, void *, int);
static void (*g_render)(void *, void *, uint32_t);

static void no_ads(void *self) {                 // the offers were advertisements; the other one is a test button their makers left in
    void *dead[2] = { AT(void *, self, TCUI_freeOffersButton), AT(void *, self, TCUI_heyzapTestButton) };
    for (int i = 0; i < 2; i++) if (dead[i]) { SEND(dead[i], "setHidden:", 1); SEND(dead[i], "setEnabled:", 0); }
}
static void *shop_init(void *self, void *cmd, void *delegate, void *window, void *cache, int need) {              // -[TCUI initWithDelegate:...]
    self = g_init(self, cmd, delegate, window, cache, need);
    if (!self) return self;
    no_ads(self);
    if (AT(void *, self, TCUI_freeOffersTextView)) SEND(AT(void *, self, TCUI_freeOffersTextView), "setString:", objc_text(" "));
    return self;
}
static void shop_render(void *self, void *cmd, uint32_t dt) {
    static void *was;
    static int n;
    if (self != was || ++n % 30 == 0) { was = self; no_ads(self); }        // the game may show them again
    g_render(self, cmd, dt);
}

void shop_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    const uint32_t at[2] = { 0xb5aa88, 0xb5e470 };
    for (int i = 0; i < 2; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("shop", "not the code expected; the buttons for advertisements stay"); return; }
    *(void **)&g_init = so_hook_arm_keep(app + at[0], (void *)shop_init);
    *(void **)&g_render = so_hook_arm_keep(app + at[1], (void *)shop_render);
}
