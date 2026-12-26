// The game's shop for time crystals sells through Google Play, which is long gone for it: its four buttons say "..." for ever. In
// this offline game each of them gives its pack for nothing instead. No purchase is made or pretended: the
// crystals go straight to the game's own counter. Double-Time (everything is made twice as fast) was sold there as well; it is
// switched on, and off again, with the game's own switch. Controls, "Crystal shop", puts all of it back as it was.
#include "shop.h"
#include "controls.h"
#include "objc.h"
#include "scene.h"
#include "../core/log.h"
#include "../loader/so_loader.h"

#define FIELDS(F) F(TCUI, buyButton) F(TCUI, inProgress) F(TCUI, freeOffersButton) F(TCUI, heyzapTestButton) F(TCUI, freeOffersTextView)
#define FIELDS2(F) F(CraftUI, world) F(CraftUI, craftButton) F(CraftUI, scrollingButtons) F(CraftUI, footerTextView) F(World, doubleTimeUnlocked)
FIELDS(DECLARE_FIELD)
FIELDS2(DECLARE_FIELD)
#define PACKS 4
static const int g_pack[PACKS] = { 200, 1200, 3000, 10000 };
static const char *g_check;                      // the counter only takes a change that comes with the MD5 of this and the new value plus 73
static void *(*g_init)(void *, void *, void *, void *, void *, int);
static void (*g_buy)(void *, void *, void *), (*g_render)(void *, void *, uint32_t);

// ---- Double-Time ----------------------------------------------------------------------------------------------------------
// The game keeps "bought" in the phone's safe place for passwords, reads it when a world opens, and has one function that
// switches it on: -[World purchaseDoubleTime]. Its only way there was the store.
#define SAFE_NAME "com.majicjungle.blockheads.doubletime"
static bool g_double, g_double_shop;             // on; there is a button for it in the shop
static void *the_class(const char *name) {
    static void *(*get)(const char *);
    if (!get) *(void **)&get = so_symbol_any("objc_getClass");
    return get ? get(name) : NULL;
}
static bool double_kept(void) {
    void *safe = the_class("SFHFKeychainUtils"), *name = objc_text(SAFE_NAME), *error = NULL;
    void *said = safe ? SEND(safe, "getPasswordForUsername:andServiceName:error:", name, name, &error) : NULL;
    SEND(name, "release");
    return said && !error && INT(said, "intValue") != 0;
}
static void double_set(void *world, bool to) {
    if (to && world) SEND(world, "purchaseDoubleTime");                    // the game does all of it
    else {
        void *safe = the_class("SFHFKeychainUtils"), *name = objc_text(SAFE_NAME), *value = objc_text(to ? "1" : "0"), *error = NULL;
        if (safe) SEND(safe, "storeUsername:andPassword:forServiceName:updateExisting:error:", name, value, name, 1, &error);
        SEND(name, "release"); SEND(value, "release");
        if (world) AT(char, world, World_doubleTimeUnlocked) = to;
    }
    g_double = to;
    game_sound(to ? "fanfare.wav" : "click.wav", 1);
    LOGI("shop", "Double-Time is %s%s; kept: %s", to ? "on" : "off", world ? "" : " (from the menu)", double_kept() ? "on" : "off");
}

static void label(void *self) {                  // the store's answer (or its failure) may come at any time and write over it
    static void *text;
    if (!text) text = objc_text("FREE");
    void **b = &AT(void *, self, TCUI_buyButton);
    for (int i = 0; i < PACKS; i++) if (b[i]) { SEND(b[i], "setTitle:", text); SEND(b[i], "setEnabled:", 1); SEND(b[i], "setHidden:", 0); }
    AT(char, self, TCUI_inProgress) = 0;
    void *more = AT(void *, self, TCUI_freeOffersButton);                  // was for advertisements
    if (!g_double_shop || !more) return;
    static void *off, *is_on, *name;
    if (!off) { off = objc_text("FREE"); is_on = objc_text("ON"); name = objc_text("DOUBLE-TIME"); }
    SEND(more, "setTitle:", g_double ? is_on : off); SEND(more, "setEnabled:", 1); SEND(more, "setHidden:", 0);
    if (AT(void *, self, TCUI_freeOffersTextView)) SEND(AT(void *, self, TCUI_freeOffersTextView), "setString:", name);
}
static bool on(void) { return g_layout.crystals == CRYSTALS_FREE; }
static void no_ads(void *self) {                 // the offers were advertisements; the other one is a test button their makers left in
    void *dead[2] = { AT(void *, self, TCUI_freeOffersButton), AT(void *, self, TCUI_heyzapTestButton) };
    for (int i = on() && g_double_shop ? 1 : 0; i < 2; i++) if (dead[i]) { SEND(dead[i], "setHidden:", 1); SEND(dead[i], "setEnabled:", 0); }
}
static void *shop_init(void *self, void *cmd, void *delegate, void *window, void *cache, int need) {              // -[TCUI initWithDelegate:...]
    self = g_init(self, cmd, delegate, window, cache, need);
    if (!self) return self;
    if (g_double_shop) g_double = double_kept();
    no_ads(self);
    if (AT(void *, self, TCUI_freeOffersTextView)) SEND(AT(void *, self, TCUI_freeOffersTextView), "setString:", objc_text(" "));
    if (on()) label(self);
    return self;
}
static void shop_render(void *self, void *cmd, uint32_t dt) {
    static void *was;
    static int n;
    if (self != was || ++n % 30 == 0) { was = self; no_ads(self); if (on()) label(self); }
    g_render(self, cmd, dt);
}
static void (*g_offers)(void *, void *, void *);
static void offers(void *self, void *cmd, void *button) {                 // -[TCUI freeOffersButton:]
    if (!on() || !g_double_shop) { g_offers(self, cmd, button); return; }
    double_set(controls_world(), !g_double);
    label(self);
}
static void (*g_selection)(void *, void *), (*g_purchase)(void *, void *);
static void craft_selection(void *self, void *cmd) {                      // -[CraftUI updateSelection]: Double-Time is also one of the things a portal offers
    enum { DOUBLE_TIME = 9, ITEM_BYTES = 124 };
    int item[ITEM_BYTES / 4 + 4] = { 0 };
    g_selection(self, cmd);
    void *world = AT(void *, self, CraftUI_world), *button = AT(void *, self, CraftUI_craftButton), *list = AT(void *, self, CraftUI_scrollingButtons);
    if (!on() || !world || !button || !list) return;
    ((void (*)(int *, void *, void *, int))(void (*)(void))g_send_square)(item, self, SEL("craftableItemAtIndex:"), INT(list, "selectedCraftButtonIndex"));         // a structure comes back
    if (item[0] != DOUBLE_TIME) return;
    if (AT(char, world, World_doubleTimeUnlocked)) {                       // it says "purchased, thank you!" there
        static void *is_on;
        if (!is_on) is_on = objc_text("DOUBLE-TIME IS ON");
        if (AT(void *, self, CraftUI_footerTextView)) SEND(AT(void *, self, CraftUI_footerTextView), "setString:", is_on);
        return;
    }
    void *text = objc_text("FREE");
    SEND(button, "setTitle:", text); SEND(button, "setEnabled:", 1);
    SEND(text, "release");
}
static void craft_purchase(void *self, void *cmd) {                       // -[CraftUI purchaseDoubleTime]
    void *world = AT(void *, self, CraftUI_world);
    if (on() && world && !AT(char, world, World_doubleTimeUnlocked)) double_set(world, true); else g_purchase(self, cmd);
}
static void buy(void *self, void *cmd, void *button) {                    // -[TCUI buyButton:]
    if (!on()) { g_buy(self, cmd, button); return; }
    void **b = &AT(void *, self, TCUI_buyButton), *all, *text;
    int i = 0;
    while (i < PACKS && b[i] != button) i++;
    if (i == PACKS || !(all = the_class("CrystalManager")) || !(all = SEND(all, "instance"))) return;
    int had = INT(all, "amount");
    if (had > 900000000) return;                 // enough
    text = objc_text(g_check);
    void *with = SEND(the_class("NSString"), "stringWithFormat:", text, had + g_pack[i] + 73);
    SEND(all, "modify:modifyString:", -g_pack[i], SEND(with, "stringFromMD5"));                                   // it counts what is taken away
    SEND(text, "release");
    LOGI("shop", "%d crystals for nothing: %d, now %d", g_pack[i], had, INT(all, "amount"));
}

bool shop_double_ready(void) { return g_double_shop; }
bool shop_double(void *world) { return world ? AT(char, world, World_doubleTimeUnlocked) != 0 : double_kept(); }
void shop_double_set(void *world, bool to) { double_set(world, to); }

void shop_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    const uint32_t at[3] = { 0xb5aa88, 0xb60380, 0xb5e470 };
    g_check = (const char *)(app + 0xf4f411);
    for (int i = 0; i < 3; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing || strncmp(g_check, "7acf", 4)) { LOGW("shop", "not the code expected; the crystal shop stays as it was"); return; }
    *(void **)&g_init = so_hook_arm_keep(app + at[0], (void *)shop_init);
    *(void **)&g_buy = so_hook_arm_keep(app + at[1], (void *)buy);
    *(void **)&g_render = so_hook_arm_keep(app + at[2], (void *)shop_render);

    const uint32_t more[4] = { 0xb61228, 0xb6c5a0, 0xb817a4, 0x5c4228 };
    FIELDS2(FIND_FIELD)
    for (int i = 0; i < 4; i++) if (*(const uint32_t *)(app + more[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("shop", "not the code expected; no button for Double-Time"); return; }
    *(void **)&g_offers = so_hook_arm_keep(app + more[0], (void *)offers);
    *(void **)&g_selection = so_hook_arm_keep(app + more[1], (void *)craft_selection);
    *(void **)&g_purchase = so_hook_arm_keep(app + more[2], (void *)craft_purchase);
    g_double_shop = g_offers && g_selection && g_purchase;
}
