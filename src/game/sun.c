// Sunlight. When a square is dug away, the game lets the light of the sun spread anew around it, square by square. The list of squares that still have to be
// looked at is an NSMutableArray of numbers with an NSIndexSet beside it: each square costs a dozen messages to objects, and the first number is taken out of
// the array by moving all others one place up. In a shaft straight down, or a large open pit, that took 60 to 85 ms for each square that was dug, and longer
// with every next one (a log of 0.11.5: twenty stops in half a minute). Here the same rules run in the same order on a ring of plain numbers. What light does
// apart from shining (caves that wake up, glowing blocks) is left to the game's own function, for that one square.
#include "sun.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "objc.h"
#include "stops.h"
#include <stdlib.h>
#include <string.h>

#define SPREAD 0xa19c0c                          // +[WorldHelper recursivelyUpdateSunLightWithList:openIndices:world:]
#define FIELDS(F) F(World, macroTiles) F(World, worldWidthMacro) F(World, dynamicWorld)
FIELDS(DECLARE_FIELD)
#define HIGH 1024

static void (*g_spread)(void *, void *, void *, void *, void *);
static uint8_t *(*g_tile)(int, int, void *, void *), *(*g_loaded)(int, int, void *);           // the second one reads it from the card when it is not there
static signed char (*g_air)(const void *), (*g_half)(const void *), (*g_glows)(const void *);
static void (*g_redraw)(int, int, void *, void *);
static SunUse g_use;
SunUse sun_use(void) { return g_use; }

enum { AIR = 1, HALF = 2 };                      // half: light goes through it, more or less
static uint8_t g_kind[256];                      // by the first byte of a square
static void learn(void) {
    uint8_t t[64];
    memset(t, 0, sizeof t);
    for (int i = 0; i < 256; i++) { t[0] = (uint8_t)i; g_kind[i] = (uint8_t)((g_air(t) ? AIR : 0) | (i == 3 || g_half(t) ? HALF : 0)); }
}

// ---- the squares that wait: a ring, and a table that says whether one is in it -----------------------------------------------------
#define RING 16384u
#define TABLE 32768u
static uint32_t g_ring[RING], g_from, g_end;
static uint32_t g_table[TABLE];                  // index + 1; 0: free
static uint32_t slot(uint32_t v) { return (v * 2654435761u) >> 17; }
static bool waits(uint32_t v) { for (uint32_t i = slot(v);; i = (i + 1) & (TABLE - 1)) { if (g_table[i] == v + 1) return true; if (!g_table[i]) return false; } }
static void put(uint32_t v) {
    uint32_t i = slot(v);
    while (g_table[i]) i = (i + 1) & (TABLE - 1);
    g_table[i] = v + 1;
    g_ring[g_end++ & (RING - 1)] = v;
}
static uint32_t take(void) {                     // the first one; what stands behind it in the table moves up, so that nothing gets out of reach
    const uint32_t v = g_ring[g_from++ & (RING - 1)];
    uint32_t i = slot(v);
    while (g_table[i] != v + 1) i = (i + 1) & (TABLE - 1);
    for (uint32_t k = (i + 1) & (TABLE - 1);; k = (k + 1) & (TABLE - 1)) {
        if (!g_table[k]) break;
        const uint32_t home = slot(g_table[k] - 1);
        if (((k - home) & (TABLE - 1)) >= ((k - i) & (TABLE - 1))) { g_table[i] = g_table[k]; i = k; }
    }
    g_table[i] = 0;
    return v;
}

// ---- pieces of 32 x 32 squares that have to be drawn anew: each is told once --------------------------------------------------------
#define PIECES 256
static struct { int16_t x, y; bool lit; } g_piece[PIECES];
static int g_pieces;
static void piece(int x, int y, bool lit, int across) {
    if (y < 0 || y > 31) return;
    x = x < 0 ? x + across : x >= across ? x - across : x;
    for (int i = g_pieces - 1; i >= 0; i--) if (g_piece[i].x == x && g_piece[i].y == y) { g_piece[i].lit |= lit; return; }
    if (g_pieces < PIECES) { g_piece[g_pieces].x = (int16_t)x; g_piece[g_pieces].y = (int16_t)y; g_piece[g_pieces++].lit = lit; }
}
static void touch(int x, int y, bool lit, int across) {                    // at the edge of a piece the one beside it shows it too
    const int px = x >> 5, py = y >> 5;
    piece(px, py, lit, across);
    if ((x & 31) == 0) piece(px - 1, py, false, across); else if ((x & 31) == 31) piece(px + 1, py, false, across);
    if ((y & 31) == 0) piece(px, py - 1, false, across); else if ((y & 31) == 31) piece(px, py + 1, false, across);
}
static void tell(void *world) {
    void *parts = AT(void *, world, World_macroTiles), *dynamic = AT(void *, world, World_dynamicWorld);
    for (int i = 0; i < g_pieces; i++) {
        g_redraw(g_piece[i].x * 32 + 16, g_piece[i].y * 32 + 16, parts, world);
        if (g_piece[i].lit) SEND(dynamic, "lightChangedAtMacroPos:sendReliably:", g_piece[i].x, g_piece[i].y, 1);
    }
    g_pieces = 0;
}

static bool more_than_light(const uint8_t *t) {  // something wakes up there, or shines itself
    return (t[11] >= 52 && t[11] <= 60 && !(t[11] & 1)) || t[3] == 94 || t[3] == 144 || t[3] == 145 || g_glows(t);
}
static bool shut(const uint8_t *t) { return t[12] == 69 || t[12] == 95; }   // these two keep out a sixteenth of the light

// One square: true when the game has to do this one itself.
static bool look(void *world, uint32_t v, int wide, int across) {
    const int x = (int)(v % (uint32_t)wide), y = (int)(v / (uint32_t)wide);
    uint8_t *t = g_tile(x, y, AT(void *, world, World_macroTiles), world);
    if (!t || !t[9]) return false;
    static const int8_t dx[6] = { 0, 0, 1, -1, 1, -1 }, dy[6] = { 1, -1, 0, 0, 1, 1 };
    #define INDEX(d) ((uint32_t)(y + dy[d]) * (uint32_t)wide + (uint32_t)(x + dx[d] < 0 ? x + dx[d] + wide : x + dx[d] >= wide ? x + dx[d] - wide : x + dx[d]))
    #define THERE(d) ((unsigned)(y + dy[d]) < HIGH)
    if (((g_kind[t[0]] & AIR) && t[1] == 2) || shut(t)) {                 // under the open sky
        t[7] = shut(t) ? 239 : 255;
        touch(x, y, false, across);
        for (int d = 0; d < 4; d++) {
            const uint8_t *n = g_loaded(x + dx[d], y + dy[d], world);
            if (n && n[7] != 255 && !shut(n) && THERE(d) && !waits(INDEX(d))) put(INDEX(d));
        }
        return false;
    }
    int gets[6], best = t[7];
    for (int d = 0; d < 6; d++) {
        const uint8_t *n = g_loaded(x + dx[d], y + dy[d], world);
        gets[d] = 0;
        if (!n) continue;
        const int kind = g_kind[n[0]], light = n[7];
        if ((kind & AIR) && (n[1] == 2 || n[1] == 3)) gets[d] = d ? 224 : 255;
        else {
            const int less = !d ? kind & HALF ? 16 : !(kind & AIR) ? 65 : light > 239 ? 2 : 8 : !kind ? 65 : light > 239 ? 4 : 16;
            gets[d] = light > less ? light - less : 0;
        }
        if (gets[d] > best) best = gets[d];
    }
    if (best <= t[7]) return false;
    if (more_than_light(t)) return true;         // nothing has been changed yet
    t[7] = (uint8_t)best;
    touch(x, y, true, across);
    for (int d = 0; d < 6; d++) if (best > gets[d] && THERE(d) && !waits(INDEX(d))) put(INDEX(d));
    return false;
}

static void *number(int i) { static void *c; if (!c) c = objc_class("NSNumber"); return SEND(c, "numberWithInt:", i); }
static bool g_in;
static void spread_now(void *self, void *cmd, void *list, void *open, void *world);
static void spread(void *self, void *cmd, void *list, void *open, void *world) { const uint64_t t = plat_us(); spread_now(self, cmd, list, open, world); took(STOP_SUN, t); }
static void spread_now(void *self, void *cmd, void *list, void *open, void *world) {
    const int across = AT(int, world, World_worldWidthMacro), wide = across * 32;
    if (g_in || wide <= 0 || g_end != g_from) { g_spread(self, cmd, list, open, world); return; }                                          // (inside itself: something woke up)
    g_in = true;
    const int first = INT(list, "count");
    g_use.runs++;
    bool ours = first < 2000;
    for (int i = 0; i < first && ours; i++) {
        const uint32_t v = (uint32_t)INT(SEND(list, "objectAtIndex:", i), "intValue");
        if (v >= (uint32_t)wide * HIGH) ours = false; else if (!waits(v)) put(v);
    }
    if (!ours) { while (g_from != g_end) take(); g_in = false; g_spread(self, cmd, list, open, world); return; }
    SEND(list, "removeAllObjects"); SEND(open, "removeAllIndexes");
    while (g_from != g_end) {
        const uint32_t v = take();
        g_use.squares++;
        const bool full = g_end - g_from > RING - 8 || g_pieces > PIECES - 8;
        if (!full && !look(world, v, wide, across)) continue;
        // The game's own function for this one: it gets the list as it would have been, with this square first.
        SEND(list, "addObject:", number((int)v)); SEND(open, "addIndex:", v);
        while (g_from != g_end) { const uint32_t n = take(); SEND(list, "addObject:", number((int)n)); SEND(open, "addIndex:", n); }
        tell(world);
        g_in = false;
        g_spread(self, cmd, list, open, world);
        return;                                  // it calls again until the list is empty
    }
    tell(world);
    g_in = false;
}

// ---- the bench, BH_SUN=1: the game's own way, then ours from the same start; the light of every square around must be the same --------------------------
static void spread_both(void *self, void *cmd, void *list, void *open, void *world) {
    enum { REACH = 80 };
    static uint8_t was[HIGH][2 * REACH + 1], theirs[HIGH][2 * REACH + 1];
    static unsigned times, bad, looked;
    const int wide = AT(int, world, World_worldWidthMacro) * 32, n = INT(list, "count");
    void *parts = AT(void *, world, World_macroTiles);
    if (g_in || n < 1 || n > 4096) { spread(self, cmd, list, open, world); return; }
    static uint32_t start[4096];
    for (int i = 0; i < n; i++) start[i] = (uint32_t)INT(SEND(list, "objectAtIndex:", i), "intValue");
    const int mx = (int)(start[0] % (uint32_t)wide);
    // what would wake up (it can only do that once) is something else for a moment
    static struct { uint8_t *t, a, b; } asleep[4096];
    int n_asleep = 0;
#define EACH(...) for (int y = 0; y < HIGH; y++) for (int i = 0; i <= 2 * REACH; i++) { uint8_t *t = g_tile(mx - REACH + i, y, parts, world); if (t) __VA_ARGS__; }
    EACH({
        was[y][i] = t[7];
        const bool top = t[11] >= 52 && t[11] <= 60 && !(t[11] & 1), low = t[3] == 94 || t[3] == 144 || t[3] == 145;
        if ((top || low) && n_asleep < 4096) { asleep[n_asleep].t = t; asleep[n_asleep].a = t[11]; asleep[n_asleep++].b = t[3]; if (top) t[11] = 0; if (low) t[3] = 0; }
    })
    while (INT(list, "count")) g_spread(self, cmd, list, open, world);
    EACH({ theirs[y][i] = t[7]; t[7] = was[y][i]; })
    for (int i = 0; i < n; i++) { SEND(list, "addObject:", number((int)start[i])); SEND(open, "addIndex:", start[i]); }
    const unsigned before = g_use.squares;
    while (INT(list, "count")) spread(self, cmd, list, open, world);
    looked += g_use.squares - before;
    int wrong = 0;
    EACH(wrong += t[7] != theirs[y][i])
    for (int i = 0; i < n_asleep; i++) { asleep[i].t[11] = asleep[i].a; asleep[i].t[3] = asleep[i].b; }
    if (wrong && bad++ < 20) LOGE("sun", "error: %d squares differ around %d,%d", wrong, mx, (int)(start[0] / (uint32_t)wide));
    if (++times % 50 == 0 || times == 1 || times == 10) LOGI("sun", "%u times compared, %u squares looked at, %u differ", times, looked, bad);
}

void sun_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    *(void **)&g_tile = so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    *(void **)&g_loaded = so_symbol_any("_Z25tileAtWorldPositionLoadediiP5World");
    *(void **)&g_air = so_symbol_any("_Z15tileIsAirOrSnowP4Tile");
    *(void **)&g_half = so_symbol_any("_Z31tileIsSemiTransparentSolidBlockP4Tile");
    *(void **)&g_glows = so_symbol_any("_Z21tileRequiresGlowBlockP4Tile");
    *(void **)&g_redraw = so_symbol_any("_Z35recalculateDrawBlockLightingForTileiiP9MacroTileP5World");
    if (missing || !g_tile || !g_loaded || !g_air || !g_half || !g_glows || !g_redraw || *(const uint32_t *)(app + SPREAD) != 0xe92d4df0u) { LOGW("sun", "something is not known: the game's own sunlight stays"); return; }
    if (plat_is_bench() && getenv("BH_NOSUN")) return;
    learn();
    *(void **)&g_spread = so_hook_arm_keep(app + SPREAD, plat_is_bench() && getenv("BH_SUN") ? (void *)spread_both : (void *)spread);
    LOGI("sun", "fast sunlight is on");
}
