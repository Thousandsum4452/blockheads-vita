// See menu.h.
#include "menu.h"
#include "ui.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/game.h"
#include "../game/scene.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TOP 15.0f                                // the game's own windows: 514 high
#define HIGH 514.0f
#define DEEP 6
static struct { const Menu *m; int at; } g_stack[DEEP];
static int g_n;
static bool g_buttons;                           // the last thing used was a button: what is selected glows
static int g_finger = -1;                        // what the finger is on; -1 none
static bool g_on_it;                             // and is still over it
static bool g_sliding;
// The feel of the game's own menus (-[MJControl startTouch:], -[MJButton renderFrame:]): a step makes a little pop; a finger that goes down makes one
// click, the button lights up at its edges, and only its back, not the words, gets up to an eighth smaller and comes back within a quarter of a second;
// when the finger is lifted there is a second click, and then it happens. The game's buttons are pressed with a finger of ours that stays for
// three ticks (focus.c), so X does the same here.
static struct { int id, step, wait; float t; uint64_t at; } g_press;      // wait: ticks until it happens; t: 1 at first, 0: over
#define TICKS 3
static void lights(int id) { g_press.id = id; g_press.t = 1; g_press.at = plat_us(); }
static void calm(void) { memset(&g_press, 0, sizeof g_press); }
bool (*g_menu_alone)(void);

const Menu *menu_now(void) { return g_n ? g_stack[g_n - 1].m : NULL; }
bool menu_open(void) { return g_n > 0; }
bool menu_has(const Menu *m) { for (int i = 0; i < g_n; i++) if (g_stack[i].m == m) return true; return false; }
int menu_selected(void) { return g_n ? g_stack[g_n - 1].at : 0; }
void menu_select(int id) { if (g_n) { g_stack[g_n - 1].at = id; ui_changed(); } }
void menu_show(const Menu *m) {
    if (g_n == DEEP) return;
    g_stack[g_n].m = m;
    g_stack[g_n++].at = m->first;
    g_finger = -1;
    g_sliding = false;
    calm();
    LOGI("menu", "%s", m->title ? m->title : "a menu without a title");
    ui_changed();
}
void menu_back(void) { if (g_n) g_n--; g_finger = -1; g_sliding = false; calm(); if (!g_n) skin_close(); ui_changed(); }
void menu_close(void) { while (g_n) menu_back(); }

static int items_of(const Menu *m, Item *to) { memset(to, 0, MENU_ITEMS * sizeof *to); int n = m->items(to); return n > MENU_ITEMS ? MENU_ITEMS : n; }
static int find(const Item *it, int n, int id) { for (int i = 0; i < n; i++) if (it[i].id == id) return i; return -1; }
static int selected(const Item *it, int n) {     // its place; something else when it is gone
    int i = find(it, n, g_stack[g_n - 1].at);
    if (i < 0 || it[i].dark) for (i = 0; i < n && it[i].dark; i++) { }
    if (i >= n) return -1;
    g_stack[g_n - 1].at = it[i].id;
    return i;
}
static bool scroll(const Item *it, int n, int from, int dy) {              // the last row that is seen, and more below: those come up, and he stays on the last
    const Menu *m = menu_now();
    if (!m->scroll || it[from].kind != ITEM_ROW) return false;
    for (int i = 0; i < n; i++) if (it[i].kind == ITEM_ROW && (it[i].y - it[from].y) * (float)dy > 1) return false;
    if (!m->scroll(dy)) return false;
    game_sound("littlePop.wav", 1);
    ui_changed();
    return true;
}
static void go(const Item *it, int n, int from, int dx, int dy) {          // the nearest one in that direction; past the end: from the other side
    int best = -1;
    float least = 1e9f;
    const float cx = it[from].x + it[from].w / 2, cy = it[from].y + it[from].h / 2;
    for (int pass = 0; pass < 2 && best < 0; pass++) for (int i = 0; i < n; i++) {
        if (i == from || it[i].dark) continue;
        const float x = it[i].x + it[i].w / 2 - cx, y = it[i].y + it[i].h / 2 - cy;
        float ahead = dx ? x * (float)dx : y * (float)dy, aside = dx ? fabsf(y) : fmaxf(0, fabsf(x) - (it[i].w + it[from].w) / 2 + 20);
        if (pass) { if (dx) return; ahead += 2000; } else if (ahead < 8) continue;
        if (dx && aside > (it[i].h + it[from].h) / 2) continue;
        const float cost = ahead + aside * 3;
        if (cost < least) { least = cost; best = i; }
    }
    if (best >= 0) { g_stack[g_n - 1].at = it[best].id; game_sound("littlePop.wav", 1); ui_changed(); }
}
static void act(const Item *it, int step) {
    const Menu *m = menu_now();
    if (it->dark) return;
    if (it->kind == ITEM_PARTS && step < STEP_PART && step > -STEP_PART) step = STEP_PART + (it->on + step + it->parts) % it->parts;
    if (it->kind == ITEM_SLIDER && step < STEP_SLIDE) { const float by = 1.0f / (float)(it->marks ? it->marks : 20), v = it->at + (step > 0 ? by : -by); step = STEP_SLIDE + (int)lroundf(fmaxf(0, fminf(1, v)) * 1000); }
    game_sound(it->kind == ITEM_SLIDER ? "littlePop.wav" : "click.wav", 1);
    m->act(it->id, step);
    ui_changed();
}
static void push(const Item *it, int step) {    // with a button
    if (it->dark) return;
    if (it->kind == ITEM_SLIDER) { act(it, step); return; }
    game_sound("clickDown.wav", 1);
    lights(it->id);
    g_press.step = step;
    g_press.wait = TICKS;
    ui_changed();
}
#define LEAVES (-1)                              // Circle, where nothing on the screen says "back"
static void pressed_now(Item *it) {              // the finger is lifted
    const Menu *m = menu_now();
    const int id = g_press.id, step = g_press.step;
    g_press.wait = 0;
    ui_changed();
    if (id == LEAVES) { game_sound("click.wav", 1); if (m->back) m->back(); else menu_back(); return; }
    const int n = items_of(m, it), i = find(it, n, id);
    if (i >= 0) act(&it[i], step);
}
static void leave(const Item *it, int n) {       // Circle presses the button that does the same
    static const char *const words[] = { "<- BACK", "BACK", "CANCEL", "NO", "DONE", "OK" };
    for (int k = 0; k < 6; k++) for (int i = 0; i < n; i++) if (it[i].kind == ITEM_BUTTON && !it[i].dark && it[i].text && !strcmp(it[i].text, words[k])) { push(&it[i], STEP_NEXT); return; }
    game_sound("clickDown.wav", 1);
    calm();
    g_press.id = LEAVES;
    g_press.wait = TICKS;
}
void menu_buttons(uint32_t pressed, uint32_t held, float dt) {
    static float wait;
    static uint32_t were;
    static Item it[MENU_ITEMS];
    const Menu *m = menu_now();
    if (!m) return;
    const uint32_t arrows = 1u << PAD_UP | 1u << PAD_DOWN | 1u << PAD_LEFT | 1u << PAD_RIGHT | (m->turn ? 0 : 1u << PAD_L | 1u << PAD_R);         // L and R turn a page, or change what has the glow
    uint32_t dir = pressed & arrows;
    if (dir || (held & arrows) != were) wait = 0.35f;
    else if ((held & arrows) && (wait -= dt) <= 0) { dir = held & arrows; wait = 0.10f; }
    were = held & arrows;
    if (g_press.wait && (--g_press.wait == 0 || dir || pressed)) { pressed_now(it); if (!(m = menu_now())) return; }                 // whoever is quicker does not have to wait
    if (!dir && !pressed) return;
    if (!g_buttons) { g_buttons = true; ui_changed(); }
    const int n = items_of(m, it), at = selected(it, n);
    if (pressed & (1u << PAD_CIRCLE | 1u << PAD_START)) { leave(it, n); return; }
    if (m->turn && ((pressed >> PAD_L | pressed >> PAD_R) & 1)) { game_sound("littlePop.wav", 1); m->turn(pressed >> PAD_R & 1 ? 1 : -1); return; }
    if (at < 0) return;
    const int less = (int)(dir >> PAD_R & 1) - (int)(dir >> PAD_L & 1);
    if (less) { if (it[at].kind != ITEM_BUTTON && it[at].kind != ITEM_ROW && (it[at].kind != ITEM_SWITCH || (less > 0) != (it[at].on != 0))) push(&it[at], less); return; }
    const int dx = (dir >> PAD_RIGHT & 1) - (dir >> PAD_LEFT & 1), dy = (dir >> PAD_DOWN & 1) - (dir >> PAD_UP & 1);
    if (dy) { if (!scroll(it, n, at, dy)) go(it, n, at, 0, dy); }
    else if (dx && (it[at].kind == ITEM_SLIDER || (!m->columns && it[at].kind != ITEM_BUTTON && it[at].kind != ITEM_ROW))) { if (it[at].kind != ITEM_SWITCH || (dx > 0) != (it[at].on != 0)) push(&it[at], dx); }
    else if (dx) go(it, n, at, dx, 0);
    else if (pressed >> PAD_CROSS & 1) { if (it[at].kind != ITEM_SLIDER) push(&it[at], STEP_NEXT); }
    else if (pressed >> PAD_SQUARE & 1) { if (it[at].kind == ITEM_VALUE || it[at].kind == ITEM_PARTS) push(&it[at], STEP_BACK); }
}
static bool on(const Item *it, float x, float y, float more) { return x >= it->x - more && x < it->x + it->w + more && y >= it->y - more && y < it->y + it->h + more; }
void menu_touch(int kind, float x, float y) {
    static Item it[MENU_ITEMS];
    const Menu *m = menu_now();
    if (!m) return;
    const int n = items_of(m, it);
    if (g_buttons) { g_buttons = false; ui_changed(); }
    if (g_press.wait) return;                    // X is being done
    if (kind == TOUCH_DOWN) {
        g_finger = -1;
        for (int i = 0; i < n; i++) if (!it[i].dark && on(&it[i], x, y, it[i].kind == ITEM_SLIDER ? 14 : 2)) g_finger = it[i].id;
        g_sliding = false;
        const int i = find(it, n, g_finger);
        if (i >= 0) { g_stack[g_n - 1].at = g_finger; g_sliding = it[i].kind == ITEM_SLIDER; g_on_it = true; if (!g_sliding) { game_sound("clickDown.wav", 1); lights(g_finger); } ui_changed(); }
    }
    static float from;
    static bool dragged;
    if (kind == TOUCH_DOWN) { from = y; dragged = false; }
    if (m->scroll && kind == TOUCH_MOVE && g_finger >= 0 && it[find(it, n, g_finger) < 0 ? 0 : find(it, n, g_finger)].kind == ITEM_ROW) {
        const float high = 60;
        while (fabsf(from - y) >= high) { const int by = from > y ? 1 : -1; from -= (float)by * high; dragged = true; if (m->scroll(by)) ui_changed(); }
        if (dragged) return;
    }
    if (dragged) { if (kind == TOUCH_UP || kind == TOUCH_CANCEL) { dragged = false; g_finger = -1; ui_changed(); } return; }
    if (g_finger < 0) return;
    const int i = find(it, n, g_finger);
    if (i < 0) { g_finger = -1; return; }
    if (g_sliding && kind != TOUCH_UP && kind != TOUCH_CANCEL) {
        const int v = STEP_SLIDE + (int)lroundf(fmaxf(0, fminf(1, (x - it[i].x) / it[i].w)) * 1000);
        m->act(g_finger, v);
        ui_changed();
        return;
    }
    if (on(&it[i], x, y, 6) != g_on_it) { g_on_it = !g_on_it; ui_changed(); }                 // away from it: the light goes out
    if (kind == TOUCH_CANCEL) { g_finger = -1; g_sliding = false; ui_changed(); return; }
    if (kind != TOUCH_UP) return;
    g_finger = -1;
    ui_changed();
    if (g_sliding) { g_sliding = false; return; }
    if (!on(&it[i], x, y, 6)) return;
    if (it[i].kind == ITEM_PARTS) act(&it[i], STEP_PART + (int)fmaxf(0, fminf((float)it[i].parts - 1, (x - it[i].x) / it[i].w * (float)it[i].parts)));
    else act(&it[i], it[i].kind == ITEM_VALUE && x < it[i].x + it[i].w * 0.4f ? STEP_BACK : STEP_NEXT);
}

static struct { bool on; float x, y, w, h; } g_glow;                       // around what is selected; it breathes, so it is not on the list
static bool lit_up(const Item *it) { return (g_press.wait && g_press.id == it->id) || (g_finger == it->id && g_on_it); }
static void squeeze(const Item *it, float x, float w) {                    // the numbers are the game's
    const float t = g_press.id == it->id ? g_press.t : 0;
    if (t > 0) skin_squeeze(x, it->y, w, it->h, 1 - 0.125f * (1 - 2 * fabsf(t * t - 0.5f)));
}
static void paint_item(const Item *it) {
    const float size = it->size > 0 ? it->size : SKIN_SIZE, middle = it->y + it->h / 2 - 1;
    const uint32_t words = it->dark ? 0x808080u : SKIN_WHITE;
    const bool finger = lit_up(it);
    if (it->label) {
        const float x = it->label_x > 0 ? it->label_x : it->x - (it->kind == ITEM_SLIDER ? 24 : 12);
        skin_text(x, middle, it->label, size, it->label_x > 0 ? 0 : 2, it->dark ? SKIN_DIM : SKIN_WHITE);
    }
    if (it->sign) skin_sign(it->sign - 1, it->label_x + (it->label ? skin_width(it->label, size) + 12 : 0), it->y + (it->h - 30) / 2, 30);
    if (it->kind == ITEM_SLIDER) {
        const float y = it->y + it->h / 2, k = it->x + it->w * it->at;
        skin_box(it->x, y - 3, it->w, 6, 0xffffffffu);
        skin_box(k - 13, y - 13, 26, 26, 0xffffffffu);
        if (it->text) skin_text(it->x + it->w + 24, y - 1, it->text, size, 1, SKIN_WHITE);
        return;
    }
    if (it->kind == ITEM_PARTS) {
        skin_segment(it->x, it->y, it->w, it->h, it->parts, it->on);
        for (int i = 0; i < it->parts; i++) skin_fit(it->x + it->w * ((float)i + 0.5f) / (float)it->parts, middle, it->names[i], size, 1, SKIN_WHITE, it->w / (float)it->parts - 8);
        return;
    }
    if (it->kind == ITEM_SWITCH) {
        squeeze(it, it->x, 2 * it->h);
        skin_switch(it->x, it->y, it->h, it->on != 0, finger);
        skin_squeeze(0, 0, 0, 0, 1);
        skin_switch_word(it->x, it->y, it->h, it->on != 0);
        return;
    }
    squeeze(it, it->x, it->w);
    skin_button(it->x, it->y, it->w, it->h, it->kind == ITEM_VALUE ? SKIN_BLUE : it->color, it->dark, finger);
    skin_squeeze(0, 0, 0, 0, 1);
    if (it->kind == ITEM_VALUE) {
        skin_arrow(it->x + 14, it->y + it->h / 2, 6, -1);
        skin_arrow(it->x + it->w - 21, it->y + it->h / 2, 6, 1);
        if (it->text) skin_fit(it->x + it->w / 2, middle, it->text, size, 1, words, it->w - 52);
    } else if (it->kind == ITEM_ROW) {
        skin_text(it->x + 18, middle, it->text, size, 0, words);
        if (it->note) skin_text(it->x + it->w - 36, middle, it->note, size * 0.64f, 2, SKIN_YELLOW);
        skin_arrow(it->x + it->w - 27, it->y + it->h / 2, 7, 1);
    } else if (it->text) skin_fit(it->x + it->w / 2, middle, it->text, size, 1, words, it->w - 14);
}
// "PAUSED - ..." is for a world; the same menus open from the main menu, where nothing is paused
static const char *title_of(const Menu *m) { return g_menu_alone && g_menu_alone() && !strncmp(m->title, "PAUSED - ", 9) ? m->title + 9 : m->title; }
static void paint_one(const Menu *m, int at, bool top) {
    static Item it[MENU_ITEMS];
    if (m->title) skin_window(m->x, TOP, m->w, HIGH, title_of(m));
    if (m->paint) m->paint(false);
    const int n = items_of(m, it);
    for (int i = 0; i < n; i++) {
        paint_item(&it[i]);
        if (!top || !g_buttons || it[i].id != at) continue;
        const Item *k = &it[i];
        g_glow.on = true;
        if (k->kind == ITEM_SLIDER) { g_glow.x = k->x - 16; g_glow.y = k->y + k->h / 2 - 18; g_glow.w = k->w + 32; g_glow.h = 36; } else { g_glow.x = k->x + 3; g_glow.y = k->y + 3; g_glow.w = k->w - 6; g_glow.h = k->h - 6; }
    }
    if (m->paint) m->paint(true);
    if (!top || !g_buttons || g_layout.hints == HINTS_OFF) return;
    // what the buttons do, small, where the game has nothing in its menus
    if (m->x < 180) return;                      // no room beside it
    const float y = 511;
    float x = 10;
    static const struct { int sign; const char *text; } h[2] = { { PAD_CROSS, "SELECT" }, { PAD_CIRCLE, "BACK" } };
    for (int i = 0; i < 2; i++) {
        const float w = roundf(skin_width(h[i].text, 14)) + 42;
        skin_window(x, y - 1, w, 30, NULL);
        skin_sign(h[i].sign, x + 6, y + 3, 22);
        skin_text(x + 33, y + 13, h[i].text, 14, 0, SKIN_WHITE);
        x += w + 5;
    }
}
bool menu_moving(void) { return g_n && g_press.t > 0; }                    // it has to be painted for the next picture as well
void menu_paint(void) {
    g_glow.on = false;
    if (!g_n || !skin_open()) { if (g_n) { LOGW("menu", "no pictures for it"); g_n = 0; } return; }
    if (g_press.t > 0) {
        const uint64_t now = plat_us();
        g_press.t = fmaxf(0, g_press.t - 4 * fminf(0.1f, (float)(now - g_press.at) / 1e6f));
        g_press.at = now;
    }
    int from = g_n - 1;
    while (from > 0 && g_stack[from].m->shade) from--;
    if (g_stack[from].m->title && g_menu_alone && g_menu_alone()) skin_box(0, 0, 960, 544, 0x9e101c5cu);
    for (int i = from; i < g_n; i++) {
        if (i > from) skin_box(0, 0, 960, 544, 0xa0060a22u);
        paint_one(g_stack[i].m, g_stack[i].at, i == g_n - 1);
    }
}
void menu_glow(void) { if (g_n && g_glow.on) overlay_glow(g_glow.x, g_glow.y, g_glow.w, g_glow.h, 0xffffe070u, 0.45f + 0.55f * pulse()); }

// ---- a question ------------------------------------------------------------------------------------------------------------------
static struct { char title[64], what[64], text[400], no[24], yes[24]; SkinColor color; void (*then)(void); float y, h; } g_ask;
static int ask_items(Item *to) {
    int n = 0;
    const float y = g_ask.y + g_ask.h - 82;
    if (g_ask.no[0]) to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 1, .x = 222, .y = y, .w = 248, .h = 62, .text = g_ask.no };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 2, .x = g_ask.no[0] ? 490 : 346, .y = y, .w = g_ask.no[0] ? 248 : 268, .h = 62, .text = g_ask.yes, .color = g_ask.color };
    return n;
}
static void ask_act(int id, int step) { (void)step; void (*then)(void) = id == 2 ? g_ask.then : NULL; menu_back(); if (then) then(); }
static void ask_paint(bool over) {
    if (over) return;
    skin_window(200, g_ask.y, 560, g_ask.h, NULL);
    skin_fit(480, g_ask.y + 40, g_ask.title, SKIN_SIZE, 1, SKIN_WHITE, 520);
    float y = g_ask.y + 80;
    if (g_ask.what[0]) { skin_fit(480, y, g_ask.what, 22, 1, SKIN_YELLOW, 520); y += 40; }
    skin_lines(480, y, 510, g_ask.text, 17, 24, 1, SKIN_WHITE, true);
}
static const Menu g_question = { .items = ask_items, .act = ask_act, .paint = ask_paint, .columns = true, .first = 2, .shade = true };
void menu_ask(const char *title, const char *what, const char *text, const char *no, const char *yes, SkinColor color, void (*then)(void)) {
    snprintf(g_ask.title, sizeof g_ask.title, "%s", title); snprintf(g_ask.what, sizeof g_ask.what, "%s", what ? what : "");
    snprintf(g_ask.text, sizeof g_ask.text, "%s", text); snprintf(g_ask.no, sizeof g_ask.no, "%s", no ? no : ""); snprintf(g_ask.yes, sizeof g_ask.yes, "%s", yes ? yes : "OK");
    g_ask.color = color; g_ask.then = then;
    skin_open();
    g_ask.h = 80 + (what ? 40 : 0) + 24 * (float)skin_lines(0, 0, 510, g_ask.text, 17, 24, 1, 0, false) + 92;
    g_ask.y = (544 - g_ask.h) / 2;
    menu_show(&g_question);
    if (color == SKIN_RED && no) menu_select(1);
}
