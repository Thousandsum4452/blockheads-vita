// See ahead.h. The world is kept in parts of 32 x 32 squares. The game loads one in the picture that first shows it: the squares, all things in them, and
// then it builds its geometry, 60 to 200 thousandths of a second for one full part, more when two or three come at once. Here the first two steps, one at
// a time, are done as soon as the view moves towards such a part, with the same two calls the game uses. What this does not
// get to in time the game still loads itself, so nothing can be missing. The game gives up a part that nobody needs after one second, by a
// time it keeps in it; that time is renewed for as long as the view moves towards it or has left it less than a few seconds ago.
#include "ahead.h"
#include "autosave.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define FIELDS(F) F(EvolutionViewController, gameView) F(GameView, world) F(World, roundedTranslation) F(World, pinchScale) F(World, windowInfo) F(World, macroTiles) F(World, worldWidthMacro) \
    F(World, client) F(World, isSimulating) F(World, needsToDoPortalScreenshot)
FIELDS(DECLARE_FIELD)
#define SECONDS 1.6f                             // so far ahead, if the view goes on as it does now
#define FAR 14.0f                                // squares
#define KEEP_MS 4000                             // a part stays that long after the view turned away
#define MOST 16
#define APART_MS 50
typedef struct { signed char state, unknown, things, pad; char *squares, *drawn; void *list; float when; } Part;                             // the game's MacroTile
#define NEEDED 16                                // in what squares points to: when somebody last needed it (a double, seconds)
typedef struct { int x, y; uint32_t wanted, tried; } Kept;
static Kept g_kept[MOST];
static int g_nkept;
static unsigned g_loaded, g_used;

typedef struct { int x0, x1, y0, y1; } Range;     // of parts; x1 and y1 are not in it
static Range range(float x, float y, float hw, float hh) {                  // as -[World preRenderUpdate:...] works it out
    return (Range){ (int)floorf((x - hw) / 32), (int)floorf((x + hw) / 32 + 1), (int)floorf((y - hh) / 32), (int)floorf((y + hh) / 32 + 1) };
}
static float between(double v, float a, float b) { return v < a ? a : v > b ? b : (float)v; }
static Range wider(Range r) { return (Range){ r.x0 - 1, r.x1 + 1, r.y0 - 1, r.y1 + 1 }; }
static bool in(const Range *r, int x, int y, int wide) { return y >= r->y0 && y < r->y1 && ((x >= r->x0 && x < r->x1) || (x - wide >= r->x0 && x - wide < r->x1) || (x + wide >= r->x0 && x + wide < r->x1)); }
static double seconds(void) {                    // the game's clock: seconds since 2001
    static double (*now)(void) __attribute__((pcs("aapcs")));
    if (!now) *(void **)&now = so_symbol_any("CFAbsoluteTimeGetCurrent");
    return now ? now() : 0;
}
static bool load(void *world, Part *p, int x, int y) {                      // one step; false: nothing to do or nothing there
    static void *(*push)(void), (*pop)(void *);
    if (!push) { *(void **)&push = so_symbol_any("objc_autoreleasePoolPush"); *(void **)&pop = so_symbol_any("objc_autoreleasePoolPop"); }
    if (!push || !pop) return false;
    void *pool = push();
    const bool squares = !p->squares;
    if (squares) SEND(world, "loadPhysicalBlockForMacroTile:atX:y:loadSurroundingBlocks:createIfNotCreated:", p, x, y, 0, 0);
    else SEND(world, "loadDynamicObjectsIfNotAlreadyLoadedForMacroTile:includeSurfaceBlocks:", p, 1);
    pop(pool);
    return p->squares != NULL;
}
bool ahead_load(void *world, void *part, int x, int y) { return load(world, part, x, y); }
void ahead_tick(void *controller) {
    static int missing = -1;
    static void *seen;
    static float was[8][2];
    static uint32_t when[8];
    static unsigned at;
    if (missing < 0) {
        missing = 0;
        FIELDS(FIND_FIELD)
        if (missing) LOGW("ahead", "parts of the world are loaded when they are seen");
        if (plat_is_bench() && getenv("BH_NOLOOK")) missing = 1;
    }
    void *view = controller && !missing ? AT(void *, controller, EvolutionViewController_gameView) : NULL, *world = view ? AT(void *, view, GameView_world) : NULL;
    if (!world || world != seen || !autosave_playing()) { g_nkept = 0; at = 0; seen = world; return; }
    const double pinch = AT(double, world, World_pinchScale);
    const float *size = AT(const float *, world, World_windowInfo);
    char *parts = AT(char *, world, World_macroTiles);
    const int wide = AT(int, world, World_worldWidthMacro);
    if (AT(void *, world, World_client) || AT(char, world, World_isSimulating) || AT(char, world, World_needsToDoPortalScreenshot) || pinch > 3.0 || !size || !parts || wide < 1) { g_nkept = 0; at = 0; return; }   // pinch: the map
    // How fast does the view move? Over the last eight ticks.
    const float *t = &AT(float, world, World_roundedTranslation);
    const uint32_t now = (uint32_t)plat_ms();
    const unsigned slot = at % 8, first = at < 8 ? 0 : slot;
    float vx = 0, vy = 0;
    if (at && now != when[first]) { const float s = 1000.0f / (float)(now - when[first]); vx = (t[0] - was[first][0]) * s; vy = (t[1] - was[first][1]) * s; }
    if (fabsf(vx) > 60 || fabsf(vy) > 60) { at = 0; vx = vy = 0; }           // a jump, or once around the world
    was[at % 8][0] = t[0]; was[at % 8][1] = t[1]; when[at % 8] = now; at++;
    float wx = between(vx * SECONDS, -FAR, FAR), wy = between(vy * SECONDS, -FAR, FAR);
    if (fabsf(wx) < 1) wx = 0;
    if (fabsf(wy) < 1) wy = 0;
    const float zoom = between(pinch, 0.5f, 3.0f), hw = (size[0] + 320) * 0.025f * 0.5f * zoom, hh = (size[1] + 320) * 0.025f * 0.5f * zoom;
    const Range seen_now = wider(range(t[0], t[1], hw, hh)), soon = wider(range(t[0] + wx, t[1] + wy, hw, hh));          // building a part also needs all parts around it
    for (int y = soon.y0; (wx != 0 || wy != 0) && y < soon.y1; y++) for (int x = soon.x0; x < soon.x1; x++) {
        const int px = (x % wide + wide) % wide;
        if (y < 0 || y >= 32 || in(&seen_now, x, y, wide)) continue;
        int k = 0;
        while (k < g_nkept && (g_kept[k].x != px || g_kept[k].y != y)) k++;
        if (k == g_nkept) { if (g_nkept == MOST) continue; g_kept[g_nkept++] = (Kept){ px, y, now, 0 }; }
        g_kept[k].wanted = now;
    }
    static uint32_t stepped;
    bool busy = autosave_busy() || now - stepped < APART_MS;
    const double clock = g_nkept ? seconds() : 0;
    for (int k = 0; k < g_nkept; k++) {
        Kept *q = &g_kept[k];
        Part *p = (Part *)(void *)(parts + (q->y * wide + q->x) * 20);
        const bool shown = p->drawn != NULL;
        if (now - q->wanted > KEEP_MS || (shown && in(&seen_now, q->x, q->y, wide))) { g_used += shown; g_kept[k--] = g_kept[--g_nkept]; continue; }        // the game looks after it itself now
        if (p->squares) *(double *)(void *)(p->squares + NEEDED) = clock;
        if (busy || shown || p->state || (p->squares && p->things) || (q->tried && now - q->tried < 5000)) continue;
        busy = true;                             // one step, and none in the next picture: the game tells all things about new neighbours then
        stepped = now;
        if (!load(world, p, q->x, q->y)) q->tried = now | 1; else g_loaded++;
        if (p->squares) *(double *)(void *)(p->squares + NEEDED) = clock;
        static int say = -1;
        if (say < 0) say = plat_is_bench() && getenv("BH_LOOK") != NULL;
        if (say) printf("look: part %d,%d: squares %d, things %d, %u ms; the view moves %.1f,%.1f; %u steps, %u parts came into view\n", q->x, q->y, p->squares != NULL, p->things, (unsigned)((uint32_t)plat_ms() - now), (double)vx, (double)vy, g_loaded, g_used);
    }
}
