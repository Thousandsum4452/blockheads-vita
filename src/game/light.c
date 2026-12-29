// The light of torches, lamps, portals and glowing blocks. Whenever a square near one changes, the game takes its light away and
// lets it spread again from the middle, square by square, with a list that allocates memory for each step and searches itself from
// the start before each addition. With six torches around, one broken block meant a stop of a quarter of a second and more.
// Here the same rules run on a small table: same order, same numbers (light_check() on the bench compares them with the game's own
// function). And when a change makes no difference to a light, which is so for every wall at the back, nothing is done at all.
// While a world opens, every light is taken away and put back for each piece of the ground that is loaded near it. Both of these ask the game's
// objects five questions a square, and mark the piece the square is in as changed: here each piece is marked once.
#include "light.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "objc.h"
#include "stops.h"
#include <stdlib.h>
#include <string.h>

#define SPREAD 0xa8f22c                          // -[ArtificialLight recursivelyUpdateLightWithList:]
#define CHANGED 0xa94898                         // -[ArtificialLight worldChanged:]
#define ADD 0xa92238                             // -[ArtificialLight addToTiles]
#define TAKE 0xa93198                            // -[ArtificialLight removeFromTiles]
#define FIELDS(F) F(ArtificialLight, contributionGrid) F(ArtificialLight, addedGrid) F(ArtificialLight, maxRed) F(ArtificialLight, maxGreen) F(ArtificialLight, maxBlue) F(ArtificialLight, maxHeat) F(DynamicObject, dynamicWorld) F(ArtificialLight, radius) F(ArtificialLight, diameter) F(ArtificialLight, contributionGridOrigin) \
    F(ArtificialLight, lightDirection) F(DynamicObject, pos) F(DynamicObject, world) F(World, macroTiles) F(World, worldWidthMacro)
FIELDS(DECLARE_FIELD)

typedef struct { int16_t light, r, g, b, heat; } Cell;                    // contributionGrid
typedef struct Node { struct Node *prev, *next; uint32_t square; } Node;  // std::list<unsigned>
typedef struct { Node *prev, *next; uint32_t size; } List;
#define SIDE 96
enum { UNKNOWN, NONE, OPEN, WATER, SHUT };       // what a square does to light; NONE: not loaded
static uint8_t g_kind[SIDE * SIDE], g_waits[SIDE * SIDE];
static uint16_t g_queue[SIDE * SIDE];
static int16_t g_now[SIDE * SIDE];
static void (*g_spread)(void *, void *, List *), (*g_changed)(void *, void *, Square **);
static void (*g_pop)(List *), (*g_where)(uint32_t, int *, int *, void *);
static const uint8_t *(*g_tile)(int, int, void *, void *);
static signed char (*g_open)(const void *), (*g_half)(const void *), (*g_water)(const void *), (*g_glows)(const void *);
static void (*g_add)(void *, void *), (*g_take)(void *, void *);
static void (*g_redraw)(int, int, void *, void *);                       // the pieces around this square are to be drawn anew
LightUse g_light_use;

typedef struct { void *self, *world; int radius, side, dir; Square origin, pos; } Light;
static Light light_of(void *self) {
    return (Light){ self, AT(void *, self, DynamicObject_world), AT(int, self, ArtificialLight_radius), AT(int, self, ArtificialLight_diameter), AT(int, self, ArtificialLight_lightDirection),
        AT(Square, self, ArtificialLight_contributionGridOrigin), AT(Square, self, DynamicObject_pos) };
}
static const uint8_t *tile(const Light *l, int x, int y) { return g_tile(l->origin.x + x, l->origin.y + y, AT(void *, l->world, World_macroTiles), l->world); }
static int kind(const Light *l, int x, int y) {
    uint8_t *k = &g_kind[y * l->side + x];
    if (*k == UNKNOWN) { const uint8_t *t = tile(l, x, y); *k = !t ? NONE : !g_open(t) && !g_half(t) ? SHUT : g_water(t) ? WATER : OPEN; }
    return *k;
}
static int at_least(int a, int b) { return a > b ? a : b; }

// g_queue[0 .. n) holds the first squares; g_now the light so far
static void spread_simply(const Light *l, int n) {
    const int side = l->side, r = l->radius, most = side * side;
    // what light loses on its way out of a square: straight or slanting, by the kind of square
    int straight[5] = { 0, 0, 10, at_least(r * 5 / 6, 5), at_least(r * 10 / 6, 10) }, slant[5] = { 0, 0, 14, at_least(r * 7 / 6, 7), at_least(r * 14 / 6, 14) };
    int beside = l->dir == 1 || l->dir == 2 ? at_least(r * 20 / 6, 20) : 0;                      // a lamp that shines up or down gives little to the sides
    static const int8_t dx[8] = { 0, 0, 1, -1, 1, 1, -1, -1 }, dy[8] = { 1, -1, 0, 0, 1, -1, 1, -1 };
    const uint32_t per = (1u << 22) / (uint32_t)side + 1;                   // i / side without a division, which this processor doesn't have (right for every i below side * side)
    int from = 0, waiting = n;
    while (waiting) {
        int i = g_queue[from], y = (int)((uint32_t)i * per >> 22), x = i - y * side, best = g_now[i], next[4] = { 0, 0, 0, 0 };
        if (++from == most) from = 0;
        waiting--;
        g_waits[i] = 0;
        if (kind(l, x, y) == NONE) continue;
        if (l->origin.x + x == l->pos.x && l->origin.y + y == l->pos.y) best = r * 10;
        else for (int d = 0; d < 8; d++) {
            int nx = x + dx[d], ny = y + dy[d];
            if ((unsigned)nx >= (unsigned)side || (unsigned)ny >= (unsigned)side) continue;
            int v = g_now[ny * side + nx];
            if (d < 4) next[d] = v;
            if (v <= 1) continue;
            int k = kind(l, nx, ny);
            if (k == NONE) continue;
            bool against = (dy[d] > 0 && l->dir == 2) || (dy[d] < 0 && l->dir == 1);
            if (d < 2) v = against ? 0 : v - straight[k];
            else if (d < 4) v -= beside ? beside : straight[k];
            else v = against ? 0 : v - (beside ? slant[SHUT] : slant[k]);
            if (d < 4) next[d] = v;
            if (v > best) best = v;
        }
        if (best <= g_now[i]) continue;
        g_now[i] = (int16_t)best;
        next[0] = 0;                             // (as the game has it: upwards is always looked at again)
        for (int d = 0; d < 4; d++) {
            int nx = x + dx[d], ny = y + dy[d], to = ny * side + nx;
            if (best <= next[d] || (unsigned)nx >= (unsigned)side || (unsigned)ny >= (unsigned)side || g_waits[to]) continue;
            g_waits[to] = 1;
            const int end = from + waiting++;
            g_queue[end >= most ? end - most : end] = (uint16_t)to;
        }
    }
}
// The same, square for square in the same order, but looking at the eight around a square costs a tenth. What each square would give to one
// beside it (g_side), above or below it (g_up) and across the corner (g_corner) is written down when its light changes. The tables have a
// row and a column of nothing around them, so that no place has to be checked.
#define WIDE (SIDE + 2)
static int16_t g_side[WIDE * WIDE], g_up[WIDE * WIDE], g_corner[WIDE * WIDE], g_lit[WIDE * WIDE];
static uint8_t g_busy[WIDE * WIDE];
static uint16_t g_ring[16384];                   // more than there are squares: each is in it once at most
static void spread(const Light *l, int n) {
    const int side = l->side, wide = side + 2, r = l->radius, all = wide * wide;
    const int straight[5] = { 0, 0, 10, at_least(r * 5 / 6, 5), at_least(r * 10 / 6, 10) }, slant[5] = { 0, 0, 14, at_least(r * 7 / 6, 7), at_least(r * 14 / 6, 14) };
    const int beside = l->dir == 1 || l->dir == 2 ? at_least(r * 20 / 6, 20) : 0, below = l->dir == 2 ? 0 : 1, above = l->dir == 1 ? 0 : 1;                                      // 0: nothing comes from there
    memset(g_side, 0, (size_t)all * 2); memset(g_up, 0, (size_t)all * 2); memset(g_corner, 0, (size_t)all * 2); memset(g_lit, 0, (size_t)all * 2);
    memset(g_busy, 0, (size_t)all);
    for (int k = 0; k < wide; k++) g_busy[k] = g_busy[all - 1 - k] = g_busy[k * wide] = g_busy[k * wide + wide - 1] = 1;                                                           // never to be looked at
    #define GIVES(at, v, k) (g_side[at] = (int16_t)((v) - (beside ? beside : straight[k])), g_up[at] = (int16_t)((v) - straight[k]), g_corner[at] = (int16_t)((v) - (beside ? slant[SHUT] : slant[k])))
    for (int y = 0, i = 0, at = wide + 1; y < side; y++, at += 2) for (int x = 0; x < side; x++, i++, at++) {
        const int v = g_now[i];
        if (!v) continue;
        g_lit[at] = (int16_t)v;
        if (v <= 1) continue;
        const int k = kind(l, x, y);
        if (k == NONE) { spread_simply(l, n); return; }
        GIVES(at, v, k);
    }
    const uint32_t per = (1u << 22) / (uint32_t)wide + 1;
    const int mx = l->pos.x - l->origin.x, my = l->pos.y - l->origin.y, middle = (unsigned)mx < (unsigned)side && (unsigned)my < (unsigned)side ? (my + 1) * wide + mx + 1 : -1;
    uint32_t from = 0, end = 0;
    for (int k = 0; k < n; k++) { const int i = g_queue[k], y = i / side, at = (y + 1) * wide + (i - y * side) + 1; g_ring[end++] = (uint16_t)at; g_busy[at] = 1; g_waits[i] = 0; }
    while (from != end) {
        const int at = g_ring[from++ & 16383];
        g_busy[at] = 0;
        const int was = g_lit[at], y = (int)((uint32_t)at * per >> 22), k = kind(l, at - y * wide - 1, y - 1);
        if (k == NONE) continue;
        int best = was;
        if (at == middle) best = r * 10;
        else {
            #define MORE(v) { const int v_ = (v); if (v_ > best) best = v_; }
            if (below) { const int16_t *c = g_corner + at + wide; MORE(g_up[at + wide]) MORE(c[1]) MORE(c[-1]) }
            if (above) { const int16_t *c = g_corner + at - wide; MORE(g_up[at - wide]) MORE(c[1]) MORE(c[-1]) }
            MORE(g_side[at + 1]) MORE(g_side[at - 1])
        }
        if (best <= was) continue;
        g_lit[at] = (int16_t)best;
        if (best > 1) GIVES(at, best, k);
        #define LOOK(to, gets) if (!g_busy[to] && best > (gets) && !(best == 1 && g_lit[to] == 1)) { g_busy[to] = 1; g_ring[end++ & 16383] = (uint16_t)(to); }
        if (!g_busy[at + wide]) { g_busy[at + wide] = 1; g_ring[end++ & 16383] = (uint16_t)(at + wide); }                                                                         // (as the game has it: upwards is always looked at again)
        const int down = above ? g_up[at - wide] : 0;
        if (at == middle) {                      // it did not look around itself, so it does not know what they give
            const int near[3] = { at - wide, at + 1, at - 1 };
            for (int d = 0; d < 3; d++) if (!g_busy[near[d]]) { g_busy[near[d]] = 1; g_ring[end++ & 16383] = (uint16_t)near[d]; }
        } else { LOOK(at - wide, down) LOOK(at + 1, g_side[at + 1]) LOOK(at - 1, g_side[at - 1]) }
    }
    for (int y = 0; y < side; y++) memcpy(g_now + y * side, g_lit + (y + 1) * wide + 1, (size_t)side * 2);
}
static void begin(const Light *l) { memset(g_kind, 0, (size_t)(l->side * l->side)); memset(g_waits, 0, (size_t)(l->side * l->side)); }

static void spread_list(void *self, void *cmd, List *list) {              // the game calls this until its list is empty: once is enough
    Light l = light_of(self);
    if (l.side <= 0 || l.side > SIDE) { g_spread(self, cmd, list); return; }
    Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid);
    int n = 0, width = AT(int, l.world, World_worldWidthMacro) * 32;
    begin(&l);
    for (int i = 0; i < l.side * l.side; i++) g_now[i] = cells[i].light;
    while (list->size) {
        int x = 0, y = 0;
        g_where(list->next->square, &x, &y, l.world);
        g_pop(list);
        if (x - l.pos.x > width / 2) x -= width; else if (x - l.pos.x < -width / 2) x += width;
        x -= l.origin.x; y -= l.origin.y;
        if ((unsigned)x >= (unsigned)l.side || (unsigned)y >= (unsigned)l.side || g_waits[y * l.side + x]) continue;
        g_waits[y * l.side + x] = 1;
        g_queue[n++] = (uint16_t)(y * l.side + x);
    }
    spread(&l, n);
    for (int i = 0; i < l.side * l.side; i++) cells[i].light = g_now[i];
    g_light_use.spread++;
}

// ---- putting a light on the squares, and taking it away ----------------------------------------------------------------
enum { ACROSS = SIDE / 32 + 3 };                 // so many pieces of 32x32 squares a light can touch, with those beside them
typedef struct { bool lit[ACROSS][ACROSS], drawn[ACROSS][ACROSS]; int x, y; } Touched;            // x, y: the first piece
static int down32(int v) { return v >> 5; }     // (also below 0)
static void touched_begin(Touched *t, const Light *l) { memset(t, 0, sizeof *t); t->x = down32(l->origin.x) - 1; t->y = down32(l->origin.y) - 1; }
static void touch(Touched *t, int x, int y) {    // a square; at the edge of its piece the one beside it shows it too
    const int px = down32(x), py = down32(y), i = px - t->x, j = py - t->y;
    t->lit[j][i] = t->drawn[j][i] = true;
    x -= px * 32; y -= py * 32;
    if (x == 0) t->drawn[j][i - 1] = true; else if (x == 31) t->drawn[j][i + 1] = true;
    if (y == 0) t->drawn[j - 1][i] = true; else if (y == 31) t->drawn[j + 1][i] = true;
}
static void touched_end(const Touched *t, const Light *l, void *self) {
    void *parts = AT(void *, l->world, World_macroTiles), *dynamic = AT(void *, self, DynamicObject_dynamicWorld);
    const int across = AT(int, l->world, World_worldWidthMacro);
    for (int j = 0; j < ACROSS; j++) for (int i = 0; i < ACROSS; i++) {
        const int x = ((t->x + i) % across + across) % across, y = t->y + j;
        if (y < 0 || y > 31) continue;
        if (t->drawn[j][i]) g_redraw(x * 32 + 16, y * 32 + 16, parts, l->world);                   // from its middle: only this one
        if (t->lit[j][i]) SEND(dynamic, "lightChangedAtMacroPos:sendReliably:", x, y, 1);
    }
}
static bool wakes(const uint8_t *t) { return (t[11] >= 52 && t[11] <= 60 && !(t[11] & 1)) || t[3] == 94 || t[3] == 144 || t[3] == 145; }                 // something appears there when light falls on it (52 to 60: gems that sleep; the odd ones are awake: until 0.12 they counted too, and with one of them near a lamp the game's own slow way was taken for ever)
#define GLOWS 512

static const void *g_gone;                       // the last world that was closed
void light_world_gone(const void *world) { g_gone = world; }
static bool gone(const void *world) {
    if (!world || world != g_gone) return false;
    static int said;
    if (said++ < 5) LOGW("light", "a light outlived its world");
    return true;
}
static void take_away(void *self, void *cmd) {
    const Light l = light_of(self);
    if (gone(l.world)) return;
    Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid);
    int8_t *added = AT(int8_t *, self, ArtificialLight_addedGrid);
    if (l.side <= 0 || l.side > SIDE || !cells || !added) { g_take(self, cmd); return; }
    Touched touched;
    touched_begin(&touched, &l);
    for (int y = 0, i = 0; y < l.side; y++) for (int x = 0; x < l.side; x++, i++) {
        if (added[i] != 1 || cells[i].light <= 0) continue;
        added[i] = 0;
        uint16_t *lit = (uint16_t *)(uintptr_t)tile(&l, x, y);
        if (!lit) continue;
        lit += 7;
        lit[0] = (uint16_t)(lit[0] - cells[i].r); lit[1] = (uint16_t)(lit[1] - cells[i].g); lit[2] = (uint16_t)(lit[2] - cells[i].b); lit[3] = (uint16_t)(lit[3] - cells[i].heat);
        if (lit[0] > 0xdfff || lit[1] > 0xdfff || lit[2] > 0xdfff) memset(lit, 0, 8);                                                     // below nothing
        touch(&touched, l.origin.x + x, l.origin.y + y);
    }
    touched_end(&touched, &l, self);
}
static void add(void *self, void *cmd) {
    const Light l = light_of(self);
    if (l.world == g_gone) g_gone = NULL;        // a new world, at the same place in memory
    Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid);
    int8_t *added = AT(int8_t *, self, ArtificialLight_addedGrid);
    const int mx = l.pos.x - l.origin.x, my = l.pos.y - l.origin.y, all = l.side * l.side;
    if (l.side <= 0 || l.side > SIDE || !cells || !added || (unsigned)mx >= (unsigned)l.side || (unsigned)my >= (unsigned)l.side) { g_add(self, cmd); return; }
    begin(&l);
    for (int i = 0; i < all; i++) g_now[i] = cells[i].light;
    g_queue[0] = (uint16_t)(my * l.side + mx);
    g_waits[g_queue[0]] = 1;
    spread(&l, 1);
    static const uint8_t *tiles[SIDE * SIDE];    // the squares that get light now
    const uint8_t *shining[GLOWS];
    uint16_t glow[GLOWS];                        // of these, the ones that shine themselves
    int nglow = 0;
    for (int y = 0, i = 0; y < l.side; y++) for (int x = 0; x < l.side; x++, i++) {
        tiles[i] = !added[i] && g_now[i] > 0 ? tile(&l, x, y) : NULL;
        if (!tiles[i]) continue;
        const bool glows = g_glows(tiles[i]);
        if (glows && nglow < GLOWS) glow[nglow++] = (uint16_t)i;
        else if (glows || wakes(tiles[i])) { g_light_use.slow++; g_add(self, cmd); return; }                    // rare: the game does all of it
    }
    const float full = (float)(l.radius * 10), red = (float)AT(int, self, ArtificialLight_maxRed), green = (float)AT(int, self, ArtificialLight_maxGreen),
        blue = (float)AT(int, self, ArtificialLight_maxBlue), heat = (float)AT(int, self, ArtificialLight_maxHeat);
    Touched touched;
    touched_begin(&touched, &l);
    for (int y = 0, i = 0; y < l.side; y++) for (int x = 0; x < l.side; x++, i++) {
        Cell *c = &cells[i];
        c->light = g_now[i];
        if (!tiles[i]) continue;
        const float part = (float)c->light / full;
        uint16_t *lit = (uint16_t *)(uintptr_t)tiles[i] + 7;
        c->r = (int16_t)(int)(red * part); c->g = (int16_t)(int)(green * part); c->b = (int16_t)(int)(blue * part); c->heat = (int16_t)(int)(heat * part);
        lit[0] = (uint16_t)(lit[0] + c->r); lit[1] = (uint16_t)(lit[1] + c->g); lit[2] = (uint16_t)(lit[2] + c->b); lit[3] = (uint16_t)(lit[3] + c->heat);
        added[i] = 1;
        touch(&touched, l.origin.x + x, l.origin.y + y);
    }
    touched_end(&touched, &l, self);
    g_light_use.spread++;
    // Their light is made when they are first seen; that comes back here, so last of all.
    for (int k = 0; k < nglow; k++) shining[k] = tiles[glow[k]];
    for (int k = 0; k < nglow; k++) SEND(AT(void *, self, DynamicObject_dynamicWorld), "loadGlowBlockIfNeededAtPos:tile:", l.origin.x + glow[k] % l.side, l.origin.y + glow[k] / l.side, (void *)(uintptr_t)shining[k]);
}

// Does the light stay as it is, and has the changed square nothing that the game must look at (things that wake up in light)?
static bool no_difference(void *self, const Square *s, const Square *end) {
    Light l = light_of(self);
    const Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid);
    const int8_t *added = AT(int8_t *, self, ArtificialLight_addedGrid);
    bool near = false;
    if (l.side <= 0 || l.side > SIDE || !cells || !added) return false;
    for (; s < end; s++) {
        int x = s->x - l.origin.x, y = s->y - l.origin.y, i = y * l.side + x;
        if ((unsigned)x >= (unsigned)l.side || (unsigned)y >= (unsigned)l.side || added[i] != 1 || cells[i].light <= 0) continue;
        const uint8_t *t = tile(&l, x, y);
        if (!t || g_glows(t) || wakes(t)) return false;
        const uint16_t *lit = (const uint16_t *)(const void *)(t + 14);
        if (lit[0] < cells[i].r || lit[1] < cells[i].g || lit[2] < cells[i].b || lit[3] < cells[i].heat) return false;
        near = true;
    }
    if (!near) return true;                      // too far away: the game does nothing either
    int mx = l.pos.x - l.origin.x, my = l.pos.y - l.origin.y, all = l.side * l.side;
    if ((unsigned)mx >= (unsigned)l.side || (unsigned)my >= (unsigned)l.side) return false;
    begin(&l);
    memset(g_now, 0, (size_t)all * sizeof *g_now);
    g_queue[0] = (uint16_t)(my * l.side + mx);
    g_waits[g_queue[0]] = 1;
    spread(&l, 1);
    for (int i = 0; i < all; i++) if (g_now[i] != cells[i].light || (g_now[i] > 0 && !added[i])) return false;
    return true;
}
static void world_changed(void *self, void *cmd, Square **list) {
    if (no_difference(self, list[0], list[1])) { g_light_use.same++; return; }
    const uint64_t t = plat_us();
    g_changed(self, cmd, list);
    took(STOP_LIGHT, t);
}

// ---- the bench: the game's own function first, then ours, for each light ------------------------------------------
static void put_list(List *list, uint32_t square) {
    Node *n = malloc(sizeof *n);
    n->square = square; n->prev = n->next = (Node *)(void *)list;
    list->prev = list->next = n; list->size = 1;
}
static void spread_both(void *self, void *cmd, List *list) {              // BH_LIGHT=1; also with other ground, and shining up and down
    static int16_t theirs[SIDE * SIDE];
    static uint8_t ground[SIDE * SIDE];
    static unsigned lights, bad;
    Light l = light_of(self);
    int all = l.side * l.side;
    Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid), *was = malloc((size_t)all * sizeof *was);
    memcpy(was, cells, (size_t)all * sizeof *was);
    uint32_t square = list->next->square;
    if (list->size != 1) LOGW("light", "a list of %u", (unsigned)list->size);
    g_pop(list);
    for (int turn = 4; turn >= 0; turn--) {      // the last one is the real one
        AT(int, self, ArtificialLight_lightDirection) = turn ? turn % 3 : l.dir;
        for (int i = 0; turn && i < all; i++) {
            uint8_t *t = (uint8_t *)(uintptr_t)tile(&l, i % l.side, i / l.side);
            if (!t) continue;
            ground[i] = t[0];
            int k = rand() % 12;
            if (k < 6) t[0] = (uint8_t)(k < 2 ? 2 : k < 4 ? 3 : k < 5 ? 1 : rand());
        }
        memcpy(cells, was, (size_t)all * sizeof *was);
        put_list(list, square);
        while (list->size) g_spread(self, cmd, list);
        for (int i = 0; i < all; i++) theirs[i] = cells[i].light;
        memcpy(cells, was, (size_t)all * sizeof *was);
        put_list(list, square);
        spread_list(self, cmd, list);
        int wrong = 0;
        for (int i = 0; i < all; i++) wrong += theirs[i] != cells[i].light;
        if (wrong && bad++ < 20) LOGE("light", "error: %d squares of %d differ, radius %d, direction %d, turn %d", wrong, all, l.radius, turn ? turn % 3 : l.dir, turn);
        for (int i = 0; turn && i < all; i++) { uint8_t *t = (uint8_t *)(uintptr_t)tile(&l, i % l.side, i / l.side); if (t) t[0] = ground[i]; }
    }
    AT(int, self, ArtificialLight_lightDirection) = l.dir;
    free(was);
    if (++lights % 100 == 0) LOGI("light", "%u lights compared, %u differ", lights * 5, bad);
}

// Adding and taking away: the game's own way, back to what was, then ours
static void both(void *self, void *cmd, bool adds) {
    static struct { uint16_t lit[4]; } before[SIDE * SIDE], theirs[SIDE * SIDE];
    static Cell cells_before[SIDE * SIDE], cells_theirs[SIDE * SIDE];
    static int8_t added_before[SIDE * SIDE], added_theirs[SIDE * SIDE];
    static unsigned times, bad;
    const Light l = light_of(self);
    const int all = l.side * l.side;
    Cell *cells = AT(Cell *, self, ArtificialLight_contributionGrid);
    int8_t *added = AT(int8_t *, self, ArtificialLight_addedGrid);
#define EACH_SQUARE(WHAT) for (int i = 0; i < all; i++) { uint8_t *t = (uint8_t *)(uintptr_t)tile(&l, i % l.side, i / l.side); if (t) WHAT; }
    memset(before, 0, sizeof before); memset(theirs, 0, sizeof theirs);
    if (adds) EACH_SQUARE(if (g_glows(t)) { add(self, cmd); return; })      // it would make other lights while we compare
    EACH_SQUARE(memcpy(&before[i], t + 14, 8))
    memcpy(cells_before, cells, (size_t)all * sizeof *cells); memcpy(added_before, added, (size_t)all);
    (adds ? g_add : g_take)(self, cmd);
    EACH_SQUARE(memcpy(&theirs[i], t + 14, 8))
    memcpy(cells_theirs, cells, (size_t)all * sizeof *cells); memcpy(added_theirs, added, (size_t)all);
    EACH_SQUARE(memcpy(t + 14, &before[i], 8))
    memcpy(cells, cells_before, (size_t)all * sizeof *cells); memcpy(added, added_before, (size_t)all);
    (adds ? add : take_away)(self, cmd);
    int wrong = memcmp(cells, cells_theirs, (size_t)all * sizeof *cells) != 0, off = memcmp(added, added_theirs, (size_t)all) != 0, lit = 0;
    EACH_SQUARE(lit += memcmp(t + 14, &theirs[i], 8) != 0)
    if ((wrong || off || lit) && bad++ < 20) LOGE("light", "error: %s: light %s, marks %s, %d squares differ, radius %d at %d,%d", adds ? "adding" : "taking away", wrong ? "differs" : "same", off ? "differ" : "same", lit, l.radius, l.pos.x, l.pos.y);
    if (++times % 500 == 0) LOGI("light", "%u times added or taken away, %u differ", times, bad);
}
static void add_both(void *self, void *cmd) { both(self, cmd, true); }
static void take_both(void *self, void *cmd) { both(self, cmd, false); }

void light_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    *(void **)&g_pop = so_symbol_any("_ZNSt3__14listIjNS_9allocatorIjEEE9pop_frontEv");
    *(void **)&g_where = so_symbol_any("_Z24getWorldPosForWorldIndexjPiS_P5World");
    if (!g_where) *(void **)&g_where = so_symbol_any("_Z24getWorldPosForWorldIndexiPiS_P5World");
    *(void **)&g_tile = so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    *(void **)&g_open = so_symbol_any("_Z20tileIsAirWaterOrSnowP4Tile");
    *(void **)&g_half = so_symbol_any("_Z31tileIsSemiTransparentSolidBlockP4Tile");
    *(void **)&g_water = so_symbol_any("_Z11tileIsWaterP4Tile");
    *(void **)&g_glows = so_symbol_any("_Z21tileRequiresGlowBlockP4Tile");
    *(void **)&g_redraw = so_symbol_any("_Z35recalculateDrawBlockLightingForTileiiP9MacroTileP5World");
    if (missing || !g_redraw || !g_pop || !g_where || !g_tile || !g_open || !g_half || !g_water || !g_glows) { LOGW("light", "something is not known: the game's own light stays"); return; }
    if (*(const uint32_t *)(app + SPREAD) >> 16 != 0xe92d || *(const uint32_t *)(app + CHANGED) >> 16 != 0xe92d || *(const uint32_t *)(app + ADD) != 0xe92d4830u || *(const uint32_t *)(app + TAKE) != 0xe92d4c70u) { LOGW("light", "not the code expected"); return; }
    bool check = getenv("BH_LIGHT") != NULL;
    *(void **)&g_spread = so_hook_arm_keep(app + SPREAD, check ? (void *)spread_both : (void *)spread_list);
    *(void **)&g_changed = so_hook_arm_keep(app + CHANGED, (void *)world_changed);
    *(void **)&g_add = so_hook_arm_keep(app + ADD, check ? (void *)add_both : (void *)add);
    *(void **)&g_take = so_hook_arm_keep(app + TAKE, check ? (void *)take_both : (void *)take_away);
    LOGI("light", "fast light is on");
}
