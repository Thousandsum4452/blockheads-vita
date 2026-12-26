// See bag.h.
#include "bag.h"
#include "creative.h"
#include "focus.h"
#include "quick.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/hints.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define FIELDS(F) F(WorldUI, alwaysDisplayAllSubItemsDueToHandTapped) F(WorldUI, inventoryButtons) F(WorldUI, selectedInventoryIndex) F(WorldUI, selectedInventoryButton) F(WorldUI, uiManager) F(WorldUI, chestUI) F(WorldUI, tradingPostSellUI) F(WorldUI, dragItems) F(WorldUI, dragToIndex) F(WorldUI, dragToSubIndex) \
    F(WorldUI, blockheadButtons) F(WorldUI, selectedBlockheadIndex) F(WorldUI, cache) F(WorldUI, windowInfo) F(WorldUI, dragActive) \
    F(WorldUI, currentBlockhead) F(WorldUI, dragFromIndex) F(WorldUI, dragFromSubIndex) F(WorldUI, fromDragSlot) F(WorldUI, dragIsInsideInitialButton) \
    F(ChestUI, worldUI) F(ChestUI, dragToButton) F(ChestUI, dragFromIndex) F(ChestUI, fromDragSlot) F(ChestUI, dragIsInsideInitialButton) \
    F(ChestUI, currentChest) F(ChestUI, inventoryButtons) F(ChestUI, dragItems) F(ChestUI, dragToIndex) F(ChestUI, portalChestManager) F(ChestUI, dragActive) \
    F(GameUIView, displayed) F(InventoryButton, subButtons) F(InventoryButton, currentItem) \
    F(Blockhead, inventoryChangedThisFrameSlots) F(Blockhead, subInventoryChangedThisFrameSlots)
FIELDS(DECLARE_FIELD)

enum { OWN, CHEST, HEADS, SIDES };             // the player's slots, the chest's, and the buttons of his Blockheads
enum { SLOTS = 8, PARTS = 4, FULL = 99, PORTAL_CHEST = 4 };
#define ANY (-9)                                 // as a slot: wherever there is room
typedef struct { int8_t side, i, part; } Place;  // part: of a basket, or of the clothes in slot 0; -1: the slot itself, or a whole Blockhead
static struct {
    bool on, asked;                              // asked: opened with the button, so it stays without a chest
    Place at, last[SIDES];                           // the picker, and where it was on each side
    bool carrying;
    Place from;                                  // where the carried stack still is
    int n, type;
    void *card[2], *card_ui;                     // two slots of our own: an empty one, and over it the one that shows what is carried
    bool card_moved;
    Steps steps;
    float shake;                                 // seconds left of showing "not there"
    char name[96];                               // for the label: what is at the picker, or carried
    const char *said; float said_for;            // instead of that, for a moment
} g;
static bool g_deep;                              // what he has comes from deeper in a basket than its gold slot, and he chose that himself
static Place g_had = { OWN, 0, -1 }, g_before;   // the last stack in his hand; the one before the last step
static uint64_t g_before_us;
static bool g_ok;
static Scene g_scene;                            // of the present tick, for drawing
static void *(*g_name[2])(int);                  // the game's names for items: one, several
static void *(*g_dodo)(int);
static char (*g_stacks)(int, int, int);           // tools do not; may be missing
static char (*g_worn)(int);                      // clothes; may be missing
static char (*g_modified)(int);                  // a container that can be filled while it is carried: a basket

bool bag_on(void) { return g.on; }
static bool same(Place a, Place b) { return a.side == b.side && a.i == b.i && a.part == b.part; }
static int8_t *changed(const Scene *s, Place p) { return p.part < 0 ? &AT(int8_t, s->head, Blockhead_inventoryChangedThisFrameSlots) + p.i : &AT(int8_t, s->head, Blockhead_subInventoryChangedThisFrameSlots) + p.i * PARTS + p.part; }

// ---- looking at slots -------------------------------------------------------------------------------------------------
static void *chest_ui(const Scene *s) { void *c = AT(void *, s->wui, WorldUI_chestUI); return c && AT(char, c, GameUIView_displayed) ? c : NULL; }
static void *chest_of(const Scene *s) { void *c = chest_ui(s); return c ? AT(void *, c, ChestUI_currentChest) : NULL; }
static void *slots_of(const Scene *s, int side) { void *c; return side == OWN ? SEND(s->head, "inventoryItems") : (c = chest_of(s)) ? SEND(c, "inventoryItems") : NULL; }
static void *items(const Scene *s, Place p) {    // the stack there, one object for each piece; NULL: there is no such slot
    if (p.side == HEADS) return NULL;
    void *slot = item_at(slots_of(s, p.side), p.i);
    if (p.part < 0 || !slot) return slot;
    void *first = item_at(slot, 0);
    return first ? item_at(SEND(first, "subItems"), p.part) : NULL;
}
static int type_at(const Scene *s, Place p) { void *first = item_at(items(s, p), 0); return first ? INT(first, "itemType") : 0; }
static bool is_basket(const Scene *s, Place p) { int t = p.side == OWN && p.part < 0 && p.i > 0 ? type_at(s, p) : 0; return t && g_modified(t); }
static void say(const char *what) { g.said = what; g.said_for = what[0] ? 2.5f : 0; }
static bool is_hand(Place p) { return p.side == OWN && !p.i && p.part < 0; }                               // in there is only the hand itself, which must stay
static int amount(const Scene *s, Place p) { return is_hand(p) ? 0 : count_of(items(s, p)); }
static void *button_at(const Scene *s, Place p) {
    if (p.side == CHEST) { void *c = chest_ui(s); return c ? item_at(AT(void *, c, ChestUI_inventoryButtons), p.i) : NULL; }
    if (p.side == HEADS) return item_at(AT(void *, s->wui, WorldUI_blockheadButtons), p.i);
    void *b = item_at(AT(void *, s->wui, WorldUI_inventoryButtons), p.i);
    return p.part < 0 || !b ? b : item_at(AT(void *, b, InventoryButton_subButtons), p.part);
}

#define MOST 80
static struct { Place p; Spot s; } g_all[MOST];  // every slot in the present picture
static int g_n;
static void add(const Scene *s, Place p) {
    const Spot *spot = spot_of(button_at(s, p));
    if (spot && g_n < MOST) { g_all[g_n].p = p; g_all[g_n++].s = *spot; }
}
static void look_around(const Scene *s) {
    g_n = 0;
    for (int8_t i = 0; i < SLOTS; i++) {
        void *b = button_at(s, (Place){ OWN, i, -1 });
        add(s, (Place){ OWN, i, -1 });
        for (int8_t k = 0, n = (int8_t)(b ? count_of(AT(void *, b, InventoryButton_subButtons)) : 0); k < n; k++) add(s, (Place){ OWN, i, k });
    }
    void *c = chest_ui(s);
    for (int8_t i = 0, n = (int8_t)(c ? count_of(AT(void *, c, ChestUI_inventoryButtons)) : 0); i < n; i++) add(s, (Place){ CHEST, i, -1 });
    for (int8_t i = 0, n = (int8_t)(c ? 0 : count_of(AT(void *, s->wui, WorldUI_blockheadButtons))); i < n; i++) add(s, (Place){ HEADS, i, -1 });
}
static const Spot *seen(Place p) { for (int i = 0; i < g_n; i++) if (same(g_all[i].p, p)) return &g_all[i].s; return NULL; }

// ---- the picker --------------------------------------------------------------------------------------------------------
static void put_picker(Place p) { if (!same(g.at, p)) g.card_moved = true; g.at = p; g.last[p.side] = p; }
static bool step(int dx, int dy) {               // to the nearest slot that way
    const Spot *from = seen(g.at);
    int best = -1;
    float least = 1e9f;
    if (!from) return false;
    for (int i = 0; i < g_n; i++) {
        if ((g_all[i].p.side == HEADS) != (g.at.side == HEADS)) continue;      // across the whole screen only with L and R
        float x = g_all[i].s.cx - from->cx, y = g_all[i].s.cy - from->cy, on = dx ? x * (float)dx : y * (float)dy, off = fabsf(dx ? y : x);
        if (on < 12) continue;
        float cost = on + off * 2.5f;
        if (off > 34 && (off > on || (dx && creative_open()))) continue;    // more beside than ahead; beside the chest with all items a step to the side stays in its row
        if (cost < least) { least = cost; best = i; }
    }
    if (best < 0) return false;
    put_picker(g_all[best].p);
    return true;
}
static void other_side(int to) {
    if (seen(g.last[to])) { put_picker(g.last[to]); return; }
    for (int i = 0; i < g_n; i++) if (g_all[i].p.side == to) { put_picker(g_all[i].p); return; }
}

// ---- moving stacks -----------------------------------------------------------------------------------------------------
static void *new_list(void *of) { static void *cls; if (!cls) cls = objc_class("NSMutableArray"); return of ? SEND(cls, "arrayWithArray:", of) : SEND(cls, "array"); }
static void *last_ones(void *stack, int n) {     // the last n pieces, in a list of their own
    void *l = new_list(NULL);
    for (int c = count_of(stack), i = c > n ? c - n : 0; i < c; i++) SEND(l, "addObject:", item_at(stack, i));
    return l;
}
static void show(const Scene *s, Place p, void *stack) {                   // on its button; the game does it itself for the player's own slots, a little later
    void *b = button_at(s, p);
    if (b && stack) SEND(b, "updateItem:", stack);
}
bool bag_hold(const Scene *s, int i, int part) {
    void *b = item_at(AT(void *, s->wui, WorldUI_inventoryButtons), i), *was = AT(void *, s->wui, WorldUI_selectedInventoryButton);
    if (!b) return false;
    g_deep = false;
    if (was) { SEND(was, "setHighlighted:", 0); SEND(was, "setHoverSelectedDisabled:", 0); }
    AT(int, s->wui, WorldUI_selectedInventoryIndex) = i;
    AT(void *, s->wui, WorldUI_selectedInventoryButton) = b;
    SEND(b, "setHoverSelectedDisabled:", 0);
    SEND(b, "setHighlighted:", 1);
    if (i > 0 && part >= 0 && part < count_of(AT(void *, b, InventoryButton_subButtons))) SEND(b, "selectSubButtonAtIndex:", part);
    SEND(AT(void *, s->wui, WorldUI_uiManager), "selectedToolChanged:", i);
    if (i > 0) g_had = (Place){ OWN, (int8_t)i, (int8_t)part };
    return true;
}
static bool allowed(const Scene *s, Place to, void *pieces) {              // the game's own rule for letting go of these there
    if (to.side == CHEST) {
        void *c = chest_ui(s), *was;
        const Spot *spot = seen(to);
        if (!c || (spot && !spot->enabled)) return false;
        was = AT(void *, c, ChestUI_dragItems);
        AT(void *, c, ChestUI_dragItems) = pieces;
        bool yes = YES(c, "canDragCurrentItemsToButtonAtIndex:", to.i);
        AT(void *, c, ChestUI_dragItems) = was;
        return yes;
    }
    void *was = AT(void *, s->wui, WorldUI_dragItems);
    AT(void *, s->wui, WorldUI_dragItems) = pieces;
    bool yes = YES(s->wui, "canDragCurrentItemsToButtonAtIndex:subIndex:", to.i, to.part);
    AT(void *, s->wui, WorldUI_dragItems) = was;
    return yes;
}
static bool inside_itself(const Scene *s, Place from, Place to) { return from.side == OWN && to.side == OWN && from.part < 0 && to.i == from.i && to.part != from.part && is_basket(s, from); }

// Takes up to n pieces from one slot to another; ANY: wherever there is room on that side. Returns how many went.
static int move(const Scene *s, Place from, Place to, int n) {
    void *stack = items(s, from), *c = chest_ui(s), *chest = chest_of(s);
    int had = amount(s, from), went = 0;
    if (n > had) n = had;
    if (!stack || n <= 0 || same(from, to) || is_hand(to) || ((from.side == CHEST || to.side == CHEST) && !chest)) return 0;
    bool any = to.i == ANY;
    void *pieces = last_ones(stack, n);
    if (!any && (inside_itself(s, from, to) || !allowed(s, to, pieces))) return 0;
    bool portal = chest && INT(chest, "chestType") == PORTAL_CHEST;
    if (from.side == OWN && to.side == OWN) {
        if (any) return 0;
        SEND(s->head, "moveInventoryItemsFromIndex:fromSubIndex:toIndex:toSubIndex:count:", from.i, from.part, to.i, to.part, n);
        went = had - count_of(stack);
    } else if (from.side == OWN) {               // as a tap on the player's own slot does while a chest is open
        AT(int, c, ChestUI_dragToIndex) = any ? -1 : to.i;
        went = INT(c, "acceptDragItems:assignSlot:", pieces, any);
        AT(int, c, ChestUI_dragToIndex) = -1;
        if (went > 0) SEND(s->head, "removeInventoryItemsFromIndex:fromSubIndex:count:", from.i, from.part, went); else went = 0;
    } else if (to.side == OWN) {                 // as a tap on the chest's slot does
        AT(int, s->wui, WorldUI_dragToIndex) = any ? -1 : to.i;
        AT(int, s->wui, WorldUI_dragToSubIndex) = any ? -1 : to.part;
        void *moved = SEND(s->wui, "acceptDragItems:assignSlot:", pieces, any);
        went = count_of(moved);
        if (went > 0) {
            SEND(stack, "removeObjectsInArray:", moved);
            SEND(chest, "contentsDidChange");
            if (portal) SEND(AT(void *, c, ChestUI_portalChestManager), "itemsRemovedToInventory:andOrDropped:", moved, NULL);
        }
        show(s, from, stack);
    } else if (!any) {
        void *owner = portal ? AT(void *, c, ChestUI_portalChestManager) : chest;
        if (portal) SEND(owner, "moveInventoryItemsWithinChestFromArray:toIndex:count:", stack, to.i, n);
        else SEND(owner, "moveInventoryItemsFromArray:toIndex:count:", stack, to.i, n);
        went = had - count_of(stack);
        SEND(chest, "contentsDidChange");
        show(s, from, stack);
        show(s, to, items(s, to));
    }
    LOGD("bag", "%d of %d pieces of %d from %d/%d/%d to %d/%d/%d", went, n, g.type, from.side, from.i, from.part, to.side, to.i, to.part);
    return went;
}
// Two whole stacks change places. The game has no such move, so the lists themselves swap what is in them.
static bool swap(const Scene *s, Place a, Place b) {
    void *x = items(s, a), *y = items(s, b), *chest = chest_of(s);
    if (!x || !y || !amount(s, a) || !amount(s, b) || inside_itself(s, a, b) || inside_itself(s, b, a)) return false;
    if ((a.side == CHEST || b.side == CHEST) && (!chest || INT(chest, "chestType") == PORTAL_CHEST)) return false;
    if (a.side == OWN && b.side == OWN && a.i == b.i && (a.part < 0 || b.part < 0)) return false;                // a basket with a piece of itself
    if ((is_basket(s, a) && b.part >= 0) || (is_basket(s, b) && a.part >= 0)) return false;                      // no basket goes into a basket this way
    void *xs = new_list(x), *ys = new_list(y);
    for (int k = 0; k < 2; k++) {                // clothes only where they can be worn, and one at a time
        Place to = k ? a : b;
        void *in = k ? ys : xs, *was = k ? xs : ys;
        if (to.side != OWN || to.i) continue;
        void *there = items(s, to);
        SEND(there, "removeAllObjects");
        bool yes = to.part >= 0 && count_of(in) == 1 && allowed(s, to, in);
        SEND(there, "setArray:", was);
        if (!yes) return false;
    }
    for (int k = 0; k < 2; k++) {
        Place p = k ? b : a, other = k ? a : b;
        if (p.side == OWN && other.side == CHEST) for (int i = 0, n = count_of(k ? ys : xs); i < n; i++) SEND(s->head, "itemWillBeRemovedFromInventory:", item_at(k ? ys : xs, i));
    }
    SEND(x, "setArray:", ys);
    SEND(y, "setArray:", xs);
    for (int k = 0; k < 2; k++) { Place p = k ? b : a; if (p.side == OWN) *changed(s, p) = 1; show(s, p, k ? y : x); }
    if (a.side == CHEST || b.side == CHEST) SEND(chest, "contentsDidChange");
    LOGD("bag", "swapped %d/%d/%d and %d/%d/%d", a.side, a.i, a.part, b.side, b.i, b.part);
    return true;
}

// ---- carrying ----------------------------------------------------------------------------------------------------------
static void refuse(const Scene *s, Place p) {
    void *b = button_at(s, p);
    if (b && p.side != HEADS) SEND(b, "flash:", 1);                        // red; the button of a Blockhead cannot, and asking it would hang the game
    game_sound("littlePop.wav", 0.4f);
}
static void show_rest(const Scene *s) {          // the slot it came from shows what stays there
    void *stack = items(s, g.from), *b = button_at(s, g.from);
    int rest = count_of(stack) - g.n;
    if (!b || !stack || rest < 0 || count_of(AT(void *, b, InventoryButton_currentItem)) == rest) return;
    void *l = new_list(NULL);
    for (int i = 0; i < rest; i++) SEND(l, "addObject:", item_at(stack, i));
    SEND(b, "updateItem:", l);
}
static void let_go(const Scene *s) {             // it was never away: only its slot shows it again
    if (!g.carrying) return;
    g.carrying = false;
    if (s) show(s, g.from, items(s, g.from));
}
static bool take(const Scene *s, int n) {
    int have = amount(s, g.at);
    if (have <= 0 || n <= 0) return false;
    g.carrying = true;
    g.from = g.at;
    g.n = n < have ? n : have;
    g.type = type_at(s, g.at);
    g.card_moved = true;
    show_rest(s);
    game_sound("click.wav", 1);
    return true;
}
static Place held(const Scene *s) {
    int i = AT(int, s->wui, WorldUI_selectedInventoryIndex);
    Place p = { OWN, (int8_t)(i < 0 || i >= SLOTS ? 0 : i), -1 };
    if (is_basket(s, p)) p.part = (int8_t)(INT(item_at(items(s, p), 0), "selectedSubItemIndex") & 255);
    return p;
}
// With gold slots a basket stands for what is in its gold one, unless he chose something else in it (X twice).
static bool gold(const Scene *s, int i) { return g_layout.draw == DRAW_GOLD && i > 0 && is_basket(s, (Place){ OWN, (int8_t)i, -1 }) && amount(s, (Place){ OWN, (int8_t)i, QUICK_PART }) > 0; }
static void hold_gold(const Scene *s) {
    const Place now = held(s);
    if (!(g_deep && amount(s, now) > 0) && now.part != QUICK_PART && gold(s, now.i)) bag_hold(s, now.i, QUICK_PART);
}
static void after(const Scene *s, Place to) {    // a stack that was put into a slot is the one in his hand
    if (to.side == OWN && to.i > 0) {
        int part = to.part;
        if (gold(s, to.i)) part = QUICK_PART;
        else if (part < 0 && is_basket(s, to)) { void *first = item_at(items(s, to), 0); part = first ? INT(first, "selectedSubItemIndex") & 255 : -1; }
        bag_hold(s, to.i, part);
    }
}
static void put(const Scene *s, int n) {
    Place to = g.at;
    if (to.side == HEADS) { game_sound("littlePop.wav", 0.4f); return; }
    if (same(to, g.from)) {                      // so X twice: into his hand, also from deep in a basket
        let_go(s);
        if (to.side == OWN && to.i > 0 && to.part > QUICK_PART) { bag_hold(s, to.i, to.part); g_deep = true; } else after(s, to);
        game_sound("click.wav", 0.8f);
        return;
    }
    if (n > g.n) n = g.n;
    show(s, g.from, items(s, g.from));
    int went = move(s, g.from, to, n);
    if (went <= 0 && n == g.n && g.n == amount(s, g.from) && swap(s, g.from, to)) went = n;
    if (went <= 0) { refuse(s, to); show_rest(s); return; }
    after(s, to);
    game_sound("click.wav", 1);
    g.n -= went;
    g.card_moved = true;
    if (g.n <= 0) g.carrying = false; else show_rest(s);
}
// Triangle: to where it belongs, as Shift and a click do in Minecraft (0.10.3). A chest that is open comes first, then clothes; what is left goes
// between the gold slots and the blue ones. Gold: a slot that is not a basket, and of each basket the one beside it. When all are full it stays.
static int into(const Scene *s, Place from, bool gold_ones, bool some_there, int n) {                                                // some_there: only onto stacks of the same; else into empty ones
    int went = 0;
    for (int8_t i = 1; i < SLOTS && n > 0; i++) {
        const bool basket = is_basket(s, (Place){ OWN, i, -1 });
        if (!gold_ones && !basket) continue;
        for (int8_t part = !basket ? -1 : gold_ones ? QUICK_PART : 0; part < (basket ? PARTS : 0) && n > 0; part++) {
            const Place p = { OWN, i, part };
            if (basket && gold_ones && part != QUICK_PART) break;
            if ((basket && !gold_ones && part == QUICK_PART) || same(p, from)) continue;
            const int there = amount(s, p);
            if (some_there ? !there || type_at(s, p) != g.type : there > 0) continue;
            const int k = move(s, from, p, n);
            if (k > 0) { n -= k; went += k; }
        }
    }
    return went;
}
static int into_both(const Scene *s, Place from, bool gold_ones, int n) { const int went = into(s, from, gold_ones, true, n); return went + (went < n ? into(s, from, gold_ones, false, n - went) : 0); }
static bool is_gold(const Scene *s, Place p) { return p.side == OWN && p.i > 0 && (p.part < 0 || p.part == QUICK_PART); }
static bool quick(const Scene *s, Place from) {
    int n = amount(s, from), went = 0;
    if (n <= 0) return false;
    g.type = type_at(s, from);
    if (chest_ui(s)) {
        if (from.side == OWN) return move(s, from, (Place){ CHEST, ANY, -1 }, n) > 0;
        went = into_both(s, from, true, n);
        if (went < n) went += into_both(s, from, false, n - went);
        if (went < n) { const int k = move(s, from, (Place){ OWN, ANY, -1 }, n - went); went += k > 0 ? k : 0; }                       // wherever else the game finds room
        return went > 0;
    }
    if (is_basket(s, from)) return false;
    Place to = { OWN, 0, -1 };
    if (from.i > 0) for (to.part = 0; to.part < PARTS && !went; to.part++) went = move(s, from, to, 1);        // something to wear
    if (went) return true;
    went = into_both(s, from, !is_gold(s, from), n);
    if (from.i == 0 && went < n) went += into_both(s, from, false, n - went);                                 // taken off: gold first, then blue
    return went > 0;
}
// New pieces, out of the chest with every item (creative.c): gold slots first, then blue ones, each time first where some of it is. How many went; those are gone from the list.
static int receive(const Scene *s, void *pieces, Place *at) {
    void *first = item_at(pieces, 0);
    if (!g_ok || !first) return 0;
    const int type = INT(first, "itemType");
    int all = 0;
    for (int round = 0; round < 4 && count_of(pieces) > 0; round++) for (int8_t i = 1; i < SLOTS && count_of(pieces) > 0; i++) {
        const bool gold_ones = round < 2, basket = is_basket(s, (Place){ OWN, i, -1 });
        if (!gold_ones && !basket) continue;
        for (int8_t part = !basket ? -1 : gold_ones ? QUICK_PART : QUICK_PART + 1; part < (basket ? gold_ones ? QUICK_PART + 1 : PARTS : 0) && count_of(pieces) > 0; part++) {
            const Place p = { OWN, i, part };
            const int there = amount(s, p);
            if (round & 1 ? there > 0 : !there || type_at(s, p) != type || there >= FULL) continue;
            if (!allowed(s, p, pieces)) continue;
            AT(int, s->wui, WorldUI_dragToIndex) = p.i;
            AT(int, s->wui, WorldUI_dragToSubIndex) = p.part;
            SEND(s->wui, "acceptDragItems:assignSlot:", pieces, 0);
            const int went = amount(s, p) - there;
            if (went <= 0) continue;
            all += went;
            *at = p;
            void *rest = last_ones(pieces, count_of(pieces) - went);
            SEND(pieces, "setArray:", rest);
        }
    }
    return all;
}
int bag_take_new(const Scene *s, void *pieces) {
    Place at = { OWN, 0, -1 };
    const int went = receive(s, pieces, &at);
    if (went > 0) after(s, at);
    return went;
}
// Select, with a chest: all that is in the baskets goes into it. The slots themselves are what he works with and stay; only when
// there was nothing in the baskets, the stacks of which the chest already has some go from there as well (never tools). With the option "same
// items" only what the chest already has some of goes in.
static int store_all(const Scene *s) {
    int types[MOST], n = 0, went = 0, tried = 0;
    void *all = slots_of(s, CHEST);
    for (int8_t i = 0, c = (int8_t)count_of(all); i < c && n < MOST; i++) { int t = type_at(s, (Place){ CHEST, i, -1 }); if (t) types[n++] = t; }
    for (int8_t i = 1; i < SLOTS; i++) for (int8_t part = 0; part < PARTS && is_basket(s, (Place){ OWN, i, -1 }); part++) {
        Place p = { OWN, i, part };
        if (!amount(s, p)) continue;
        tried++;
        g.type = type_at(s, p);
        if (g_layout.store == STORE_SAME) { bool has = false; for (int k = 0; k < n && !has; k++) has = types[k] == g.type; if (!has) continue; }
        went += move(s, p, (Place){ CHEST, ANY, -1 }, FULL);
    }
    for (int8_t i = 1; i < SLOTS && !tried; i++) {
        Place p = { OWN, i, -1 };
        int t = is_basket(s, p) ? 0 : type_at(s, p);
        if (!t || (amount(s, p) == 1 && g_stacks && !g_stacks(t, 0, 0))) continue;
        for (int k = 0; k < n; k++) if (types[k] == t) { g.type = t; went += move(s, p, (Place){ CHEST, ANY, -1 }, FULL); break; }
    }
    say(went ? "" : g_layout.store == STORE_SAME ? "NOTHING THAT IS ALREADY IN THIS CHEST" : tried ? "THE CHEST IS FULL" : "NOTHING IN YOUR BASKETS TO STORE");
    return went;
}
static void drop(const Scene *s, Place p, int n) {
    int had = amount(s, p);
    SEND(s->head, "dropInventoryItemsAtIndex:subIndex:count:ignoreFreeblocks:", p.i, p.part, n, 1);
    show(s, p, items(s, p));
    LOGI("bag", "threw out %d of %d pieces", had - amount(s, p), had);
    game_sound(amount(s, p) < had ? "click.wav" : "littlePop.wav", amount(s, p) < had ? 1 : 0.4f);
}
// Select, without a chest: throws it out in front of him, as dragging it out of the inventory does.
static void throw_out(const Scene *s) {
    Place p = g.carrying ? g.from : g.at;
    int n = g.carrying ? g.n : amount(s, p);
    if (p.side != OWN || n <= 0 || is_hand(p)) { refuse(s, p); return; }
    let_go(s);
    drop(s, p, n);
}

// ---- by touch ------------------------------------------------------------------------------------------------------------
// A stack dropped by a finger on another one: they change places (0.10.4). The game itself only takes the finger's stack back, and between
// him and a chest it even throws it on the ground. A part of a stack does not swap: the rest is still where it came from.
static void (*g_own_drop)(void *, void *, int), (*g_chest_drop)(void *, void *);
static void swap_dropped(void *wui, Place from, Place to, int n) {
    Scene s = { .wui = wui, .head = AT(void *, wui, WorldUI_currentBlockhead), .world = controls_world() };
    if (!s.head || !s.world || amount(&s, from) != n) return;
    g.type = type_at(&s, from);
    if (!swap(&s, from, to)) { game_sound("littlePop.wav", 0.4f); return; }
    if (to.side == OWN && to.i > 0) { bag_hold(&s, to.i, to.part); g_deep = to.part > QUICK_PART; }                                  // as the game does with what is dropped into an empty slot
    game_sound("click.wav", 1);
    LOGI("bag", "swapped by touch: %d/%d/%d and %d/%d/%d", from.side, from.i, from.part, to.side, to.i, to.part);
}
// Dropped on a basket the game puts it with others of its kind, also when those do not stack (tools, baskets): then nothing goes in, and what came
// out of a chest lies on the ground. So such a thing is sent to the first free part. -1: the game may choose.
static int free_part(void *wui, Place to, void *pieces) {
    const Scene s = { .wui = wui, .head = AT(void *, wui, WorldUI_currentBlockhead) };
    void *first = item_at(pieces, 0);
    if (!s.head || !first || !g_stacks || to.part >= 0 || !is_basket(&s, to)) return -1;
    const int type = INT(first, "itemType");
    if (g_stacks(type, 0, 0)) return -1;
    for (int8_t k = 0; k < PARTS; k++) if (!amount(&s, (Place){ OWN, to.i, k })) return k;
    return -1;
}
static void own_drop(void *self, void *cmd, int cancelled) {               // -[WorldUI endInventoryDragWasCancelled:]
    void *c = AT(void *, self, WorldUI_chestUI);
    const Place from = { OWN, (int8_t)AT(int, self, WorldUI_dragFromIndex), (int8_t)AT(int, self, WorldUI_dragFromSubIndex) };
    Place to = { OWN, (int8_t)AT(int, self, WorldUI_dragToIndex), (int8_t)AT(int, self, WorldUI_dragToSubIndex) };
    const int n = count_of(AT(void *, self, WorldUI_dragItems));
    bool full = false;
    if (AT(char, self, WorldUI_dragActive) && !(cancelled & 255) && !AT(char, self, WorldUI_dragIsInsideInitialButton) && from.i >= 0 && n > 0) {
        const bool all = !count_of(AT(void *, self, WorldUI_fromDragSlot));
        if (to.i >= 0) {
            const int part = to.i != from.i ? free_part(self, to, AT(void *, self, WorldUI_dragItems)) : -1;
            if (part >= 0) AT(int, self, WorldUI_dragToSubIndex) = part;
            else full = all && !YES(self, "canDragCurrentItemsToButtonAtIndex:subIndex:", to.i, to.part);
        }
        else if (c && AT(char, c, GameUIView_displayed) && AT(void *, c, ChestUI_currentChest) && AT(int, c, ChestUI_dragToIndex) >= 0) {
            to = (Place){ CHEST, (int8_t)AT(int, c, ChestUI_dragToIndex), -1 };
            if (!YES(c, "canDragCurrentItemsToButtonAtIndex:", to.i)) {
                AT(int, self, WorldUI_dragToIndex) = from.i;               // as if the finger had gone back: nothing falls on the ground
                AT(int, self, WorldUI_dragToSubIndex) = from.part;
                AT(char, self, WorldUI_dragIsInsideInitialButton) = 1;
                AT(int, c, ChestUI_dragToIndex) = -1;
                AT(void *, c, ChestUI_dragToButton) = AT(void *, c, ChestUI_fromDragSlot) = NULL;
                full = all;
            }
        }
    }
    g_own_drop(self, cmd, cancelled);            // puts it back where it was
    if (full) swap_dropped(self, from, to, n);
}
static void chest_drop(void *self, void *cmd) {                            // -[ChestUI endInventoryDrag]
    void *wui = AT(void *, self, ChestUI_worldUI);
    const Place from = { CHEST, (int8_t)AT(int, self, ChestUI_dragFromIndex), -1 };
    Place to = { CHEST, (int8_t)AT(int, self, ChestUI_dragToIndex), -1 };
    const int n = count_of(AT(void *, self, ChestUI_dragItems));
    bool full = false;
    if (AT(char, self, ChestUI_dragActive) && wui && from.i >= 0 && n > 0 && !AT(char, self, ChestUI_dragIsInsideInitialButton)) {
        const bool all = !count_of(AT(void *, self, ChestUI_fromDragSlot));
        if (to.i >= 0) full = all && !YES(self, "canDragCurrentItemsToButtonAtIndex:", to.i);
        else if (AT(int, wui, WorldUI_dragToIndex) >= 0) {
            to = (Place){ OWN, (int8_t)AT(int, wui, WorldUI_dragToIndex), (int8_t)AT(int, wui, WorldUI_dragToSubIndex) };
            const int part = free_part(wui, to, AT(void *, self, ChestUI_dragItems));
            if (part >= 0) AT(int, wui, WorldUI_dragToSubIndex) = part;
            else if (!YES(wui, "canDragCurrentItemsToButtonAtIndex:subIndex:", to.i, to.part)) {
                AT(int, self, ChestUI_dragToIndex) = from.i;               // the same
                AT(char, self, ChestUI_dragIsInsideInitialButton) = 1;
                full = all;
            }
        }
    }
    g_chest_drop(self, cmd);
    if (full) swap_dropped(wui, from, to, n);
}
bool bag_hand_open(const Scene *s) { return g_ok && s->wui && AT(char, s->wui, WorldUI_alwaysDisplayAllSubItemsDueToHandTapped); }
bool bag_hand_box(const Scene *s, Box *b) { const Spot *t = s->wui ? spot_of(button_at(s, (Place){ OWN, 0, -1 })) : NULL; if (t) *b = (Box){ t->x, t->y, t->w, t->h }; return t != NULL; }
void bag_slots_close(const Scene *s) { if (s && s->wui) { SEND(s->wui, "setAlwaysDisplayAllSubItems:", 0); SEND(s->wui, "closeAllButtons"); } }     // the second forgets the tap on the hand as well
bool bag_touch_open(const Scene *s, bool *chest) {
    if (!g_ok || g.on) return false;
    *chest = chest_of(s) != NULL;
    if (!*chest && !AT(char, s->wui, WorldUI_alwaysDisplayAllSubItemsDueToHandTapped)) return false;
    look_around(s);
    return true;
}
int bag_store_all(const Scene *s) { int n = chest_of(s) ? store_all(s) : 0; LOGI("bag", "stored %d pieces, by touch", n); return n; }
static const Place *slot_under(float x, float y) {
    for (int i = g_n - 1; i >= 0; i--) if (g_all[i].p.side != HEADS && !is_hand(g_all[i].p) && x >= g_all[i].s.x && x < g_all[i].s.x + g_all[i].s.w && y >= g_all[i].s.y && y < g_all[i].s.y + g_all[i].s.h) return &g_all[i].p;
    return NULL;
}
bool bag_slot_under(float x, float y) { return slot_under(x, y) != NULL; }
void bag_throw_under(const Scene *s, float x, float y) {
    const Place *at = slot_under(x, y);
    if (!at) return;
    Place from = *at, by = { OWN, -1, -1 };
    if (amount(s, from) <= 0) { game_sound("littlePop.wav", 0.4f); return; }
    if (from.side == CHEST) {                    // the game can only throw out what he has: so by way of an empty slot of his
        for (int8_t i = 1; i < SLOTS && by.i < 0; i++) {
            if (!amount(s, (Place){ OWN, i, -1 })) by = (Place){ OWN, i, -1 };
            else if (is_basket(s, (Place){ OWN, i, -1 })) for (int8_t k = 0; k < PARTS && by.i < 0; k++) if (!amount(s, (Place){ OWN, i, k })) by = (Place){ OWN, i, k };
        }
        g.type = type_at(s, from);
        if (by.i < 0 || move(s, from, by, amount(s, from)) <= 0) { refuse(s, from); return; }
        from = by;
    }
    drop(s, from, amount(s, from));
}
void bag_touch_show(const Scene *s) {
    if (!g_ok || !s->wui || AT(char, s->wui, WorldUI_alwaysDisplayAllSubItemsDueToHandTapped)) return;
    AT(char, s->wui, WorldUI_alwaysDisplayAllSubItemsDueToHandTapped) = 1;
    void *row = AT(void *, s->wui, WorldUI_inventoryButtons);
    for (int i = 0, n = count_of(row); i < n; i++) SEND(item_at(row, i), "setAlwaysDisplaySubItems:", 1);
}
static bool around(int side, Box *b) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < g_n; i++) {
        if (g_all[i].p.side != side || is_hand(g_all[i].p)) continue;
        const Spot *t = &g_all[i].s;
        x0 = fminf(x0, t->x); y0 = fminf(y0, t->y); x1 = fmaxf(x1, t->x + t->w); y1 = fmaxf(y1, t->y + t->h);
    }
    *b = (Box){ x0, y0, x1 - x0, y1 - y0 };
    return x1 > x0;
}
void bag_glow_all(uint32_t argb) {
    Box b;
    for (int side = OWN; side <= CHEST; side++) if (around(side, &b)) overlay_glow(b.x + 2, b.y + 2, b.w - 4, b.h - 4, argb, 0.6f + 0.3f * pulse());
}
int bag_boxes(const Scene *s, Box *to, int most) {
    int n = 0, count;
    Box b;
    if (around(OWN, &b)) to[n++] = b;
    if (around(CHEST, &b)) to[n++] = (Box){ b.x - 6, b.y - 50, b.w + 12, b.h + 76 };                       // with its name above and the tip below
    const Spot *all = spots(&count);
    for (int i = 0; i < count && n < most - 1; i++) {
        const Spot *t = &all[i];
        if (!t->world || t->x > 640 || t->x + t->w < 320) { if (!strcmp(t->action, "blockheadButton:")) { const float name = t->object == button_at(s, (Place){ HEADS, (int8_t)AT(int, s->wui, WorldUI_selectedBlockheadIndex), -1 }) ? 130 : 0; to[n++] = (Box){ t->x < 480 ? t->x : t->x - name, t->y, t->w + name, t->h }; } else if (t->y < 70 && t->w < 80 && t->world && t->x < 200) to[n++] = (Box){ t->x, t->y, t->w, t->h }; }
    }
    return n;
}

// ---- opening and closing -------------------------------------------------------------------------------------------------
void bag_open(Scene *s) {
    if (!g_ok || !s->wui || !YES(s->wui, "uiShouldBeDisplayedForCurrentBlockhead")) return;
    void *c = chest_ui(s);
    g_scene = *s;
    if (!g.on) {
        int i = AT(int, s->wui, WorldUI_selectedInventoryIndex);
        g.last[OWN] = (Place){ OWN, (int8_t)(i < 0 || i >= SLOTS ? 0 : i), -1 };
        g.last[CHEST] = (Place){ CHEST, 0, -1 };
        g.last[HEADS] = (Place){ HEADS, (int8_t)AT(int, s->wui, WorldUI_selectedBlockheadIndex), -1 };
        g.at = g.last[c ? CHEST : OWN];
        g.steps = (Steps){ 0, 0, 0 };
        g.asked = false;
        LOGI("bag", "inventory open%s", c ? ", with a chest" : "");
    }
    g.on = true;
    if (!c) { g.asked = true; SEND(s->wui, "setAlwaysDisplayAllSubItems:", 1); game_sound("menuPop.wav", 1); }
}
void bag_close(Scene *s) {
    if (!g.on) return;
    let_go(s);
    g.on = false;
    LOGI("bag", "inventory closed");
    if (!s || !s->wui) return;
    hold_gold(s);
    if (chest_ui(s)) focus_hide(s);
    bag_slots_close(s);
}

void bag_forget(void) {                          // the two slots of our own know their world: the next one may be made in the very same place in memory
    for (int i = 0; i < 2; i++) if (g.card[i]) { SEND(g.card[i], "release"); g.card[i] = NULL; }
    g.card_ui = NULL;
    g.on = g.carrying = false;
}

static void name_of(const Scene *s, Place p, int n, char *to, size_t size) {                                       // "5 MANGOS"; "" for an empty slot
    enum { DODO_EGG = 91 };
    int t = type_at(s, p);
    char name[80] = "", breed[32] = "";
    to[0] = 0;
    if (n <= 0 || !t) return;
    text_of(g_name[n > 1](t), name, sizeof name);
    int kind = t == DODO_EGG ? INT(item_at(items(s, p), 0), "dataB") & 0xffff : 0;
    if (kind && g_dodo) text_of(g_dodo(kind), breed, sizeof breed);
    if (n > 1) snprintf(to, size, "%d %s%s%s", n, breed, breed[0] ? " " : "", name);
    else snprintf(to, size, "%s%s%s", breed, breed[0] ? " " : "", name);
}
static void name_it(const Scene *s) {            // the label
    if (!g.carrying && g.at.side == HEADS) { text_of(SEND(item_at(SEND(SEND(s->world, "dynamicWorld"), "blockheads"), g.at.i), "name"), g.name, sizeof g.name); return; }
    Place p = g.carrying ? g.from : g.at;
    int at = g.carrying ? snprintf(g.name, sizeof g.name, "CARRYING ") : 0;
    name_of(s, p, g.carrying ? g.n : amount(s, p), g.name + at, sizeof g.name - (size_t)at);
    if (!g.name[0] && p.side == OWN && p.i == 0) snprintf(g.name, sizeof g.name, "%s", is_hand(p) ? "EMPTY HAND" : "CLOTHES");
}
bool bag_next(const Scene *s, int step) {        // through the row beside the world; of a basket only its gold slot (quick.h), or all four
    Place list[SLOTS * PARTS], now = held(s);
    int n = 0, at = -1;
    if (!g_ok) return false;
    for (int8_t i = 1; i < SLOTS; i++) {
        const bool basket = is_basket(s, (Place){ OWN, i, -1 }), all = basket && g_layout.draw == DRAW_ALL;
        for (int8_t part = all ? 0 : basket ? QUICK_PART : -1, k = 0; k < (all ? PARTS : 1); k++, part++) {
            const Place p = { OWN, i, part };
            const bool there = amount(s, p) > 0;
            if (all ? same(p, now) : i == now.i) at = !there && step > 0 ? n - 1 : n;                   // an empty one, or something from deeper in that basket: on from here
            if (there) list[n++] = p;
        }
    }
    if (!n) return false;
    g_before = now;
    g_before_us = plat_us();
    if (now.i == 0) {                            // from the empty hand: first back to what he had
        if (g_had.i && amount(s, g_had) > 0) return bag_hold(s, g_had.i, g_had.part);
        at = step > 0 ? -1 : 0;
    }
    now = list[((at + step) % n + n) % n];
    return bag_hold(s, now.i, now.part);
}
int bag_to_shop(const Scene *s) {               // as a tap on a slot does while the window of his shop is open
    const Place p = held(s);
    void *shop = AT(void *, s->wui, WorldUI_tradingPostSellUI);
    if (!g_ok || !shop || amount(s, p) <= 0) return 0;
    const int went = INT(shop, "acceptDragItems:assignSlot:", new_list(items(s, p)), 1);
    if (went > 0) SEND(s->head, "removeInventoryItemsFromIndex:fromSubIndex:count:", p.i, p.part, went);
    LOGI("bag", "%d pieces of what he holds are in the shop now", went);
    return went > 0 ? went : 0;
}
void bag_undo_next(const Scene *s) { bag_hold(s, g_before.i, g_before.part); g_before_us = 0; }
void bag_empty_hand(const Scene *s) {
    Place now = held(s);
    if (plat_us() - g_before_us < 400000) now = g_before;                  // L and R together: the first of them had already taken the next stack
    bag_hold(s, 0, -1);
    if (now.i) g_had = now;
}

void bag_enter(const Scene *s, float y) {
    g_scene = *s;
    look_around(s);
    const Spot *best = NULL;
    for (int i = 0; i < g_n; i++) {              // of the slots themselves, not what is in the baskets
        if (g_all[i].p.side != OWN || g_all[i].p.part >= 0) continue;
        if (!best || fabsf(g_all[i].s.cy - y) < fabsf(best->cy - y)) { best = &g_all[i].s; put_picker(g_all[i].p); }
    }
    g.steps = (Steps){ -creative_way(), 0, 0.34f };                       // the push that brought him here is used up
    name_it(s);
}
void bag_leave(void) {
    if (!g.on) return;
    const Scene *s = g_scene.wui ? &g_scene : NULL;
    let_go(s);
    g.on = false;
    if (!s || chest_ui(s)) return;
    AT(char, s->wui, WorldUI_alwaysDisplayAllSubItemsDueToHandTapped) = 1;                                      // from here on they are open as after a tap on the hand, so another tap closes them
    SEND(s->wui, "setAlwaysDisplayAllSubItems:", 0);
}
bool bag_carrying(void) { return g.on && g.carrying; }
const char *bag_name(void) { return g.name; }
void bag_carried(char *to, size_t size) {
    const Scene *s = &g_scene;
    to[0] = 0;
    if (!bag_carrying() || !s->head) return;
    name_of(s, g.from, g.n, to, size);
    bool full = false;
    if (is_basket(s, g.from)) for (int8_t k = 0; k < PARTS; k++) full = full || amount(s, (Place){ OWN, g.from.i, k }) > 0;
    if (full) snprintf(to + strlen(to), size - strlen(to), " WITH ALL IN IT");
}
void bag_put_back(const Scene *s) { let_go(s); name_it(s); }
void bench_gone(void *pieces) __attribute__((weak));                      // see creative.c
void bag_give_away(const Scene *s) {
    if (!bag_carrying()) return;
    const Place from = g.from;
    const int had = amount(s, from), n = g.n < had ? g.n : had;
    let_go(s);
    if (n <= 0 || type_at(s, from) != g.type || is_hand(from)) return;
    if (bench_gone) bench_gone(last_ones(items(s, from), n));
    SEND(s->head, "removeInventoryItemsFromIndex:fromSubIndex:count:", from.i, from.part, n);
    show(s, from, items(s, from));
    LOGI("bag", "gave back %d of %d pieces", had - amount(s, from), had);
}

bool bag_tick(Scene *s) {
    if (!g_ok || !g.on) return false;
    g_scene = *s;
    bool chest = chest_ui(s) != NULL;
    if ((!chest && !g.asked) || !YES(s->wui, "uiShouldBeDisplayedForCurrentBlockhead")) { bag_close(s); return false; }                 // the chest is closed, or he is busy
    look_around(s);
    if (!seen(g.at)) {                           // that slot is no longer there
        Place p = { g.at.side, g.at.side == OWN ? g.at.i : 0, -1 };
        if (seen(p)) put_picker(p); else if (g_n) put_picker(g_all[0].p); else return true;
    }
    if (g.carrying && (amount(s, g.from) < g.n || type_at(s, g.from) != g.type)) let_go(s);                                             // used up or gone in the meantime
    if (g.carrying) show_rest(s);
    int dx, dy;
    const bool with_all = creative_open();       // the chest with every item is beside his slots
    if (pad_steps(&g.steps, s, &dx, &dy)) {
        if (step(dx, dy) || (dx && dy && (step(dx, 0) || step(0, dy)))) game_sound("littlePop.wav", 1);
        else if (with_all && dx == creative_way()) { const Spot *at = seen(g.at); creative_enter(at ? at->cy : 0, 0); game_sound("littlePop.wav", 1); return true; }
    }
    if (PRESSED(s, PAD_CROSS) && g.at.side == HEADS && !g.carrying) {
        void *b = button_at(s, g.at);
        bool same_one = g.at.i == AT(int, s->wui, WorldUI_selectedBlockheadIndex);
        if (same_one) bag_close(s);              // once more: his page, with sleep and all he needs
        if (b) SEND(s->wui, "blockheadButton:", b);
        game_sound("click.wav", 1);
        if (same_one) return true;
    } else if (PRESSED(s, PAD_CROSS)) {
        if (g.carrying) put(s, g.n); else if (!take(s, FULL + 1)) { if (g.at.side == OWN && g.at.i >= 0 && g.at.part < 0) { bag_hold(s, g.at.i, -1); game_sound("click.wav", 0.8f); } }       // an empty slot, or the hand: hold nothing
    } else if (PRESSED(s, PAD_SQUARE)) {
        if (with_all && !g.carrying) { const Spot *at = seen(g.at); creative_enter(at ? at->cy : 0, 0); game_sound("littlePop.wav", 1); return true; }
        if (g.carrying) put(s, 1); else take(s, (amount(s, g.at) + 1) / 2);
    } else if (PRESSED(s, PAD_TRIANGLE)) {
        if (g.carrying) { Place from = g.from; let_go(s); if (quick(s, from)) game_sound("click.wav", 1); else refuse(s, from); }
        else if (amount(s, g.at) > 0) { if (quick(s, g.at)) game_sound("click.wav", 1); else refuse(s, g.at); }
    } else if (PRESSED(s, PAD_CIRCLE)) {
        if (g.carrying) { let_go(s); game_sound("click.wav", 0.8f); } else { bag_close(s); return true; }
    } else if (with_all && (PRESSED(s, PAD_L) || PRESSED(s, PAD_R))) {
        if (g.carrying) game_sound("littlePop.wav", 0.4f); else { creative_enter(0, PRESSED(s, PAD_L) ? -1 : 1); game_sound("littlePop.wav", 1); return true; }
    } else if (PRESSED(s, PAD_L) || PRESSED(s, PAD_R)) {
        other_side(g.at.side != OWN ? OWN : chest ? CHEST : HEADS);
        game_sound("littlePop.wav", 1);
    } else if (PRESSED(s, PAD_SELECT)) {
        if (!chest) throw_out(s);
        else if (!g.carrying) { int n = store_all(s); if (n) game_sound("click.wav", 1); else game_sound("littlePop.wav", 0.4f); LOGI("bag", "stored %d pieces", n); }
    } else if (PRESSED(s, PAD_START)) { bag_close(s); SEND(s->world, "pauseButtonTapped"); return true; }
    name_it(s);
    if (g.said_for > 0 && (g.said_for -= s->dt) > 0) snprintf(g.name, sizeof g.name, "%s", g.said);
    return true;
}

// ---- drawing ---------------------------------------------------------------------------------------------------------------
static bool cards(const Scene *s) {              // slots like the chest's own
    if (g.card[0] && g.card[1] && g.card_ui == s->wui) return true;        // those from a world that is gone are left alone
    g.card_ui = s->wui;
    g.card_moved = true;
    for (int i = 0; i < 2; i++) {
        void *cache = AT(void *, s->wui, WorldUI_cache), *b = SEND(objc_class("InventoryButton"), "alloc");
        const uint32_t size = bits(40);
        g.card[i] = b ? SEND(b, "initWithFrame:cache:windowInfo:textFrame:alignment:title:topLevel:isChest:clothingSubSlotIndex:world:", 0, 0, size, size, cache, AT(void *, s->wui, WorldUI_windowInfo), 0, 0, 0, 0, 2, NULL, 0, 1, -1, s->world) : NULL;
    }
    return g.card[0] && g.card[1];
}
#define LIFT 20                                  // screen pixels up and to the left
// Called after the game's own screens, with its OpenGL settings for them: the carried stack, a little above the slot it is held over.
static void draw_card(const float m[16], float dt) {
    static int shown_n, shown_type;
    const Spot *at = g.on && g.carrying && (!creative_open() || creative_mine()) ? seen(g.at) : NULL;
    if (!at || fabsf(m[0]) < 1e-6f || fabsf(m[5]) < 1e-6f) return;
    if (!cards(&g_scene)) return;
    if (g.card_moved) {
        float x = ((at->x - LIFT) / 960 * 2 - 1 - m[12]) / m[0], y = ((1 - (at->y + at->h - LIFT) / 544 * 2) - m[13]) / m[5];
        for (int i = 0; i < 2; i++) SEND(g.card[i], "setFrame:alignment:windowInfo:", bits(roundf(x)), bits(roundf(y)), bits(40), bits(40), 2, AT(void *, g_scene.wui, WorldUI_windowInfo));
        shown_n = 0;
        g.card_moved = false;
    }
    if (shown_n != g.n || shown_type != g.type) { SEND(g.card[1], "updateItem:", last_ones(items(&g_scene, g.from), g.n)); shown_n = g.n; shown_type = g.type; }
    overlay_glow(at->x - LIFT + 3, at->y - LIFT + 5, at->w - 6, at->h - 6, 0xff000000u, 0.8f);
    for (int i = 0; i < 2; i++) spots_render_slot(g.card[i], m, dt, 0, 0);       // two, because a slot lets the picture behind it through. (One drawn twice hides its own block.)
}
void bag_draw(void) {
    if (!g.on) return;
    const Spot *at = seen(g.at), *from = g.carrying ? seen(g.from) : NULL;
    if (from && !same(g.from, g.at)) overlay_glow(from->x + 3, from->y + 3, from->w - 6, from->h - 6, 0xff50a8ffu, 0.55f);
    if (at && (!creative_open() || creative_mine())) overlay_glow(at->x + 2, at->y + 2, at->w - 4, at->h - 4, 0xffffe070u, 0.65f + 0.35f * pulse());
}
void bag_hints(void) {
    if (!g.on) return;
    const Scene *s = &g_scene;
    bool chest = chest_ui(s) != NULL;
    const bool with_all = creative_open();
    if (!with_all) hint_label(g.name);           // else the chest beside it shows that
    if (g.carrying) {
        hint(PAD_CROSS, same(g.at, g.from) && g.at.side == OWN && g.at.i > 0 ? "Hold this" : "Put down"); if (g.n > 1) hint(PAD_SQUARE, "Put one"); hint(PAD_CIRCLE, "Put back"); if (!chest && g.from.side == OWN) hint(PAD_SELECT, "Throw out");
        return;
    }
    int n = amount(s, g.at);
    if (g.at.side == HEADS) hint(PAD_CROSS, g.at.i == AT(int, s->wui, WorldUI_selectedBlockheadIndex) ? "Sleep and needs" : "Choose");
    else if (n > 0) {
        hint(PAD_CROSS, "Take");
        if (n > 1 && !with_all) hint(PAD_SQUARE, "Half");
        if (chest || !is_basket(s, g.at)) hint(PAD_TRIANGLE, chest ? (g.at.side == CHEST ? "To me" : "To chest") : g.at.i == 0 ? "Take off" : g_worn && g_worn(type_at(s, g.at)) ? "Put on" : is_gold(s, g.at) ? "To a blue slot" : "To a gold slot");
    } else if (g.at.side == OWN && g.at.part < 0) hint(PAD_CROSS, "Hold this");
    if (with_all) hint(PAD_SQUARE, "All items");
    hint(PAD_L, NULL);
    hint(PAD_R, with_all ? "Other kind" : chest ? "Other side" : g.at.side == HEADS ? "Items" : "Blockheads");
    if (chest) hint(PAD_SELECT, g_layout.store == STORE_SAME ? "Store same items" : "Store all"); else if (n > 0 && g.at.side == OWN) hint(PAD_SELECT, "Throw out");
    hint(PAD_CIRCLE, "Close");
}

bool bag_setup(uintptr_t app) {
    static const struct { uint32_t at, first; } know[2] = { { 0xcec8e4, 0xe24dd018u }, { 0xcef4b8, 0xe92d4800u } };                       // one, several
    int missing = 0;
    FIELDS(FIND_FIELD)
    for (int i = 0; i < 2; i++) {
        if (*(const uint32_t *)(app + know[i].at) != know[i].first) { missing++; LOGW("bag", "not the code expected at %#x", know[i].at); }
        *(void **)&g_name[i] = (void *)(app + know[i].at);
    }
    *(void **)&g_modified = so_symbol_any("_Z41itemTypeSubItemsCanBeModifiedWhileCarried8ItemType");
    *(void **)&g_worn = so_symbol_any("_Z17itemTypeCanBeWorn8ItemType");
    *(void **)&g_dodo = so_symbol_any("_Z22prefixNameForDodoBreed9DodoBreed");
    *(void **)&g_stacks = so_symbol_any("_Z19itemTypeIsStackable8ItemTypett");
    g_ok = !missing && g_modified;
    if (g_ok) g_spots_front = draw_card;
    else LOGW("bag", "the inventory works by touch only");
    if (g_ok && *(const uint32_t *)(app + 0xcf3998) >> 16 == 0xe92d && *(const uint32_t *)(app + 0x6e7580) >> 16 == 0xe92d) {
        *(void **)&g_own_drop = so_hook_arm_keep(app + 0xcf3998, (void *)own_drop);
        *(void **)&g_chest_drop = so_hook_arm_keep(app + 0x6e7580, (void *)chest_drop);
    } else LOGW("bag", "stacks do not change places by touch");
    return g_ok;
}
