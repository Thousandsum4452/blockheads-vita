// See touch_buttons.h. Everything here is on the game's main thread.
#include "touch_buttons.h"
#include "world_menu.h"
#include "bag.h"
#include "creative.h"
#include "focus.h"
#include "round.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <stdio.h>
#include <string.h>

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
// They are the game's own kind of button (round.c) and stand where nothing else is: beside the window of the chest, not over his things.
enum { ALL, STORE, THROW, BUTTONS };
#define W 184.0f
#define H 56.0f
#define GAP 6.0f
static bool g_there[BUTTONS], g_throwing;        // throwing: every slot that is touched is meant, until he presses DONE or something else
static struct { float x, y; } g_at[BUTTONS];
static int g_finger = -1, g_pressed = -1;        // the finger that is ours, and the button it is on (-1: a slot)
static char g_stored[24];                        // for two seconds, instead of STORE ALL: how it went
static uint64_t g_stored_until;
static struct { bool store, slot, all; float x, y; } g_do;                      // for the next tick
static Scene g_scene;                            // of the present tick, for drawing
static RoundButton g_button[BUTTONS];

static bool meets(Box a, Box b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
enum { SIDE, BESIDE, TOP_ROW, BOTTOM_ROW, PLACES };        // below his Blockheads, or beside them when there are many
static Box place_of(int place, int n, int count, bool right) {            // number n of so many; right: his slots are at the right of the screen
    const float row = (float)count * W + (float)(count - 1) * GAP;
    float x = 0, y = 0;
    if (place == SIDE || place == BESIDE) { x = place == SIDE ? 6 : 70; y = 544 - 6 - (float)(count - n) * H - (float)(count - n - 1) * GAP; }
    if (place == TOP_ROW) { x = 136 + (float)n * (W + GAP); y = 4; }
    if (place == BOTTOM_ROW) { x = 632 - row + (float)n * (W + GAP); y = 544 - 6 - H; }
    return (Box){ right ? x : 960 - x - W, y, W, H };
}
static void find_room(const Scene *s, bool chest) {
    static int now;
    static bool had[BUTTONS], had_chest;
    static Box in_way[MOST_BOXES];
    const bool right = YES(s->ui, "inventoryIsOnRightOfScreen");
    int count = 0, n = 0, best = -1;
    for (int i = 0; i < BUTTONS; i++) count += g_there[i];
    n = bag_boxes(s, in_way, MOST_BOXES);
    if (!chest) in_way[n++] = right ? (Box){ 60, 224, 262, 256 } : (Box){ 960 - 322, 224, 262, 256 };       // the arrows
    static const int order[2][PLACES] = { { BOTTOM_ROW, TOP_ROW, SIDE, BESIDE }, { SIDE, BESIDE, TOP_ROW, BOTTOM_ROW } };
    float least = 1e9f;
    const bool same = had_chest == chest && !memcmp(had, g_there, sizeof had);
    for (int k = 0; k < PLACES; k++) {           // where nothing is in the way; where they were already, if that is so good
        const int place = order[chest][k];
        float cost = (float)k * 0.1f - (same && place == now ? 1 : 0);
        for (int i = 0; i < count; i++) for (int j = 0; j < n; j++) cost += meets(place_of(place, i, count, right), in_way[j]) ? 10 : 0;
        if (cost < least) { least = cost; best = place; }
    }
    now = best;
    had_chest = chest;
    memcpy(had, g_there, sizeof had);
    for (int i = 0, k = 0; i < BUTTONS; i++) if (g_there[i]) { const Box b = place_of(best, k++, count, right); g_at[i].x = b.x; g_at[i].y = b.y; }
}
static int button_at(TouchPoint p) { for (int i = 0; i < BUTTONS; i++) if (g_there[i] && p.x >= g_at[i].x - 3 && p.x < g_at[i].x + W + 3 && p.y >= g_at[i].y - 3 && p.y < g_at[i].y + H + 3) return i; return -1; }
bool touch_buttons_took(TouchKind kind, TouchPoint p) {
    if (kind == TOUCH_DOWN) {
        const int b = button_at(p);
        const bool slot = b < 0 && g_throwing && bag_slot_under(p.x, p.y);
        if (b != THROW && !slot) g_throwing = false;                       // anything else ends it, the other two buttons as well: nothing he touches later is thrown out by surprise
        if (b < 0 && !slot) return false;
        if (g_finger >= 0) return true;                                    // one at a time
        g_finger = p.id;
        g_pressed = b;
        if (slot) { g_do.slot = true; g_do.x = p.x; g_do.y = p.y; }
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
    if (s) { quit_buttons(s); g_scene = *s; } else g_scene.wui = NULL;
    bool chest = false, open = playing && on() && !creative_open() && bag_touch_open(s, &chest);
    g_there[ALL] = open && chest && creative_world();                     // without a chest the hand opens it by itself
    g_there[STORE] = open && chest;
    g_there[THROW] = open;
    if (open) find_room(s, chest); else g_throwing = false;
    if (open && g_do.store) { int n = bag_store_all(s); game_sound(n ? "click.wav" : "littlePop.wav", n ? 1 : 0.4f); if (n) snprintf(g_stored, sizeof g_stored, "STORED %d", n); else snprintf(g_stored, sizeof g_stored, "NOTHING STORED"); g_stored_until = plat_ms() + 2000; }
    if (open && g_do.slot) bag_throw_under(s, g_do.x, g_do.y);
    if (open && g_do.all) {
        if (chest) focus_hide(s);                // there is room for one of them; until 0.10.2 the open chest closed the other at once
        bag_touch_show(s);
        creative_show(s, true);
    }
    g_do.store = g_do.slot = g_do.all = false;
}
static void (*g_before)(const float *, float);   // what else is drawn there
static void front(const float m[16], float dt) {
    if (g_before) g_before(m, dt);
    if (!g_scene.wui || creative_open()) return;
    static const char *const words[BUTTONS] = { "CREATIVE", "STORE ALL", "THROW AWAY" };
    for (int i = 0; i < BUTTONS; i++) {
        if (!g_there[i]) continue;
        const char *t = i == STORE && plat_ms() < g_stored_until ? g_stored : i == THROW && g_throwing ? "DONE" : words[i];
        round_draw(&g_button[i], &g_scene, m, dt, g_at[i].x, g_at[i].y, W, H, t, i == THROW && g_throwing ? ROUND_GREEN : ROUND_BLUE, g_pressed == i);
    }
    if (g_throwing) bag_glow_all(0xffff5040u);   // what is touched there now is thrown out
}
void touch_buttons_forget(void) { for (int i = 0; i < BUTTONS; i++) round_forget(&g_button[i]); g_scene.wui = NULL; }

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
    if (g_ok) { g_before = g_spots_front; g_spots_front = front; }
}
