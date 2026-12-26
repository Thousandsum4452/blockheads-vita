// See creative.h. Main thread only, but for creative_world().
#include "creative.h"
#include "round.h"
#include "bag.h"
#include "spots.h"
#include "../core/keep.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/backups_screen.h"
#include "../ui/hints.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS(F) F(World, saveID) F(World, customRules) F(Blockhead, state) F(WorldUI, cache) F(WorldUI, windowInfo)
FIELDS(DECLARE_FIELD)
static bool g_ok;
static void *(*g_name)(int), *(*g_names)(int);  // the game's name for one of an item, and for several
static char (*g_stacks)(int, int, int);
static void *the_class(const char *name) { static void *(*get)(const char *); if (!get) *(void **)&get = so_symbol_any("objc_getClass"); return get ? get(name) : NULL; }

// ---- which worlds ---------------------------------------------------------------------------------------------------------
#define ID 32
#define WORLDS 64
static char g_ids[WORLDS][ID + 1];
static int g_n;
static bool g_read, g_on, g_rules_out;         // g_rules_out: the world has its own rules again, for as long as the list of them is open
static void *g_world;                            // the one g_on is about
static uint8_t g_rules[64];                      // its rules as they were
static void list_path(char *to, size_t size, const char *more) { snprintf(to, size, "%s/creative.txt%s", plat_data_dir(), more); }
static void read_list(void) {
    char path[256], line[128];
    g_read = true;
    list_path(path, sizeof path, "");
    FILE *f = fopen(path, "rb");
    while (f && g_n < WORLDS && fgets(line, sizeof line, f)) if (strspn(line, "0123456789abcdef") == ID) { memcpy(g_ids[g_n], line, ID); g_n++; }
    if (f) fclose(f);
}
static void write_list(void) {
    char path[256], t[256 + WORLDS * (ID + 2)];
    list_path(path, sizeof path, "");
    size_t n = (size_t)snprintf(t, sizeof t, "The worlds with creative mode. Easier to change in the game: pause menu, Options, Cheats.\r\n");
    for (int i = 0; i < g_n; i++) n += (size_t)snprintf(t + n, sizeof t - n, "%s\r\n", g_ids[i]);
    keep_text(path, t);
}
static int listed(const char *id) { for (int i = 0; i < g_n; i++) if (!strcmp(g_ids[i], id)) return i; return -1; }
static bool mark(const char *id, bool on) {      // true: that is a change
    const int at = listed(id);
    if (on == (at >= 0) || strlen(id) != ID || (on && g_n == WORLDS)) return false;
    if (on) strcpy(g_ids[g_n++], id); else memmove(g_ids[at], g_ids[at + 1], (size_t)(--g_n - at) * sizeof *g_ids);
    write_list();
    return true;
}
bool creative_has(const char *id) { if (!g_read) read_list(); return listed(id) >= 0; }
void creative_mark(const char *id, bool on) { if (!g_read) read_list(); mark(id, on); }
bool creative_world(void) { return __atomic_load_n(&g_on, __ATOMIC_RELAXED); }

// ---- the rules --------------------------------------------------------------------------------------------------------------
// Where they are in the game's structure CustomRules, and the values it has for "infinite health", "always full", "always happy",
// "no decay" (clothes, tools), "no death" and "passive" (animals).
static const struct { uint8_t at, value; } g_free[] = { { 19, 4 }, { 20, 3 }, { 21, 3 }, { 48, 0 }, { 49, 0 }, { 50, 0 }, { 23, 3 } };
enum { STATE_HEALTH = 32, STATE_HAPPY = 36, STATE_FULL = 40, STATE_ENERGY = 44, STATE_WORK = 4, STATE_SPEED = 24, STATE_TIMER = 28 };
#define STATE(type, head, at) (*(type *)(void *)((char *)&AT(char, head, Blockhead_state) + (at)))
static void set_rules(void *world, bool on) {
    uint8_t *r = &AT(uint8_t, world, World_customRules);
    for (unsigned i = 0; i < sizeof g_free / sizeof *g_free; i++) r[g_free[i].at] = on ? g_free[i].value : g_rules[g_free[i].at];
}
static void (*g_gather)(void *, void *);
static void gather(void *self, void *cmd) {      // -[Blockhead updateGatherSpeedAndAnimationForCurrentInterationAndItem]: how fast this work goes. 256 is all of it at once
    g_gather(self, cmd);
    if (!g_on || !(STATE(float, self, STATE_SPEED) > 0)) return;
    STATE(float, self, STATE_SPEED) = 256;
    STATE(float, self, STATE_TIMER) = 0.3f;      // the game looks every 0.3 seconds: now
}
static void search_tick(void);
void creative_tick(const Scene *s) {
    if (!g_ok) return;
    if (!s->ui) { creative_hide(NULL); return; }
    if (s->world != g_world) {
        char id[80];
        g_world = s->world;
        memcpy(g_rules, &AT(uint8_t, g_world, World_customRules), sizeof g_rules);
        g_on = creative_has(text_of(AT(void *, g_world, World_saveID), id, sizeof id));
        LOGD("creative", "world %s, %d in the list, creative mode %s", id, g_n, g_on ? "on" : "off");
        if (g_on) LOGI("creative", "this world has creative mode");
    }
    search_tick();
    if (!g_on || g_rules_out) return;
    set_rules(g_world, true);                    // the game may have made them anew
    void *all = SEND(SEND(g_world, "dynamicWorld"), "blockheads");
    for (int i = 0, n = count_of(all); i < n; i++) {
        void *head = item_at(all, i);
        if (STATE(float, head, STATE_HEALTH) <= 0) continue;               // he is coming back from the dead; the game does that itself
        for (int at = STATE_HEALTH; at <= STATE_ENERGY; at += 4) if (STATE(float, head, at) < 1) STATE(float, head, at) = 1;
    }
}
void creative_rules_shown(bool on) {
    if (!g_ok || !g_world || on == g_rules_out) return;
    if (on && g_on) set_rules(g_world, false);
    if (!on) memcpy(g_rules, &AT(uint8_t, g_world, World_customRules), sizeof g_rules);
    g_rules_out = on;
}
void creative_switch(void) {
    char id[80];
    void *world = controls_world();
    if (!g_ok || !world || world != g_world || strlen(text_of(AT(void *, world, World_saveID), id, sizeof id)) != ID) return;
    if (!mark(id, !g_on)) return;
    if (!g_on) backups_before_creative(id);      // items cannot be un-given, so the world as it was is kept
    if (!g_on) memcpy(g_rules, &AT(uint8_t, world, World_customRules), sizeof g_rules);
    __atomic_store_n(&g_on, !g_on, __ATOMIC_RELAXED);
    set_rules(world, g_on);
    LOGI("creative", "creative mode is %s in this world", g_on ? "on" : "off");
}

// ---- what is in it -----------------------------------------------------------------------------------------------------------
// The game has its items in eight groups for its trade portal; what cannot be traded comes from a list here. The chest shows them on
// eight pages: the workbenches have one of their own, coins are with the metals.
typedef struct { int16_t type; uint8_t page; } Thing;
enum { BENCHES = 8, PAGES = 8, FOUND = PAGES };  // the groups of the game are 0..7. FOUND: the page with what he searched for, which has no tab
static const struct { const char *name; int8_t group[2]; int16_t sign; } g_pages[PAGES] = {                      // sign: the item on its tab
    { "BLOCKS", { 0, -1 }, 0 }, { "WORKBENCHES", { BENCHES, -1 }, 0 }, { "TOOLS AND WEAPONS", { 2, -1 }, 66 }, { "CRAFTED", { 5, -1 }, 0 }, { "FOOD AND PLANTS", { 1, -1 }, 22 },
    { "CLOTHES AND ARMOR", { 3, -1 }, 0 }, { "ORE, METAL, COINS", { 4, 7 }, 72 }, { "MACHINES", { 6, -1 }, 0 } };
static const int16_t g_extra[][2] = {
    { 15, BENCHES }, { 1050, BENCHES }, { 1052, BENCHES }, { 1055, BENCHES }, { 1032, BENCHES }, { 1025, BENCHES }, { 1031, BENCHES }, { 1034, BENCHES }, { 1033, BENCHES }, { 1056, BENCHES },
    { 1061, BENCHES }, { 1071, BENCHES }, { 1084, BENCHES }, { 1086, BENCHES }, { 1085, BENCHES }, { 1095, BENCHES }, { 1096, BENCHES }, { 1097, BENCHES }, { 1078, BENCHES }, { 1079, BENCHES },
    { 1080, BENCHES }, { 1081, BENCHES }, { 1093, BENCHES }, { 270, BENCHES }, { 300, BENCHES }, { 221, BENCHES }, { 210, BENCHES },
    { 94, 2 }, { 95, 2 }, { 96, 2 }, { 97, 2 }, { 98, 2 }, { 104, 2 }, { 140, 3 }, { 141, 3 }, { 142, 3 }, { 143, 3 }, { 170, 5 }, { 301, 5 }, { 1074, 5 }, { 200, 6 },
    { 157, 5 }, { 296, 5 }, { 297, 5 },          // the flax mats and the clay jug have names but no pictures: never finished
};
#define THINGS 400
#define FOUND_MOST 96
static Thing g_thing[THINGS + FOUND_MOST];
static int g_things, g_first[PAGES + 2];         // where each page begins in it
static const int (*g_table)[6][36];              // group, row, items
static void make_list(void) {
    static uint8_t seen[1200];
    char name[80];
    if (g_things) return;
    for (int o = 0; o < PAGES; o++) {
        g_first[o] = g_things;
        for (int k = 0; k < 2; k++) for (int pass = 0, g = g_pages[o].group[k]; g >= 0 && pass < 2; pass++) for (int i = 0; i < (pass ? (int)(sizeof g_extra / sizeof *g_extra) : 6 * 36); i++) {
            const int t = pass ? (g_extra[i][1] == g ? g_extra[i][0] : 0) : g < BENCHES ? g_table[g + 1][i / 36][i % 36] : 0;
            if (t <= 0 || t >= 1200 || seen[t] || g_things == THINGS || !strcmp(text_of(g_name(t), name, sizeof name), "UNKNOWN") || !name[0]) continue;
            seen[t] = 1;
            g_thing[g_things++] = (Thing){ (int16_t)t, (uint8_t)o };
        }
    }
    g_first[PAGES] = g_first[PAGES + 1] = g_things;
    LOGI("creative", "%d things", g_things);
}

// ---- the chest -----------------------------------------------------------------------------------------------------------------
// It lies beside the player's own slots, which are open too (bag.c), and one picker goes through both. On top a tab for each page.
enum { ACROSS = 8, ROWS = 6, KEPT = ROWS + 2 };  // KEPT: rows of slots that exist; one more than can be seen, and one to spare
#define STEP 66.0f                               // screen pixels from one slot to the next
#define SLOT 64.0f
#define PANEL_W (ACROSS * (int)STEP + 34)
#define PANEL_Y 2
#define TABS (PANEL_Y + 5.0f)
#define TOP (PANEL_Y + 104.0f)                   // the first row of slots
#define PANEL_H (104 + ROWS * (int)STEP - 2)
#define FRESH 12                                 // slots that get another item in one picture,
#define FRESH_US 5000                            // and none after this time: the first ones of all take the Vita 20 ms each
static struct {
    bool open;
    int page, at;                                // at: the picked one, in the whole list
    float scroll, goal;                          // in rows of the page
    int was_at[PAGES + 1]; float was_goal[PAGES + 1];
    void *ui, *slot[KEPT][ACROSS], *tab[PAGES];   // InventoryButtons; row r of the page is in slot[r % KEPT]
    int shows[KEPT][ACROSS];                     // which thing; -1 none
    int fresh;
    uint64_t since;                              // when this picture's filling began
    Steps steps;
    char said[64]; float said_for;
    bool mine;                                   // the picker is in his own slots
    int finger, button, touched_tab; float from_y, from_scroll; bool moved;                      // by touch
    bool by_touch, began_by_touch;
    Box hand;                                    // where the hand of his own slots is
} g = { .finger = -1 };
static Scene g_scene;
static bool on_right(void) { return !g_scene.ui || YES(g_scene.ui, "inventoryIsOnRightOfScreen"); }     // his own slots
static float left_edge(void) { return on_right() ? 72.0f : 888.0f - PANEL_W; }
static int first_of_page(void) { return g_first[g.page]; }
static int on_page(void) { return g_first[g.page + 1] - g_first[g.page]; }
static int rows(void) { return (on_page() + ACROSS - 1) / ACROSS; }
static float most(void) { const int m = rows() - ROWS; return m > 0 ? (float)m : 0; }

bool creative_open(void) { return g.open; }
bool creative_mine(void) { return g.open && g.mine; }
void creative_show(const Scene *s, bool by_touch) {
    if (!g_ok || !g_on || !s->wui || !s->head || !YES(s->wui, "uiShouldBeDisplayedForCurrentBlockhead")) return;
    make_list();
    if (!g_things) return;
    if (g.at < g_first[g.page] || g.at >= g_first[g.page + 1]) g.at = g_first[g.page];
    if (g.page == FOUND) { g.page = 0; g.at = 0; g.goal = g.scroll = 0; }
    g.open = true;
    g.mine = false;
    g.said_for = 0; g.finger = g.button = g.touched_tab = -1; g.by_touch = g.began_by_touch = by_touch;
    g.steps = (Steps){ 0, 0, 0 };
    g_scene = *s;
    if (!by_touch) bag_open(&g_scene);           // its sound will do
    if (!bag_on()) game_sound("menuPop.wav", 1);
    LOGI("creative", "the chest is open");
}
void creative_hide(const Scene *s) {
    if (!g.open) return;
    g.open = g.mine = false;
    LOGI("creative", "the chest is closed");
    // Opened with a button and then touched: his slots are open because of us, and bag.c no longer knows of them.
    if (s && s->wui && !bag_on() && !g.began_by_touch) bag_slots_close(s);
}
static bool g_searching, g_search_new;
static void close_all(Scene *s) {
    creative_hide(s);
    if (bag_on()) bag_close(s);
    game_sound("click.wav", 0.8f);
}
static void buttons_forget(void);
void creative_forget(void) {
    buttons_forget();
    g.open = g.mine = g_rules_out = false;
    for (int r = 0; r < KEPT; r++) for (int c = 0; c < ACROSS; c++) if (g.slot[r][c]) { SEND(g.slot[r][c], "release"); g.slot[r][c] = NULL; }
    for (int i = 0; i < PAGES; i++) if (g.tab[i]) { SEND(g.tab[i], "release"); g.tab[i] = NULL; }
    g.ui = NULL;
    __atomic_store_n(&g_on, false, __ATOMIC_RELAXED);
    g_world = NULL;
}

static void *new_item(int type) { return SEND(SEND(SEND(the_class("InventoryItem"), "alloc"), "initWithType:dataA:dataB:subItems:dynamicObjectSaveDict:", type, 0, 0, NULL, NULL), "autorelease"); }
static void say(const char *what) { snprintf(g.said, sizeof g.said, "%s", what); g.said_for = 1.6f; }
void bench_made(int type, int n) __attribute__((weak));                    // the bench counts what he has; what comes from here and goes back is meant
// Into his slots, as Triangle does from any other chest (bag.c).
static void take(const Scene *s, bool stack) {
    enum { FULL = 99 };
    if (g.at < 0 || g.at >= g_first[g.page + 1]) return;
    const int type = g_thing[g.at].type;
    const bool stacks = !g_stacks || g_stacks(type, 0, 0);
    int want = stack && stacks ? FULL : 1, went = 0;
    void *pieces = SEND(the_class("NSMutableArray"), "array");
    for (int i = 0; i < want; i++) SEND(pieces, "addObject:", new_item(type));
    went = bag_take_new(s, pieces);              // gold slots first, then blue ones
    for (; !went && went < want; went++) if (INT(s->head, "addItemToInventory:flash:disableWarpCheck:forceSlotIndex:", new_item(type), 1, 0, -1) < 0) break;     // wherever else the game finds room
    if (bench_made) bench_made(type, went);
    if (!went) { say("NO ROOM"); game_sound("littlePop.wav", 0.4f); return; }
    char name[56];
    text_of((went > 1 ? g_names : g_name)(type), name, sizeof name);
    char t[64];
    snprintf(t, sizeof t, "+%d %.50s", went, name);
    say(t);
    game_sound("click.wav", 1);
}

static int place(void) { return g.at - first_of_page(); }                   // of the picked one on its page
static void in_view(void) {
    const float row = (float)(place() / ACROSS);
    if (g.goal > row) g.goal = row;
    if (g.goal < row - (ROWS - 1)) g.goal = row - (ROWS - 1);
}
static void pick(int to) { const int n = on_page(); g.at = first_of_page() + (to < 0 ? 0 : to >= n ? n - 1 : to); in_view(); }
static void turn_to(int page) {                  // each page is as he left it
    if (page == g.page) return;
    g.was_at[g.page] = g.at; g.was_goal[g.page] = g.goal;
    g.page = page;
    g.at = g.was_at[page]; g.goal = g.scroll = g.was_goal[page];
    if (g.at < first_of_page() || g.at >= g_first[page + 1]) { g.at = first_of_page(); g.goal = g.scroll = 0; }
    g.said_for = 0;
}
// Search: a part of a name, typed on the console's keyboard. What fits is shown on a page of its own.
static char g_words[24];
static void search(void) {
    if (g_searching || plat_keyboard_on()) return;
    g_searching = plat_keyboard_open("Search for an item", "", sizeof g_words - 1, false);
}
static bool fits(const char *name, const char *what) {
    char a[80], b[24];
    size_t n = 0, k = 0;
    for (; name[n] && n < sizeof a - 1; n++) a[n] = (char)(name[n] >= 'a' && name[n] <= 'z' ? name[n] - 32 : name[n]);
    for (; what[k] && k < sizeof b - 1; k++) b[k] = (char)(what[k] >= 'a' && what[k] <= 'z' ? what[k] - 32 : what[k]);
    a[n] = b[k] = 0;
    return strstr(a, b) != NULL;
}
static void search_tick(void) {
    char t[64] = "", name[80];
    if (!g_searching) return;
    const int r = plat_keyboard_done(t, sizeof t);
    if (!r) return;
    g_searching = false;
    char *w = t + strspn(t, " \r\n");
    w[strcspn(w, "\r\n")] = 0;
    for (size_t n = strlen(w); n && w[n - 1] == ' ';) w[--n] = 0;
    if (r < 0 || !w[0] || !g.open) return;
    int n = 0;
    Thing found[FOUND_MOST];
    for (int i = 0; i < g_things && n < FOUND_MOST; i++) if (fits(text_of(g_name(g_thing[i].type), name, sizeof name), w)) found[n++] = g_thing[i];
    LOGI("creative", "search: %d things", n);
    if (!n) { char no[64]; snprintf(no, sizeof no, "NOTHING HAS \"%.20s\"", w); say(no); game_sound("littlePop.wav", 0.4f); return; }
    if (g.page != FOUND) { g.was_at[g.page] = g.at; g.was_goal[g.page] = g.goal; }
    snprintf(g_words, sizeof g_words, "%.23s", w);
    for (char *c = g_words; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
    memcpy(g_thing + g_things, found, (size_t)n * sizeof *found);
    g_first[FOUND + 1] = g_first[FOUND] + n;
    g.page = FOUND; g.at = g_first[FOUND]; g.goal = g.scroll = 0; g.mine = false;
    for (int i = 0; i < KEPT; i++) for (int c = 0; c < ACROSS; c++) g.shows[i][c] = -1;
    g_search_new = true;
    game_sound("click.wav", 1);
}
static int beside(int turn) { return g.page == FOUND ? (turn > 0 ? 0 : PAGES - 1) : (g.page + turn + PAGES) % PAGES; }
int creative_way(void) { return on_right() ? -1 : 1; }                      // from his slots to the chest: to the left or to the right
void creative_enter(float y, int turn) {         // the picker comes over from his slots: at that height, or to the page before or after
    g.mine = false;
    g.steps = (Steps){ creative_way(), 0, 0.34f };                           // the push that brought him here is used up
    if (turn) { turn_to(beside(turn)); return; }
    int row = (int)roundf(g.scroll) + (int)fmaxf(0, fminf(ROWS - 1, (y - TOP) / STEP));
    if (row >= rows()) row = rows() - 1;
    pick(row * ACROSS + (creative_way() < 0 ? ACROSS - 1 : 0));
}
static void to_mine(const Scene *s) {
    if (!bag_on()) return;
    g.mine = true;
    bag_enter(s, TOP + ((float)(place() / ACROSS) - g.scroll) * STEP + SLOT / 2);
}
void creative_buttons(Scene *s) {
    g_scene = *s;
    if (g.said_for > 0) g.said_for -= s->dt;
    if (!bag_hand_box(s, &g.hand)) g.hand.w = 0;
    if (s->down || fabsf(s->pad.lx) + fabsf(s->pad.ly) + fabsf(s->pad.rx) + fabsf(s->pad.ry) > 0.3f) g.by_touch = false;
    if (!g.by_touch && !bag_on()) bag_open(s);
    if (g.by_touch || !bag_on()) g.mine = false;
    if (g.by_touch) bag_touch_show(s);           // his own slots stay open beside it, whatever he taps there
    const float way = g.goal - g.scroll, by = fminf(1, s->dt * 18);
    g.scroll = fabsf(way) < 0.01f ? g.goal : g.scroll + way * by;
    if (g.mine) {
        if (!bag_tick(s) || !bag_on()) creative_hide(s);                     // closed there, or he is busy
        return;
    }
    int dx = 0, dy = 0;
    const bool step = pad_steps(&g.steps, s, &dx, &dy);
    if (bag_carrying()) {                        // something of his is held over the chest: it can go in for good
        if ((step && dx == -creative_way()) || PRESSED(s, PAD_SQUARE)) { g.mine = true; game_sound("littlePop.wav", 1); }
        else if (PRESSED(s, PAD_CROSS)) { bag_give_away(s); say("GONE"); game_sound("click.wav", 1); }
        else if (PRESSED(s, PAD_CIRCLE)) { bag_put_back(s); g.mine = true; game_sound("click.wav", 0.8f); }
        return;
    }
    if (step) {
        const int at = place(), c = at % ACROSS, to = at + dy * ACROSS + (c + dx >= 0 && c + dx < ACROSS ? dx : 0);
        if (dx == -creative_way() && !dy && (c + dx < 0 || c + dx >= ACROSS || at + dx >= on_page())) { to_mine(s); if (g.mine) { game_sound("littlePop.wav", 1); return; } }
        else if (to != at && to >= 0 && to / ACROSS < rows()) { pick(to); game_sound("littlePop.wav", 1); }
    }
    if (fabsf(s->pad.ry) > 0.2f) {               // the right stick scrolls, the picker stays inside
        const float push = (fabsf(s->pad.ry) - 0.2f) / 0.8f;
        g.goal += (s->pad.ry > 0 ? -1 : 1) * (2 + 20 * push * push) * s->dt;
        g.goal = g.goal < 0 ? 0 : g.goal > most() ? most() : g.goal;
        const int first = (int)ceilf(g.goal - 0.01f), row = place() / ACROSS, last = first + ROWS - 1;
        if (row < first) g.at += (first - row) * ACROSS; else if (row > last) g.at += (last - row) * ACROSS;
        if (place() >= on_page()) g.at = g_first[g.page + 1] - 1;
    } else if (g.finger < 0) {                   // and stops at a whole row
        g.goal = roundf(g.goal);
        if (!g.by_touch) in_view();
    }
    g.goal = g.goal < 0 ? 0 : g.goal > most() ? most() : g.goal;
    if (PRESSED(s, PAD_CROSS)) take(s, false);
    else if (PRESSED(s, PAD_TRIANGLE)) take(s, true);
    else if (PRESSED(s, PAD_L) || PRESSED(s, PAD_R)) { turn_to(beside(PRESSED(s, PAD_L) ? -1 : 1)); game_sound("littlePop.wav", 1); }
    else if (PRESSED(s, PAD_SELECT)) search();
    else if (PRESSED(s, PAD_CIRCLE)) { if (g.page == FOUND) { turn_to(0); game_sound("littlePop.wav", 1); } else close_all(s); }
    else if (PRESSED(s, PAD_SQUARE)) { to_mine(s); game_sound("littlePop.wav", 1); }
    else if (PRESSED(s, PAD_START)) { close_all(s); SEND(s->world, "pauseButtonTapped"); }
}
void creative_hints(void) {
    if (g.mine) { bag_hints(); return; }
    if (bag_carrying()) { hint(PAD_CROSS, "Give it back for good"); hint(PAD_CIRCLE, "Keep it"); return; }
    hint(PAD_CROSS, "Take one");
    hint(PAD_TRIANGLE, "Take a stack");
    if (most() > 0) hint(UI_RSTICK, "Scroll");
    hint(PAD_L, NULL); hint(PAD_R, "Other kind");
    if (bag_on()) hint(PAD_SQUARE, "My inventory");
    hint(PAD_SELECT, "Search");
    hint(PAD_CIRCLE, g.page == FOUND ? "Back" : "Close");
}

// ---- by touch --------------------------------------------------------------------------------------------------------------------
// His own slots are the game's: a finger on them is not for us.
enum { ONE, STACK, SEARCH, CLOSE, BUTTONS, HAND = BUTTONS };                       // HAND: his own, above his slots. It opened all of this, and closes it
#define BUTTON_W 138
#define BUTTON_H 40
#define BUTTON_STEP 141
#define BUTTONS_Y (PANEL_Y + PANEL_H + 1)
#define BUTTONS_W (BUTTON_STEP * (BUTTONS - 1) + BUTTON_W)
static int g_do = -1, g_do_at = -1, g_do_tab = -1;                          // for the next tick: a button, a slot or a tab that was tapped
static int slot_under(TouchPoint p) {
    const float x = p.x - (left_edge() + 10), y = p.y - TOP;
    if (x < 0 || x >= ACROSS * STEP || y < 0 || y >= ROWS * STEP) return -1;
    const int i = (int)floorf(y / STEP + g.scroll) * ACROSS + (int)(x / STEP);
    return i >= 0 && i < on_page() ? first_of_page() + i : -1;
}
static int tab_under(TouchPoint p) { const float x = p.x - (left_edge() + 10); return p.y < TABS + SLOT + 3 && x >= 0 && x < PAGES * STEP ? (int)(x / STEP) : -1; }
static bool his_side(TouchPoint p) { return on_right() ? p.x > left_edge() + PANEL_W + 2 : p.x < left_edge() - 2; }
bool creative_took(TouchKind kind, TouchPoint p) {
    if (!g.open) return false;
    if (kind == TOUCH_DOWN) {
        if (!g.by_touch) { g.by_touch = true; bag_leave(); }
        const bool hand = g.hand.w > 0 && p.x >= g.hand.x && p.x < g.hand.x + g.hand.w && p.y >= g.hand.y && p.y < g.hand.y + g.hand.h;
        if (his_side(p) && !hand) return false;
        if (g.finger >= 0) return true;
        g.finger = p.id; g.moved = false;
        g.from_y = p.y; g.from_scroll = g.goal; g.button = -1;
        g.touched_tab = hand ? -1 : tab_under(p);
        for (int i = 0; i < BUTTONS; i++) if (p.x >= left_edge() + (float)(i * BUTTON_STEP) - 4 && p.x < left_edge() + (float)(i * BUTTON_STEP) + BUTTON_W + 4 && p.y >= BUTTONS_Y) g.button = i;
        if (hand) g.button = HAND;
        return true;
    }
    if (p.id != g.finger) return false;
    if (kind == TOUCH_MOVE) {
        if (fabsf(p.y - g.from_y) > 14) g.moved = true;
        if (g.moved && g.button < 0 && g.touched_tab < 0) { g.goal = g.from_scroll + (g.from_y - p.y) / STEP; g.goal = g.goal < 0 ? 0 : g.goal > most() ? most() : g.goal; g.scroll = g.goal; }
        return true;
    }
    g.finger = -1;
    if (kind == TOUCH_UP) { if (g.touched_tab >= 0) g_do_tab = g.touched_tab; else if (g.button >= 0) g_do = g.button; else if (!g.moved) g_do_at = slot_under(p); }
    g.button = g.touched_tab = -1;
    return true;
}
void creative_touch_tick(Scene *s) {
    if (g_do_tab >= 0 && g_do_tab != g.page) { turn_to(g_do_tab); game_sound("littlePop.wav", 1); }
    if (g_do_at >= 0) { if (g_do_at == g.at) take(s, false); else { g.at = g_do_at; g.said_for = 0; game_sound("littlePop.wav", 1); } }     // once: choose it; again: take one
    if (g_do == ONE) take(s, false); else if (g_do == STACK) take(s, true); else if (g_do == SEARCH) search(); else if (g_do == CLOSE) close_all(s); else if (g_do == HAND) { close_all(s); bag_slots_close(s); bag_hold(s, 0, -1); }
    g_do = g_do_at = g_do_tab = -1;
}

// ---- drawing -----------------------------------------------------------------------------------------------------------------------
#define BAR_H ((int)(ROWS * STEP))
static uint32_t *g_panel;
static void panel(void) {                        // the box behind the slots; what changes often lies over it
    static int had = -1;
    const bool fresh = !g_panel || had != g.page || g_search_new;
    if (!g_panel) g_panel = malloc((size_t)PANEL_W * PANEL_H * 4);
    if (!g_panel) return;
    if (fresh) {
        had = g.page;
        g_search_new = false;
        char title[48];
        snprintf(title, sizeof title, g.page == FOUND ? "\"%s\": %d" : "%s", g.page == FOUND ? g_words : g_pages[g.page].name, on_page());
        memset(g_panel, 0, (size_t)PANEL_W * PANEL_H * 4);
        ui_paint_on(g_panel, PANEL_W, PANEL_H);
        ui_box(0, 0, PANEL_W, PANEL_H, 0xffb8c8e8u);
        ui_box(2, 2, PANEL_W - 4, PANEL_H - 4, 0xf00c1c48u);
        ui_box(2, 2, PANEL_W - 4, 70, 0xff081030u);
        ui_box(2, 72, PANEL_W - 4, 30, 0xff2c56a0u);
        if (g.page < PAGES) ui_box(10 + (float)g.page * STEP - 3, 2, SLOT + 6, 70, 0xff2c56a0u);                                     // the tab of this page is one with the line below it
        ui_text(PANEL_W - 230, 72, 216, 30, title, 16, 2, 0xffc8d8f4u);
        if (most() > 0) ui_box(PANEL_W - 16, 104, 6, (float)BAR_H - 2, 0xff0a1238u);
        ui_paint_on(NULL, 0, 0);
    }
    overlay_picture(OVERLAY_CHEST, g_panel, PANEL_W, PANEL_H, left_edge(), PANEL_Y, 1, fresh);
}
#define WORDS_W (PANEL_W - 28 - 216)
#define WORDS_H 30
static void words(void) {                        // what the picker is on, and where on the page this is
    static uint32_t px[WORDS_W * WORDS_H], bar[4 * 64];
    static char had[128];
    char name[128] = "";
    const bool giving = !g.mine && bag_carrying();
    if (giving) {
        char what[96];
        bag_carried(what, sizeof what);
        snprintf(name, sizeof name, "GIVE BACK %s?", what);
    }
    else if (g.said_for > 0) snprintf(name, sizeof name, "%s", g.said);
    else if (g.mine) snprintf(name, sizeof name, "%s", bag_name());
    else text_of(g_name(g_thing[g.at].type), name, sizeof name);
    bool fresh = strcmp(name, had) != 0;
    if (fresh) {
        snprintf(had, sizeof had, "%s", name);
        memset(px, 0, sizeof px);
        ui_paint_on(px, WORDS_W, WORDS_H);
        ui_text(0, 0, WORDS_W, WORDS_H, name, 21, 0, g.said_for > 0 || giving ? 0xffffe680u : 0xffffffffu);
        ui_paint_on(NULL, 0, 0);
    }
    overlay_picture(OVERLAY_CHEST_NAME, px, WORDS_W, WORDS_H, left_edge() + 14, PANEL_Y + 72, 1, fresh);
    if (most() <= 0) return;
    fresh = !bar[0];
    if (fresh) memset(bar, 0xff, sizeof bar);
    overlay_picture(OVERLAY_CHEST_BAR, bar, 4, 64, left_edge() + PANEL_W - 15, TOP + (float)(BAR_H - 66) * g.scroll / most(), 0.9f, fresh);
}
static RoundButton g_round[BUTTONS];
static void buttons_forget(void) { for (int i = 0; i < BUTTONS; i++) round_forget(&g_round[i]); }
static void touch_buttons(const float m[16], float dt) {
    static const char *const words[BUTTONS] = { "TAKE ONE", "STACK", "SEARCH", "CLOSE" };
    for (int i = 0; i < BUTTONS; i++) round_draw(&g_round[i], &g_scene, m, dt, left_edge() + (float)(i * BUTTON_STEP), BUTTONS_Y, BUTTON_W, BUTTON_H, words[i], i == CLOSE ? ROUND_BLUE : ROUND_GREEN, i == g.button);
}
static void *new_button(const float m[16]) {     // it lies in the corner of the screen and is drawn somewhere else
    const uint32_t size = bits(40), x = bits(-m[12] / m[0] - 20), y = bits(-m[13] / m[5] - 20);                                         // the middle of the screen
    void *is = SEND(the_class("InventoryButton"), "alloc");
    return is ? SEND(is, "initWithFrame:cache:windowInfo:textFrame:alignment:title:topLevel:isChest:clothingSubSlotIndex:world:", x, y, size, size, AT(void *, g_scene.wui, WorldUI_cache), AT(void *, g_scene.wui, WorldUI_windowInfo), 0, 0, 0, 0, 2, NULL, 0, 1, -1, g_scene.world) : NULL;
}
static void fill(void *b, int type) { SEND(b, "updateItem:", type ? SEND(the_class("NSMutableArray"), "arrayWithObject:", new_item(type)) : SEND(the_class("NSMutableArray"), "array")); }
static bool may_fill(void) {                     // at least one in every picture
    if (g.fresh <= 0 || (g.fresh < FRESH && plat_us() - g.since > FRESH_US)) return false;
    g.fresh--;
    return true;
}
static void *slot_for(int row, int c, const float m[16]) {                 // NULL: not in this picture yet
    void **b = &g.slot[row % KEPT][c];
    int *shows = &g.shows[row % KEPT][c];
    const int want = g_thing[first_of_page() + row * ACROSS + c].type;
    if (*b && *shows == want) return *b;
    if (!may_fill()) return NULL;               // a page comes in a few pictures, so that none takes long
    if (!*b) *b = new_button(m);
    if (*b) { *shows = want; fill(*b, want); }
    return *b;
}
static void draw_slot(void *b, const float m[16], float dt, float x, float y) { spots_render_slot(b, m, dt, (x + SLOT / 2 - 480) / 480 / m[0], (272 - y - SLOT / 2) / 272 / m[5]); }
static void (*g_before)(const float *, float);   // what else is drawn there (bag.c)
static void front(const float m[16], float dt) {
    if (g_before) g_before(m, dt);
    if (!g.open || !g_things || fabsf(m[0]) < 1e-6f || fabsf(m[5]) < 1e-6f) return;
    if (g.ui != g_scene.wui) { memset(g.slot, 0, sizeof g.slot); memset(g.tab, 0, sizeof g.tab); g.ui = g_scene.wui; }
    panel();
    const int first = (int)floorf(g.scroll);
    const float part = g.scroll - (float)first, x0 = left_edge() + 10;
    g.fresh = FRESH;
    g.since = plat_us();
    for (int i = 0; i < PAGES; i++) {
        if (!g.tab[i] && may_fill() && (g.tab[i] = new_button(m))) fill(g.tab[i], g_pages[i].sign ? g_pages[i].sign : g_thing[g_first[i]].type);
        if (g.tab[i]) draw_slot(g.tab[i], m, dt, x0 + (float)i * STEP, TABS);
        if (i == g.page) overlay_glow(x0 + (float)i * STEP + 2, TABS + 2, SLOT - 4, SLOT - 4, 0xffffffffu, 0.9f);
    }
    for (int r = part > 0.08f ? first + 1 : first; r < first + ROWS + (part > 0.92f) && r < rows(); r++) for (int c = 0; c < ACROSS; c++) {                 // only rows that are all in the panel
        if (r * ACROSS + c >= on_page()) break;
        const float x = x0 + (float)c * STEP, y = TOP + ((float)(r - first) - part) * STEP;
        void *b = slot_for(r, c, m);
        if (b) draw_slot(b, m, dt, x, y);
        if (r * ACROSS + c == place() && !g.mine && !bag_carrying()) overlay_glow(x + 2, y + 2, SLOT - 4, SLOT - 4, 0xffffe070u, 0.65f + 0.35f * pulse());
    }
    if (!g.mine && bag_carrying()) overlay_glow(left_edge() + 6, TOP, PANEL_W - 12, (float)BAR_H - 6, 0xffff8060u, 0.5f + 0.35f * pulse());
    words();
    if (g.by_touch) touch_buttons(m, dt);
}
int creative_bench(const Scene *s, int i);
int creative_bench(const Scene *s, int i) {      // the bench tries them all: takes that one. Its type; -1: there are no more
    if (!g_ok || !g_on) return 0;
    make_list();
    if (i >= g_things) return -1;
    g.at = i;
    g.page = g_thing[i].page;
    take(s, false);
    return g_thing[i].type;
}

bool creative_setup(uintptr_t app) {
    static const struct { uint32_t at, is; } know[] = { { 0xcec8e4, 0xe24dd018u }, { 0xcef4b8, 0xe92d4800u }, { 0xe11ae0 + 864, 1048 }, { 0xe11ae0 + 868, 1049 }, { 0xe11ae0 + 2 * 864, 4 } };
    int missing = 0;
    FIELDS(FIND_FIELD)
    for (unsigned i = 0; i < sizeof know / sizeof *know; i++) if (*(const uint32_t *)(app + know[i].at) != know[i].is) missing++;
    if (*(const uint32_t *)(app + 0xbae630) >> 16 != 0xe92d) missing++;
    *(void **)&g_stacks = so_symbol_any("_Z19itemTypeIsStackable8ItemTypett");
    if (missing || !g_stacks) { LOGW("creative", "not the code expected; there is no creative mode"); return false; }
    *(void **)&g_name = (void *)(app + 0xcec8e4);
    *(void **)&g_names = (void *)(app + 0xcef4b8);
    g_table = (const int (*)[6][36])(app + 0xe11ae0);
    *(void **)&g_gather = so_hook_arm_keep(app + 0xbae630, (void *)gather);
    g_before = g_spots_front;
    g_spots_front = front;
    return g_ok = g_gather != NULL;
}
