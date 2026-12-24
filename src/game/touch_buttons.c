// See touch_buttons.h. Everything here is on the game's main thread.
#include "touch_buttons.h"
#include "world_menu.h"
#include "bag.h"
#include "creative.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <stdio.h>

#define FIELDS(F) F(GameView, mainMenuUI) F(MainMenuUI, moreGamesButton) F(UIManager, pauseUI) F(PauseUI, shareButton)
FIELDS(DECLARE_FIELD)
static bool g_ok;

// ---- save and quit -------------------------------------------------------------------------------------------------------
enum { AS_IT_WAS, QUIT, SURE, SAVING, TITLES };
static uint64_t g_sure_until;                    // asked once: the next press is meant
static bool g_quitting;
static void (*g_share)(void *, void *, void *), (*g_more)(void *, void *, void *);
static bool on(void) { return g_layout.touches == TOUCHES_ON; }
static void quit(void) {
    if (g_quitting) return;
    if (plat_ms() > g_sure_until) { g_sure_until = plat_ms() + 3000; return; }
    g_quitting = true;
    LOGI("controls", "save and quit was pressed");
    plat_close_app();
}
static void share(void *self, void *cmd, void *button) { if (on()) quit(); else g_share(self, cmd, button); }                 // -[PauseUI shareButton:]
static void more(void *self, void *cmd, void *button) { if (on()) quit(); else g_more(self, cmd, button); }                   // -[MainMenuUI moreGamesButton:]
static void write_on(void *button, void **last, int *had, const char *const words[TITLES]) {                                 // only when it changes: each time makes new geometry
    int want = !on() ? AS_IT_WAS : g_quitting ? SAVING : plat_ms() < g_sure_until ? SURE : QUIT;
    if (!button || (button == *last && want == *had)) return;
    bool fresh = button != *last;
    *last = button; *had = want;
    if (fresh && want == AS_IT_WAS) return;
    SEND(button, "setTitle:", objc_text(words[want]));
}
static void *last[2];
static int had[2];
static const char *const pause[TITLES] = { "LINKS...", "SAVE & QUIT", "SURE?", "SAVING..." }, *const menu[TITLES] = { "MORE GAMES!", "CLOSE GAME", "SURE?", "CLOSING..." };
void touch_buttons_pause(void *p) { if (g_ok && p) write_on(AT(void *, p, PauseUI_shareButton), &last[0], &had[0], pause); }     // before its first picture
static void *(*g_menu_init)(void *, void *, void *, void *, void *, void *);
static void *menu_init(void *self, void *cmd, void *delegate, void *window, void *cache, void *cloud) {      // -[MainMenuUI initWithDelegate:windowInfo:cache:cloudInterface:]
    self = g_menu_init(self, cmd, delegate, window, cache, cloud);
    if (g_ok && self) write_on(AT(void *, self, MainMenuUI_moreGamesButton), &last[1], &had[1], menu);
    if (self) world_menu_made(self);
    return self;
}
static void quit_buttons(const Scene *s) {
    void *m = s->view && !s->ui ? AT(void *, s->view, GameView_mainMenuUI) : NULL, *p = s->ui ? AT(void *, s->ui, UIManager_pauseUI) : NULL;
    if (p) write_on(AT(void *, p, PauseUI_shareButton), &last[0], &had[0], pause); else last[0] = NULL;
    if (m) write_on(AT(void *, m, MainMenuUI_moreGamesButton), &last[1], &had[1], menu); else last[1] = NULL;
}

// ---- store all and throw away ----------------------------------------------------------------------------------------------
enum { ALL, STORE, THROW, BUTTONS };           // from above
#define W 186
#define H 46
#define X (890 - W)
#define ALL_H (BUTTONS * H + (BUTTONS - 1) * 8)
static const float g_y[BUTTONS] = { 540 - 3 * H - 16, 540 - 2 * H - 8, 540 - H };
static bool g_there[BUTTONS], g_throwing;        // throwing: the next slot that is touched is meant
static int g_finger = -1, g_pressed = -1;        // the finger that is ours, and the button it is on (-1: a slot)
static char g_stored[24];                        // for two seconds, instead of STORE ALL: how it went
static uint64_t g_stored_until;
static struct { bool store, slot, all; float x, y; } g_do;                      // for the next tick
static int button_at(TouchPoint p) { for (int i = 0; i < BUTTONS; i++) if (g_there[i] && p.x >= X - 6 && p.x < X + W + 4 && p.y >= g_y[i] - 3 && p.y < g_y[i] + H + 3) return i; return -1; }
bool touch_buttons_took(TouchKind kind, TouchPoint p) {
    if (kind == TOUCH_DOWN) {
        int b = button_at(p);
        bool slot = b < 0 && g_throwing && bag_slot_under(p.x, p.y);
        if (b < 0 && !slot) { g_throwing = false; return false; }
        g_finger = p.id;
        g_pressed = b;
        if (slot) { g_do.slot = true; g_do.x = p.x; g_do.y = p.y; g_throwing = false; }
        return true;
    }
    if (p.id != g_finger) return false;
    if (kind == TOUCH_UP) {
        if (g_pressed >= 0 && button_at(p) == g_pressed) { if (g_pressed == ALL) g_do.all = true; else if (g_pressed == STORE) g_do.store = true; else g_throwing = !g_throwing; }
        g_finger = g_pressed = -1;
    } else if (kind == TOUCH_CANCEL) g_finger = g_pressed = -1;
    return true;
}
void touch_buttons_tick(const Scene *s, bool playing) {
    if (!g_ok) return;
    if (s) quit_buttons(s);
    bool chest = false, open = playing && on() && !creative_open() && bag_touch_open(s, &chest);
    g_there[ALL] = open && creative_world();
    g_there[STORE] = open && chest;
    g_there[THROW] = open;
    if (!open) g_throwing = false;
    if (playing && g_do.store) { int n = bag_store_all(s); game_sound(n ? "click.wav" : "littlePop.wav", n ? 1 : 0.4f); if (n) snprintf(g_stored, sizeof g_stored, "STORED %d", n); else snprintf(g_stored, sizeof g_stored, "NOTHING STORED"); g_stored_until = plat_ms() + 2000; }
    if (playing && g_do.slot) bag_throw_under(s, g_do.x, g_do.y);
    if (playing && g_do.all) creative_show(s, true);
    g_do.store = g_do.slot = g_do.all = false;
}
void touch_buttons_draw(void) {
    static uint32_t px[W * ALL_H];
    static int had = -1;
    const bool told = plat_ms() < g_stored_until;
    int look = told << 5 | g_there[STORE] | g_there[THROW] << 1 | g_throwing << 2 | (g_pressed + 1) << 3 | g_there[ALL] << 6;
    if ((!g_there[STORE] && !g_there[THROW]) || creative_open()) return;
    bool fresh = look != had;
    if (fresh) {
        had = look;
        memset(px, 0, sizeof px);
        ui_paint_on(px, W, ALL_H);
        for (int i = 0; i < BUTTONS; i++) {
            if (!g_there[i]) continue;
            float y = (float)i * (H + 8);
            bool lit = g_pressed == i, throwing = i == THROW && g_throwing;
            ui_box(0, y, W, H, 0xffb8c8e8u);
            ui_box(2, y + 2, W - 4, H - 4, throwing ? 0xff8a2020u : lit ? 0xff4a78c8u : 0xff0c2a5cu);
            ui_box(2, y + 2, W - 4, H / 2 - 2, throwing ? 0xffa83a34u : lit ? 0xff6a94dcu : 0xff2c56a0u);
            ui_text(2, y, W - 4, H, i == ALL ? "ALL ITEMS" : i == STORE ? told ? g_stored : "STORE ALL" : g_throwing ? "TAP AN ITEM" : "THROW AWAY", 21, 1, 0xffffffffu);
        }
        ui_paint_on(NULL, 0, 0);
    }
    overlay_picture(OVERLAY_TOUCH, px, W, ALL_H, X, g_y[0], 1, fresh);
}

void touch_buttons_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    const uint32_t at[2] = { 0x9ea764, 0xa0e218 };
    for (int i = 0; i < 2; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("controls", "not the code expected; there are no touch buttons"); return; }
    *(void **)&g_share = so_hook_arm_keep(app + at[0], (void *)share);
    *(void **)&g_more = so_hook_arm_keep(app + at[1], (void *)more);
    if (*(const uint32_t *)(app + 0x9f93a8) >> 16 == 0xe92d) *(void **)&g_menu_init = so_hook_arm_keep(app + 0x9f93a8, (void *)menu_init);
    g_ok = g_share && g_more;
}
