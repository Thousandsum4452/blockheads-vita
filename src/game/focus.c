// See focus.h.
#include "focus.h"
#include "bag.h"
#include "game.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/hints.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#define FIELDS(F) F(GameView, mainMenuUI) F(MainMenuUI, currentWorldIndex) F(MainMenuUI, scrollTargetIndex) F(MainMenuUI, tcUI) F(MainMenuUI, mainMenuOptionsUI) F(MainMenuUI, addCreditUI) F(MainMenuUI, loading) \
    F(MainMenuUI, delegate) F(MainMenuUI, attemptingToConnectToWorld) F(UIManager, uiViews) F(UIManager, craftUI) F(UIManager, hungerUI) F(UIManager, wearUI) F(UIManager, blockheadUI) F(UIManager, tradingPostSellUI) F(GameUIView, displayed) F(CraftUI, countSlider) F(CraftUI, craftButton) F(CraftUI, scrollingButtons) F(ScrollingButtons, craftableItemButtons) F(ScrollingButtons, selectedCraftButtonIndex) \
    F(World, pinchScale) F(MJSlider, descrete) F(MJSlider, descreteValue) F(MJSlider, descreteMin) F(MJSlider, descreteMax)
FIELDS(DECLARE_FIELD)
static bool g_ok;

typedef struct { void *object; SpotKind kind; float x, y, w, h, cx, cy, shown; void *owner; const char *owner_class, *action; } Target;                // see Spot
#define POPUP "a pop-up"                          // as the owner; the "action" is then what is written on the button
#define MOST 200
static Target g_all[MOST];
static int g_n;
static void *g_craft;                            // the workbench's window, while it is open
static struct { bool on; Target at; Steps steps; int look; float fresh; bool show; } g;
// look: the way to go on after the list has moved; fresh: seconds left in which a new screen may still change; show: press it as soon as the list rests

// ---- a finger of our own -------------------------------------------------------------------------------------------------
static struct { int step, moves; float x0, y0, x1, y1; } g_finger;         // step 0: not in use
static void finger_tap(float x, float y) { g_finger.step = 1; g_finger.moves = 0; g_finger.x0 = g_finger.x1 = x; g_finger.y0 = g_finger.y1 = y; }
static void finger_drag(float x0, float y0, float x1, float y1) { g_finger.step = 1; g_finger.moves = 10; g_finger.x0 = x0; g_finger.y0 = y0; g_finger.x1 = x1; g_finger.y1 = y1; }
static unsigned g_finger_tick, g_tick;           // when it was last moved on
void focus_watch(void) {                         // at every tick. The window it was in has gone before it was lifted (he woke up, for example): the game must not think it is still down
    g_tick++;
    if (!g_finger.step || g_tick - g_finger_tick <= 1) return;
    TouchPoint p = { 0, g_finger.x1, g_finger.y1 };
    if (g_finger.step > 1) { LOGD("focus", "our finger is taken away"); game_own_touch(TOUCH_CANCEL, p); }
    g_finger.step = 0;
}
static bool finger_busy(void) {                  // one event a tick
    g_finger_tick = g_tick;
    if (!g_finger.step) return false;
    int i = g_finger.step++, end = g_finger.moves ? g_finger.moves + 5 : 4;                                       // at the end of a drag it rests, so that the list does not fly on
    float k = g_finger.moves ? fminf(1, (float)(i - 1) / (float)g_finger.moves) : 0;
    TouchPoint p = { 0, g_finger.x0 + (g_finger.x1 - g_finger.x0) * k, g_finger.y0 + (g_finger.y1 - g_finger.y0) * k };
    if (i == 1) game_own_touch(TOUCH_DOWN, p);
    else if (i < end) { if (g_finger.moves) game_own_touch(TOUCH_MOVE, p); }
    else { game_own_touch(TOUCH_UP, p); g_finger.step = 0; }
    return true;
}

// The game's own "hide everything" only takes the windows away. Whoever stood at a chest went on standing there, and what he was told to do next (a bench,
// for example) waited until the chest was tapped again. When a window goes because the view is dragged away, the game lets him go first; so do we.
void focus_hide(const Scene *s) {
    if (!s->ui) return;
    void *all = AT(void *, s->ui, UIManager_uiViews);
    bool stop = false;
    for (int i = 0, c = count_of(all); i < c && !stop; i++) {
        void *v = item_at(all, i);
        stop = AT(char, v, GameUIView_displayed) && YES(v, "canDismiss") && YES(v, "stopBlockheadInteractingWhenDismissed");
    }
    if (stop && s->head) SEND(s->head, "stopInteracting");
    SEND(s->ui, "hideAnyHideableUI");
}

// ---- what there is to select ------------------------------------------------------------------------------------------------
static void *menu_of(const Scene *s) { return s->view && !s->ui ? AT(void *, s->view, GameView_mainMenuUI) : NULL; }
// While our finger taps or moves a list, what is pressed waits until it is done (at most a moment: it was meant for this window).
static bool later(Scene *s, uint32_t mine) {     // mine: the buttons that are for the window; false: go on
    static uint32_t down, since;
    const uint32_t now = (uint32_t)plat_ms();
    if (finger_busy()) { if (s->down & mine) { if (!down) since = now; down |= s->down & mine; s->down &= ~mine; } return true; }
    if (down && now - since < 700) s->down |= down;
    down = 0;
    return false;
}
static bool passive(const Scene *s, void *owner) { return s->ui && owner && (owner == AT(void *, s->ui, UIManager_hungerUI) || owner == AT(void *, s->ui, UIManager_wearUI)); }
static void collect(const Scene *s) {
    g_n = 0;
    if (ui_visible()) {                          // a pop-up is in front of everything
        static UiPlace b[16];                    // stays: the words on them are looked at later
        for (int i = 0, n = ui_buttons(b, 16); i < n; i++) g_all[g_n++] = (Target){ b[i].id, SPOT_BUTTON, b[i].x, b[i].y, b[i].w, b[i].h, b[i].x + b[i].w / 2, b[i].y + b[i].h / 2, 1, NULL, POPUP, b[i].text };
        return;
    }
    int n;
    const Spot *p = spots(&n);
    for (int i = 0; i < n && g_n < MOST; i++) {
        if (p[i].world || !p[i].enabled || p[i].shown < 0.15f) continue;
        if (passive(s, p[i].owner)) continue;
        g_all[g_n++] = (Target){ p[i].object, p[i].kind, p[i].x, p[i].y, p[i].w, p[i].h, p[i].cx, p[i].cy, p[i].shown, p[i].owner, p[i].owner_class, p[i].action };
    }
}
// Some windows only tell how something goes on, with a button to stop it. He can still walk away and do other things.
static bool light(void *view) {
    static const char *const names[] = { "CraftProgressUI", "SleepProgressUI", "WorkbenchProgressBarUI", "RegenerateUI", "InventoryFullUI", "JetPackUI", "AddFuelUI" };                // fuel: that one stays for as long as he drives a locomotive
    const char *c = class_of(view);
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) if (!strcmp(c, names[i])) return true;
    return false;
}
// The game takes a tap in the world while such a window is open as "put the window away" and nothing else, so the first X was lost: with something
// to eat in his hand it planted nothing, it only closed his needs. Before X does its work they go.
void focus_clear(const Scene *s) {
    void *all = s->ui ? AT(void *, s->ui, UIManager_uiViews) : NULL;
    for (int i = 0, c = g_ok ? count_of(all) : 0; i < c; i++) {
        void *v = item_at(all, i);
        if (AT(char, v, GameUIView_displayed) && (passive(s, v) || light(v)) && YES(v, "canDismiss") && !YES(v, "stopBlockheadInteractingWhenDismissed")) SEND(v, "setDisplayed:", 0);
    }
}
static bool over_head(void *view) {              // the same, and what he can do with what he holds, and the one of his animal
    static const char *const names[] = { "HungerUI", "WearUI", "PetUI" };
    const char *c = class_of(view);
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) if (!strcmp(c, names[i])) return true;
    return light(view);
}
// Those stand over his head or his bench, and the closer the camera is, the higher that is on the screen. How high up in the world does the
// highest of them reach, of those near x? Their middle is that far above what they point at; the other half of them is above that.
bool focus_window_top(void *ui, float zoom, float x, float *top) {
    static void (*middle)(float *, void *, void *, uint32_t);
    if (!middle) *(void **)&middle = so_symbol_any("objc_msgSend_stret");
    void *all = g_ok && ui && middle ? AT(void *, ui, UIManager_uiViews) : NULL;
    bool any = false;
    for (int i = 0, c = count_of(all); i < c; i++) {
        void *v = item_at(all, i);
        if (!AT(char, v, GameUIView_displayed) || !over_head(v)) continue;
        float now[2], point[2];
        middle(now, v, SEL("center:"), bits(zoom)); middle(point, v, SEL("center:"), bits(0));
        const float half = now[1] - point[1], t = now[1] + fmaxf(half, half * 0.6f + 1);                 // close up they stand a little higher than that
        if (fabsf(now[0] - x) > 9 * zoom || (any && t <= *top)) continue;
        *top = t; any = true;
    }
    return any;
}
bool focus_window_size(void *ui, float zoom, const float at[2], uint32_t size[2]) {
    static void (*ask)(void *, void *, void *, uint32_t);
    if (!ask) *(void **)&ask = so_symbol_any("objc_msgSend_stret");
    void *all = g_ok && ui && ask ? AT(void *, ui, UIManager_uiViews) : NULL;
    for (int i = 0, c = count_of(all); i < c; i++) {
        void *v = item_at(all, i);
        float now[2];
        if (!AT(char, v, GameUIView_displayed) || !YES(v, "respondsToSelector:", SEL("dimensions"))) continue;
        ask(now, v, SEL("center:"), bits(zoom));
        if (fabsf(now[0] - at[0]) + fabsf(now[1] - at[1]) > 0.01f) continue;
        ask(size, v, SEL("dimensions"), 0);
        return true;
    }
    return false;
}
// After the pause menu the view is back at him, and a tall window above a chest or a bench was cut off by the edge of the screen.
bool focus_window_again(const Scene *s) {
    static void (*ask)(void *, void *, void *, uint32_t);
    if (!ask) *(void **)&ask = so_symbol_any("objc_msgSend_stret");
    void *all = g_ok && s->ui && ask ? AT(void *, s->ui, UIManager_uiViews) : NULL;
    const float zoom = (float)AT(double, s->world, World_pinchScale);
    for (int i = 0, c = count_of(all); i < c; i++) {
        void *v = item_at(all, i);
        uint32_t at[2], size[2];
        if (!AT(char, v, GameUIView_displayed) || passive(s, v) || over_head(v) || v == AT(void *, s->ui, UIManager_blockheadUI)) continue;
        const bool tall = YES(v, "respondsToSelector:", SEL("dimensions"));
        LOGD("focus", "the view goes to %s again", class_of(v));
        if (!tall && strcmp(class_of(v), "ChestUI")) continue;
        ask(at, v, SEL("center:"), bits(zoom));
        if (!tall) { SEND(s->world, "zoomToPoint:", at[0], at[1]); return true; }                       // as the game does for a chest
        ask(size, v, SEL("dimensions"), 0);
        SEND(s->world, "zoomUIToOnscreen:dimensions:", at[0], at[1], size[0], size[1]);
        return true;
    }
    return false;
}
FocusWindow focus_window(const Scene *s) {
    if (!g_ok || !s->ui) return WINDOW_NONE;
    int n;
    const Spot *p = spots(&n);
    bool any = false;
    for (int i = 0; i < n && !any; i++) any = !p[i].world && p[i].enabled && !passive(s, p[i].owner);
    // Nothing to press can be seen: a sign, for example. Or a window that is only just coming into view, and a workbench without anything that
    // can be made now, while its list is out of sight. Those keep the buttons, or the view would go back to him and they would stay out of sight.
    static void *seen;
    static uint32_t since;
    FocusWindow found = WINDOW_NONE;
    void *all = AT(void *, s->ui, UIManager_uiViews);
    for (int i = 0, c = count_of(all); i < c; i++) {
        void *v = item_at(all, i);
        if (!AT(char, v, GameUIView_displayed) || passive(s, v)) continue;
        if (light(v)) { if (any) found = WINDOW_LIGHT; continue; }
        if (v != seen) { seen = v; since = (uint32_t)plat_ms(); }
        if (any || v == AT(void *, s->ui, UIManager_craftUI) || (uint32_t)plat_ms() - since < 1000) return WINDOW_FULL;
        return found;
    }
    seen = NULL;
    return found;
}

static float apart(float a, float aw, float b, float bw) { return a + aw < b ? b - a - aw : b + bw < a ? a - b - bw : 0; }                // between two stretches of a line
static int next_to(const Target *t, int dx, int dy) {
    int best = -1;
    float least = 1e9f;
    for (int i = 0; i < g_n; i++) {
        const Target *c = &g_all[i];
        if (c->object == t->object) continue;
        float ahead = dx ? (c->cx - t->cx) * (float)dx : (c->cy - t->cy) * (float)dy;
        float over = dx ? (dx > 0 ? t->x + t->w - c->x : c->x + c->w - t->x) : (dy > 0 ? t->y + t->h - c->y : c->y + c->h - t->y);
        if (ahead < 6 || over > 0.3f * (dx ? fminf(t->w, c->w) : fminf(t->h, c->h))) continue;                      // not really on that side
        float gap = dx ? apart(t->x, t->w, c->x, c->w) : apart(t->y, t->h, c->y, c->h), beside = dx ? apart(t->y, t->h, c->y, c->h) : apart(t->x, t->w, c->x, c->w);
        if (beside > 0 && beside > ahead * 1.6f) continue;
        float cost = gap + beside * 3 + ahead * 0.35f + fabsf(dx ? c->cy - t->cy : c->cx - t->cx) * 0.3f;
        if (cost < least) { least = cost; best = i; }
    }
    return best;
}
static bool g_typed;                             // something has been typed in the pop-up in front
static bool only_frame(void) {                   // of the main menu there is only what is always at its corners: the page itself is still coming in, or has no buttons
    for (int i = 0; i < g_n; i++) if (strcmp(g_all[i].owner_class, "MainMenuUI")) return false;
    return true;
}
static bool says(const char *button, const char *word) { return !strcasecmp(button, word) || (!strcmp(word, "no") && !strncasecmp(button, "no ", 3)); }  // "No don't die!" is a no, too
static int first_one(void) {                     // on a screen that has just appeared
    if (g_craft) {                               // on a workbench: what it is set to
        void *list = AT(void *, g_craft, CraftUI_scrollingButtons), *b = list ? item_at(AT(void *, list, ScrollingButtons_craftableItemButtons), AT(int, list, ScrollingButtons_selectedCraftButtonIndex)) : NULL;
        for (int i = 0; i < g_n; i++) if (g_all[i].object == b) return i;
    }
    static const char *const liked[] = { "takePhotoButton:", "playButton:", "resumeButton:", "continueButton:", "craftButton:", "sleepButton:", "meditateButton:", "exitButton:" };
    for (unsigned k = 0; k < sizeof liked / sizeof *liked; k++) for (int i = 0; i < g_n; i++) if (!strcmp(g_all[i].action, liked[k])) return i;
    static const char *const yes[] = { "ok", "done" };
    if (g_typed) for (int k = 0; k < 2; k++) for (int i = 0; i < g_n; i++) if (!strcasecmp(g_all[i].action, yes[k])) return i;                                     // the text is there: now it only has to be confirmed
    // In a pop-up the one that does no harm: "No" rather than "Yes", but "OK" rather than "Skip".
    static const char *const harmless[] = { "cancel", "no", "don't skip", "not now", "ok", "continue" };
    if (g_n && !strcmp(g_all[0].owner_class, POPUP)) for (int k = 0; k < 6; k++) for (int i = 0; i < g_n; i++) if (says(g_all[i].action, harmless[k])) return i;
    int best = -1;                               // otherwise, of the larger ones, the one at the top left
    float large = 0;
    bool frame = only_frame();
    for (int i = 0; i < g_n; i++) if (frame || strcmp(g_all[i].owner_class, "MainMenuUI")) large = fmaxf(large, g_all[i].w * g_all[i].h);
    for (int i = 0; i < g_n; i++) if ((frame || strcmp(g_all[i].owner_class, "MainMenuUI")) && g_all[i].w * g_all[i].h > large * 0.5f && (best < 0 || g_all[i].cy + g_all[i].cx * 0.2f < g_all[best].cy + g_all[best].cx * 0.2f)) best = i;
    return best < 0 ? 0 : best;
}
// The button that leaves this screen, if it has one: not all of them know Android's back button.
static int way_back(bool window) {               // window: one in the world, where "cancel" would cancel his work
    if (g_n && !strcmp(g_all[0].owner_class, POPUP)) {
        static const char *const words[] = { "cancel", "no", "not now", "close", "don't skip", "ok" };
        for (int k = 0; k < 6; k++) for (int i = 0; i < g_n; i++) if (says(g_all[i].action, words[k])) return i;
        return g_n == 1 ? 0 : -1;
    }
    static const char *const names[] = { "menuBackButton:", "okButton:", "OKButton:", "backButton:", "cancelButton:", "finalCancelButton:", "closeButton:", "exitButton:" };
    for (int k = 0; k < (window ? 3 : 8); k++) for (int i = 0; i < g_n; i++) if (!strcmp(g_all[i].action, names[k]) && strcmp(g_all[i].owner_class, "PauseUI")) return i;                   // there, "exit" leaves the world
    return -1;
}
static void find_again(void) {                   // the selected one in the present picture
    for (int i = 0; i < g_n; i++) if (g.on && g_all[i].object == g.at.object && g_all[i].kind == g.at.kind) { g.at = g_all[i]; return; }
    if (!g_n || only_frame()) { g.on = false; g.fresh = 0; return; }
    int best = -1;
    if (g.on) for (int i = 0; i < g_n; i++) if (g_all[i].owner == g.at.owner && fabsf(g_all[i].cx - g.at.cx) < 40 && fabsf(g_all[i].cy - g.at.cy) < 40) best = i;            // made anew in the same place
    if (best < 0) { best = first_one(); if (g.fresh <= 0) g.fresh = 0.4f; }                                      // a window opens slowly: look again while it does
    g.on = true;
    g.at = g_all[best];
}

// ---- pressing and changing -----------------------------------------------------------------------------------------------------
#define ROUND 1000                                // X on a row of choices: the next one, and after the last the first
static bool change(const Target *t, int step) {  // left and right on a slider or a row of choices
    void *o = t->object;
    if (t->kind == SPOT_SLIDER) {
        if (AT(char, o, MJSlider_descrete)) {
            int lo = AT(int, o, MJSlider_descreteMin), hi = AT(int, o, MJSlider_descreteMax), v = AT(int, o, MJSlider_descreteValue) + step;
            if (v < lo || v > hi) return true;
            SEND(o, "setDescreteValue:", v);
        } else {
            float v = float_of(o, SEL("value")) + (float)step * 0.1f;
            SEND(o, "setValue:", bits(fmaxf(0, fminf(1, v))));
        }
        SEND(o, "sendAction");
        return true;
    }
    if (t->kind == SPOT_CHOICES) {
        const Spot *p = spot_of(o);
        int to = p ? p->chosen + step : -1;
        if (step == ROUND && p && p->choices > 0) to = (p->chosen + 1) % p->choices;
        if (!p || to < 0 || to >= p->choices) return true;
        finger_tap(t->x + t->w * ((float)to + 0.5f) / (float)p->choices, t->cy);
        return true;
    }
    return false;
}
static bool craft_item(const Target *t) { return !strcmp(t->owner_class, "ScrollingButtons"); }                                       // on a workbench: going to one shows it
static bool in_list(const Target *t) { const char *c = t->owner_class; return !strncmp(c, "Scrolling", 9) || !strcmp(c, "TableViewUI") || !strcmp(c, "SearchResultsUI"); }
static void bring_in(void) {                     // a list shows only a part of it: pull the list
    if (g.at.shown > 0.96f) return;
    float x = 0, y = 0, mid_x = g.at.x + g.at.w / 2, mid_y = g.at.y + g.at.h / 2;
    if (fabsf(mid_x - g.at.cx) > 1) x = (g.at.cx - mid_x) * 2;
    if (fabsf(mid_y - g.at.cy) > 1) y = (g.at.cy - mid_y) * 2;
    if (fabsf(x) + fabsf(y) < 4) return;
    float from_x = g.at.cx, from_y = g.at.cy;
    finger_drag(from_x, from_y, from_x + x * 1.1f + (x > 0 ? 12 : x < 0 ? -12 : 0), from_y + y * 1.1f + (y > 0 ? 12 : y < 0 ? -12 : 0));
}
static void go(int dx, int dy) {
    int i = next_to(&g.at, dx, dy);
    if (i < 0 && in_list(&g.at) && !g.look) {    // perhaps the list goes on: move it by one and look again
        g.look = dx ? dx : 2 * dy;
        finger_drag(g.at.cx, g.at.cy, g.at.cx - (float)dx * g.at.w * 0.8f, g.at.cy - (float)dy * g.at.h * 0.8f);
        return;
    }
    if (i < 0) return;
    g.at = g_all[i];
    game_sound("littlePop.wav", 1);
    bring_in();
    g.show = craft_item(&g.at);
}

// ---- the world screen ------------------------------------------------------------------------------------------------------------
static bool world_step(void *menu, int step) {   // from right to left: -2 create a world, -1 join one, then the player's own
    if (AT(void *, menu, MainMenuUI_tcUI) || AT(void *, menu, MainMenuUI_mainMenuOptionsUI) || AT(void *, menu, MainMenuUI_addCreditUI) || AT(char, menu, MainMenuUI_loading) || AT(char, menu, MainMenuUI_attemptingToConnectToWorld)) return false;
    int from = AT(int, menu, MainMenuUI_scrollTargetIndex), n = count_of(SEND(AT(void *, menu, MainMenuUI_delegate), "gameSaves"));
    if (from < -2) from = AT(int, menu, MainMenuUI_currentWorldIndex);
    int to = from - step;
    if (!step || to < -2 || to >= n) return true;
    AT(int, menu, MainMenuUI_scrollTargetIndex) = to;
    game_sound("menuPop.wav", 1);
    LOGD("focus", "world %d of %d", to, n);
    return true;
}

bool focus_close_window(const Scene *s, bool only_look) {                   // one without buttons, such as a sign
    void *all = AT(void *, s->ui, UIManager_uiViews);
    for (int i = 0, c = g_ok ? count_of(all) : 0; i < c; i++) {
        void *v = item_at(all, i);
        if (!AT(char, v, GameUIView_displayed) || passive(s, v)) continue;
        const char *c = class_of(v);                                       // how far a battery is, and "his baskets are full": those go with it as well
        if (!light(v) || !strcmp(c, "WorkbenchProgressBarUI") || !strcmp(c, "InventoryFullUI") || (!strcmp(c, "AddFuelUI") && YES(v, "canDismiss"))) { if (!only_look) focus_hide(s); return true; }
    }
    return false;
}

static bool inventory_button(const Scene *s) { for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_ITEM_OPEN && PRESSED(s, i)) return i != PAD_CROSS && i != PAD_CIRCLE; return false; }
void focus_lost(void) { g.on = false; g.look = 0; }
void focus_tick(Scene *s) {
    if (!g_ok || later(s, ~0u)) return;
    void *menu = ui_visible() ? NULL : menu_of(s), *craft;
    g_craft = s->ui && !ui_visible() ? AT(void *, s->ui, UIManager_craftUI) : NULL;
    if (g_craft && !AT(char, g_craft, GameUIView_displayed)) g_craft = NULL;
    craft = g_craft;
    collect(s);
    void *page = s->wui && !ui_visible() ? AT(void *, s->ui, UIManager_blockheadUI) : NULL;                           // the page of a Blockhead
    if (page && !AT(char, page, GameUIView_displayed)) page = NULL;
    const bool others = page && (g_layout.heads == HEADS_ON_PAGE || g_layout.heads == HEADS_BOTH) && controls_heads(s) > 1;
    void *shop = s->wui && s->head && !ui_visible() ? AT(void *, s->ui, UIManager_tradingPostSellUI) : NULL;               // his own shop: something of his goes into it
    if (shop && !AT(char, shop, GameUIView_displayed)) shop = NULL;
    if (ui_typed()) { g_typed = true; g.on = false; }
    if (!ui_visible()) g_typed = false;
    if (g.fresh > 0) {
        g.on = false;
        find_again();
        g.fresh -= s->dt;
    } else find_again();
    if (g.look) {                                // the list has moved
        int look = g.look, i = g.on ? next_to(&g.at, look == 1 || look == -1 ? look : 0, look / 2) : -1;
        g.look = 0;
        if (i >= 0) { g.at = g_all[i]; game_sound("littlePop.wav", 1); g.show = craft_item(&g.at); }
    }
    if (g.show) { g.show = false; if (g.on) finger_tap(g.at.cx, g.at.cy); return; }
    if (menu && AT(int, menu, MainMenuUI_scrollTargetIndex) >= -2) { g.on = false; g.fresh = 0.3f; }              // on the way to another world: its buttons are only coming in
    int dx, dy, side = PRESSED(s, PAD_R) - PRESSED(s, PAD_L);
    if (g_n && pad_steps(&g.steps, s, &dx, &dy)) {
        g.fresh = 0;
        if (!g.on) { g.on = true; g.at = g_all[first_one()]; game_sound("littlePop.wav", 1); }
        else if (dx && change(&g.at, dx)) game_sound("littlePop.wav", 1);
        else if (dy || dx) go(dy ? 0 : dx, dy);
    }
    if (g.on && (PRESSED(s, PAD_CROSS) || (PRESSED(s, PAD_START) && !s->ui && !ui_visible()))) {
        LOGI("focus", "press %.0f,%.0f: %s %s", (double)g.at.cx, (double)g.at.cy, g.at.owner_class, g.at.action);
        const Spot *make = craft && craft_item(&g.at) ? spot_of(AT(void *, craft, CraftUI_craftButton)) : NULL;
        if (craft && craft_item(&g.at)) { if (make && make->enabled) finger_tap(make->cx, make->cy); else game_sound("littlePop.wav", 0.4f); }
        else if (g.at.kind == SPOT_CHOICES) change(&g.at, ROUND); else if (g.at.kind != SPOT_SLIDER) finger_tap(g.at.cx, g.at.cy);
    } else if (PRESSED(s, PAD_CIRCLE) || (PRESSED(s, PAD_START) && s->ui)) {
        bool window = s->ui && !ui_visible() && !YES(s->ui, "gameBlockingUIDisplayed");
        int back = way_back(window);
        if (back >= 0) finger_tap(g_all[back].cx, g_all[back].cy);
        else if (window) focus_hide(s);
        else if (!ui_visible()) { game_key(4, true); game_key(4, false); }                    // as Android's back button
    } else if (page && inventory_button(s)) focus_hide(s);              // the button that opened it closes it too
    else if (side && others) { if (controls_other_head(s, side)) controls_head_page(s); g.fresh = 0.4f; }
    else if (side && menu) world_step(menu, side);
    else if (side && shop) { if (bag_next(s, side)) game_sound("littlePop.wav", 1); }
    else if (shop && PRESSED(s, PAD_TRIANGLE)) { if (bag_to_shop(s)) game_sound("click.wav", 1); else game_sound("littlePop.wav", 0.4f); }
    else if (side && craft) { void *slider = AT(void *, craft, CraftUI_countSlider); if (slider && spot_of(slider)) change(&(Target){ .object = slider, .kind = SPOT_SLIDER }, side); }

    const Spot *amount = craft ? spot_of(AT(void *, craft, CraftUI_countSlider)) : NULL, *make = craft ? spot_of(AT(void *, craft, CraftUI_craftButton)) : NULL;
    if (g.on && craft && craft_item(&g.at)) { if (make && make->enabled) hint(PAD_CROSS, "Craft"); }
    else if (g.on) hint(PAD_CROSS, "Select");
    if (g.on && g.at.kind != SPOT_BUTTON) hint(UI_DPAD, "Change");
    if (menu && world_step(menu, 0)) { hint(PAD_L, NULL); hint(PAD_R, "Worlds"); }
    if (others) { hint(PAD_L, NULL); hint(PAD_R, "Other Blockhead"); }
    if (shop) { hint(PAD_TRIANGLE, "Put this in the shop"); hint(PAD_L, NULL); hint(PAD_R, "Items"); }
    if (amount && amount->enabled) { hint(PAD_L, NULL); hint(PAD_R, "Amount"); }
    if (g_n || craft) hints_menu();
    if (g_n || craft) hint(PAD_CIRCLE, "Back");           // while a world loads there is nothing to go back from
}
void focus_light(Scene *s) {                      // the D-pad belongs to the window, and X once something is selected; the rest goes on as usual
    const uint32_t arrows = 1u << PAD_UP | 1u << PAD_DOWN | 1u << PAD_LEFT | 1u << PAD_RIGHT;
    const bool wait = later(s, arrows | 1u << PAD_CROSS | 1u << PAD_CIRCLE);
    uint32_t held = s->pad.held & arrows, down = s->down & arrows;
    s->pad.held &= ~arrows;
    s->down &= ~arrows;
    if (!g_ok || wait) return;
    g_craft = NULL;
    collect(s);
    if (!g_n) { g.on = false; return; }
    if (g.on) find_again();
    Scene mine = { .pad = { .held = held }, .down = down, .dt = s->dt };
    int dx, dy;
    if (pad_steps(&g.steps, &mine, &dx, &dy)) {
        if (g.on) go(dy ? 0 : dx, dy); else { g.on = true; g.at = g_all[first_one()]; game_sound("littlePop.wav", 1); }
    }
    g.fresh = 0;
    if (!g.on) { hint(UI_DPAD, "Choose"); return; }
    if (PRESSED(s, PAD_CROSS)) finger_tap(g.at.cx, g.at.cy);
    if (PRESSED(s, PAD_CIRCLE)) g.on = false;
    s->down &= ~(1u << PAD_CROSS | 1u << PAD_CIRCLE);
    s->pad.held &= ~(1u << PAD_CROSS);
    hint(PAD_CROSS, "Select");
    hint(PAD_CIRCLE, "Leave it");
}
// The picture just drawn can be another screen than the one of the last tick: a world that opens, for example, and that picture
// then stays for seconds. So look again.
static float g_seen_w, g_seen_h;                 // of what is selected: a row at the end of a list is only half there
static bool drawn_now(Target *t) {
    g_seen_w = 0;
    if (ui_visible()) {
        UiPlace b[16];
        for (int i = 0, n = ui_buttons(b, 16); i < n; i++) if (b[i].id == t->object && !strcmp(t->owner_class, POPUP)) return true;
        return false;
    }
    const Spot *p = strcmp(t->owner_class, POPUP) ? spot_of(t->object) : NULL;
    if (!p || p->kind != t->kind || p->world || p->shown <= 0) return false;
    t->x = p->x; t->y = p->y; t->w = p->w; t->h = p->h; t->cx = p->cx; t->cy = p->cy; t->shown = p->shown; g_seen_w = p->vw; g_seen_h = p->vh;
    return true;
}
static bool anything_now(void) {
    int n;
    const Spot *p = spots(&n);
    for (int i = 0; i < n; i++) if (!p[i].world && p[i].enabled && p[i].shown >= 0.15f) return true;
    return ui_visible();
}
bool focus_draw(void) {
    if (!g.on || !g.at.object || !drawn_now(&g.at)) return !hints_for_menu() || anything_now();
    float l = fmaxf(g.at.x, 0), t = fmaxf(g.at.y, 0), r = fminf(g.at.x + g.at.w, 960), b = fminf(g.at.y + g.at.h, 544);
    if (g_seen_w > 0) { l = fmaxf(l, g.at.cx - g_seen_w / 2); r = fminf(r, g.at.cx + g_seen_w / 2); t = fmaxf(t, g.at.cy - g_seen_h / 2); b = fminf(b, g.at.cy + g_seen_h / 2); }
    if (r - l < 12 || b - t < 12) return true;
    overlay_glow(l + 3, t + 3, r - l - 6, b - t - 6, 0xffffe070u, 0.45f + 0.55f * pulse());
    return true;
}
bool focus_setup(void) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    g_ok = !missing;
    if (!g_ok) LOGW("focus", "the menus work by touch only");
    return g_ok;
}
