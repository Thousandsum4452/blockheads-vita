// A world keeps everything that stands or lies in it in 65 lists, one for each kind, and goes over all of them with every picture:
// once to let time pass ("update") and once to draw. In a big base that is 1400 things, twice, and nearly all of them answer at
// once: a chest draws nothing here (it is part of the ground's geometry), a column only does something if it is made of ice, a loose
// item that lies still only waits for somebody to come near. Asking them was a third of the work of a picture.
//
// The game walks through a list with "the next one, please" (std::map's iterator, __tree_next). That function is replaced here.
// When one of the loops for all things asks, we go on past those that have nothing to do, after making sure they really have not:
// the conditions are those at the start of the game's own functions, read from its code. Everything else goes the way it always did,
// and so does the first thing of every list. BH_THINGS=1 on the bench lets the game do each skipped one too, and compares.
#include "things.h"
#include "items.h"
#include "objc.h"
#include "../core/log.h"
#include "../gfx/still.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct Node { struct Node *left, *right, *parent; int black; uint32_t key[2]; char *thing; } Node;                       // of a std::map<number, DynamicObject *>
typedef struct { uint64_t w[8]; } Matrix;           // 16 floats; begins at an even place among the arguments
#define KINDS 65
#define ITEMS 14                                  // the list of loose items
// The fields, at the places they have in this version of the game (things_setup() makes sure): reading them must cost next to nothing.
#define FIELDS(F) F(DynamicWorld, world, 4) F(DynamicWorld, server, 16) F(DynamicWorld, client, 20) F(DynamicWorld, dynamicObjects, 60) F(DynamicWorld, sendUnreliableCounter, 9476) F(World, worldWidthMacro, 12) F(World, worldTime, 648) \
    F(DynamicObject, pos, 16) F(DynamicObject, floatPos, 24) F(DynamicObject, needsRemoved, 48) F(DynamicObject, updateNeedsToBeSent, 49) F(DynamicObject, creationDataNeedsToBeSent, 50) F(DynamicObject, unreliableUpdateNeedsToBeSent, 51) F(DynamicObject, isNet, 52) \
    F(Column, itemType, 56) F(Stairs, itemType, 56) F(InteractionObject, currentBlockhead, 56) F(InteractionObject, isInUse, 68) \
    F(Workbench, currentFuelBlockhead, 108) F(Workbench, isInUseFuel, 112) F(Workbench, type, 120) F(Workbench, animationLoopTimer, 244) F(Workbench, particleCreateTimerSteamEngine, 280) F(Workbench, sound, 288) F(Workbench, savedDrawBuffer, 296) \
    F(Torch, animates, 76) F(Torch, savedDrawBuffer, 84) F(Door, open, 53) F(Door, openCloseTransition, 60) \
    F(FreeBlock, itemType, 56) F(FreeBlock, hovers, 64) F(FreeBlock, bounceTimer, 68) F(FreeBlock, rotation, 76) F(FreeBlock, creationTime, 80) F(FreeBlock, xVelocity, 116) F(FreeBlock, xVelocityWater, 120) F(FreeBlock, yVelocity, 124) F(FreeBlock, priorityBlockhead, 136)
#define PLACE(c, f, at) c##_##f = at,
enum { FIELDS(PLACE) };
#undef AT
#define AT(type, o, field) (*(type *)((char *)(o) + (field)))

static uintptr_t g_app;
static char *g_dyn;                              // the world's DynamicWorld, while one of its loops runs; NULL: do not skip anything
static uint32_t g_dt, g_adt, g_sim;
static bool g_draw_dt;                           // g_dt is that of the drawing
static int g_verify;                             // the bench
static struct { int x0, x1, y0, y1; } g_view;    // the squares on the screen

// ---- what is it? ---------------------------------------------------------------------------------------------
enum { ASK, NOTHING, COLUMN, STAIRS, CHEST, USED, WORKBENCH, ITEM, TORCH, DOOR };
typedef struct { void *class; uint8_t update, draw; } Kind;
static void *(*g_method)(void *, void *);        // class_getMethodImplementation
static const struct { uint32_t at; uint8_t kind; } g_updates[] = {
    { 0x83ac20, NOTHING }, { 0x835b60, COLUMN }, { 0x6cdccc, STAIRS }, { 0xcbc4f0, CHEST }, { 0xd41aa0, USED }, { 0x5fca18, USED }, { 0x5ebe98, USED }, { 0xaeea18, WORKBENCH }, { 0x62bfe8, ITEM } };
static const struct { uint32_t at; uint8_t kind; } g_draws[] = {           // the first nine only have their arguments taken in
    { 0x83ac50, NOTHING }, { 0xc99568, NOTHING }, { 0xaaea74, NOTHING }, { 0x9510f8, NOTHING }, { 0x77b478, NOTHING }, { 0x701a1c, NOTHING }, { 0xaa0408, NOTHING }, { 0xcbb1d0, NOTHING }, { 0xa3ca44, NOTHING },
    { 0x835fa0, COLUMN }, { 0x6cd864, STAIRS }, { 0x4b71d8, TORCH }, { 0x76a5d0, DOOR }, { 0xaf11f0, WORKBENCH } };
#define DRAW "draw:projectionMatrix:modelViewMatrix:cameraMinXWorld:cameraMaxXWorld:cameraMinYWorld:cameraMaxYWorld:"
#define UPDATE "update:accurateDT:isSimulation:"
static const Kind *kind_of(const void *thing) {
    static Kind known[256];
    void *class = *(void *const *)thing;
    Kind *k = &known[((uintptr_t)class >> 4 ^ (uintptr_t)class >> 12) & 255];
    if (k->class == class) return k;
    uint32_t u = (uint32_t)((uintptr_t)g_method(class, SEL(UPDATE)) - g_app), d = (uint32_t)((uintptr_t)g_method(class, SEL(DRAW)) - g_app);
    *k = (Kind){ class, ASK, ASK };
    for (size_t i = 0; i < sizeof g_updates / sizeof *g_updates; i++) if (g_updates[i].at == u) k->update = g_updates[i].kind;
    for (size_t i = 0; i < sizeof g_draws / sizeof *g_draws; i++) if (g_draws[i].at == d) k->draw = g_draws[i].kind;
    return k;
}
#define ON(o, field) (AT(signed char, o, field) != 0)

// ---- a loose item that lies still --------------------------------------------------------------------------------
static int (*g_solid)(const void *), (*g_water)(const void *), (*g_air_snow)(const void *), (*g_is_object)(int), (*g_owned)(int);
static const uint8_t *(*g_square)(int, int, void *);                      // tileAtWorldPositionLoaded
static struct { int n; char *who[8]; float reach[8]; } g_near;            // everybody who could pick something up; n < 0: not asked yet
static bool lasts(int type) {                    // stays for 30 days instead of one
    static int8_t known[2048];
    if ((unsigned)type >= 2048) return false;
    if (!known[type]) known[type] = (type >= 140 && type <= 143) || type == 204 || type == 205 || type == 206 || type == 208 || g_is_object(type) || g_owned(type) ? 1 : -1;
    return known[type] > 0;
}
static float around(float d, void *world) {      // the shorter way round the world
    int w = AT(int, world, World_worldWidthMacro) * 32;
    return d >= (float)(w / 2) ? d - (float)w : d < (float)(-w / 2) ? d + (float)w : d;
}
static bool lies_still(char *o) {
    if (ON(o, FreeBlock_hovers) || ON(o, DynamicObject_isNet) || AT(void *, o, FreeBlock_priorityBlockhead)) return false;
    if (AT(uint32_t, o, FreeBlock_xVelocity) << 1 || AT(uint32_t, o, FreeBlock_yVelocity) << 1) return false;                    // not zero
    char *world = AT(char *, g_dyn, DynamicWorld_world);
    if (AT(double, world, World_worldTime) - AT(double, o, FreeBlock_creationTime) > (lasts(AT(int, o, FreeBlock_itemType)) ? 27000 : 900)) return false;
    Square p = AT(Square, o, DynamicObject_pos);
    const float x = AT(float, o, DynamicObject_floatPos), y = (&AT(float, o, DynamicObject_floatPos))[1];
    if (!(y <= (float)p.y + 0.25f)) return false;                        // still falling
    const uint8_t *here = g_square(p.x, p.y, world), *under = g_square(p.x, p.y - 1, world);
    if (!here || !under || g_solid(here) || g_water(here) || g_air_snow(under) || under[0] == 31) return false;                   // 31: lava
    if (g_near.n < 0) {
        void *all = SEND(g_dyn, "localAndDisconnectedClientBlockheads");
        int n = count_of(all);
        if (n > 8) return false;
        for (int i = 0; i < n; i++) { g_near.who[i] = item_at(all, i); g_near.reach[i] = float_of(g_near.who[i], SEL("freeBlockPickupRadius")); }
        g_near.n = n;
    }
    for (int i = 0; i < g_near.n; i++) {
        const float *at = &AT(float, g_near.who[i], DynamicObject_floatPos), r = g_near.reach[i], d = around(x - at[0], world);
        if (d < r && d > -r && y > at[1] - r && y < at[1] + 1.5f + r) return false;
    }
    if (AT(uint32_t, o, FreeBlock_xVelocityWater) << 1) AT(float, o, FreeBlock_xVelocityWater) = 0;
    return true;
}

// ---- has it nothing to do? true: what the game would have done is done -----------------------------------------------
static inline bool idle(char *o, const Kind *k) {
    if (ON(o, DynamicObject_needsRemoved)) return false;
    switch (k->update) {
    case NOTHING: return true;
    case COLUMN: return AT(int, o, Column_itemType) != 244;               // ice, which melts
    case STAIRS: return AT(int, o, Stairs_itemType) != 253;
    case CHEST: return !AT(void *, o, InteractionObject_currentBlockhead) && !ON(o, DynamicObject_isNet);
    case USED: return !AT(void *, o, InteractionObject_currentBlockhead);
    case WORKBENCH: {
        int t = AT(int, o, Workbench_type);
        return !AT(void *, o, InteractionObject_currentBlockhead) && !AT(void *, o, Workbench_currentFuelBlockhead) && !ON(o, InteractionObject_isInUse) && !ON(o, Workbench_isInUseFuel)
            && !ON(o, DynamicObject_isNet) && t != 3 && t != 15 && t != 20 && t != 21;                    // a fire; those that make or keep electricity
    }
    case ITEM: return lies_still(o);
    }
    return false;
}
static inline bool draws_nothing(char *o, const Kind *k) {
    switch (k->draw) {
    case NOTHING: return true;
    case COLUMN: return AT(int, o, Column_itemType) != 264;
    case STAIRS: return AT(int, o, Stairs_itemType) != 263;
    case TORCH: return !ON(o, Torch_animates) || !AT(void *, o, Torch_savedDrawBuffer);
    case DOOR: return ON(o, Door_open) ? AT(float, o, Door_openCloseTransition) >= 1.0f : AT(float, o, Door_openCloseTransition) <= 0;
    case WORKBENCH: {
        if (!g_draw_dt || AT(void *, o, Workbench_savedDrawBuffer) || AT(void *, o, Workbench_sound) || ON(o, InteractionObject_isInUse) || AT(int, o, Workbench_type) == 26 || AT(int, o, Workbench_type) == 24
            || !(AT(float, o, Workbench_particleCreateTimerSteamEngine) <= 0.0009f)) return false;
        float *t = &AT(float, o, Workbench_animationLoopTimer), dt;       // out of sight; its flames go on in step with the others
        memcpy(&dt, &g_dt, 4);
        if (*t + dt > 0.19f) return false;
        *t += dt;
        return true;
    }
    }
    return false;
}
// A loose item outside the picture: only its two clocks go on. (It tells the others when it has settled, a second after it fell.)
static inline bool out_of_sight(char *o, const Kind *k) {
    if (k->update != ITEM) return false;
    float *bounce = &AT(float, o, FreeBlock_bounceTimer), *turn = &AT(float, o, FreeBlock_rotation), dt;
    if (!(*bounce > 1.01f)) return false;
    int w = AT(int, AT(char *, g_dyn, DynamicWorld_world), World_worldWidthMacro) * 32, a = g_view.x0, b = g_view.x1;
    Square p = AT(Square, o, DynamicObject_pos);
    a += a - p.x >= w / 2 ? -w : a - p.x < -w / 2 ? w : 0;
    b += b - p.x >= w / 2 ? -w : b - p.x < -w / 2 ? w : 0;
    if (p.x >= a && p.x <= b && p.y >= g_view.y0 && p.y <= g_view.y1) return false;
    memcpy(&dt, &g_dt, 4);
    *bounce += dt; *turn += dt;
    return true;
}
// What the game does with the notes for other players after each update. Alone, they are only wiped.
static void wipe_notes(char *o) {
    if (ON(o, DynamicObject_updateNeedsToBeSent) || ON(o, DynamicObject_creationDataNeedsToBeSent) || (ON(o, DynamicObject_unreliableUpdateNeedsToBeSent) && AT(int, g_dyn, DynamicWorld_sendUnreliableCounter) == 0))
        AT(char, o, DynamicObject_updateNeedsToBeSent) = AT(char, o, DynamicObject_creationDataNeedsToBeSent) = AT(char, o, DynamicObject_unreliableUpdateNeedsToBeSent) = 0;
}

typedef bool Skip(char *, const Kind *);
// ---- the bench: does the game come to the same? ----------------------------------------------------------------------
static Matrix g_m[2];
static bool checked(char *o, const Kind *k, Skip *skip, bool draw) {
    static unsigned long times[2], wrong;
    static uint8_t was[4096], ours[4096];
    size_t n = ((size_t (*)(void *))so_symbol_any("class_getInstanceSize"))(k->class);
    if (n > sizeof was) return false;
    memcpy(was, o, n);
    if (!skip(o, k)) { if (memcmp(was, o, n)) printf("BH_THINGS: %s changed though it was not skipped\n", class_of(o)); return false; }
    memcpy(ours, o, n); memcpy(o, was, n);
    unsigned long before = still_all_draws();
    if (draw) ((void (*)(void *, void *, uint32_t, Matrix, Matrix, int, int, int, int))(void *)g_send)(o, SEL(DRAW), g_dt, g_m[0], g_m[1], g_view.x0, g_view.x1, g_view.y0, g_view.y1);
    else SEND(o, UPDATE, g_dt, g_adt, g_sim);
    times[draw]++;
    bool bad = memcmp(ours, o, n) || still_all_draws() != before;
    if (bad && wrong++ < 40) { size_t i = 0; while (i < n && ours[i] == ((uint8_t *)o)[i]) i++; printf("BH_THINGS: %s %s differs at %zu (was %02x, ours %02x, now %02x), %lu draws\n", class_of(o), draw ? "draw" : "update", i, was[i], ours[i], ((uint8_t *)o)[i], still_all_draws() - before); if (draw && wrong < 4) printf("   at %d,%d; view %d..%d, %d..%d; %08x %08x\n", AT(Square, o, DynamicObject_pos).x, AT(Square, o, DynamicObject_pos).y, g_view.x0, g_view.x1, g_view.y0, g_view.y1, (unsigned)g_view.x0, (unsigned)g_dt); }
    if ((times[0] + times[1]) % 400000 == 0) printf("BH_THINGS: %lu updates and %lu drawings skipped, %lu wrong\n", times[0], times[1], wrong);
    return !bad;
}

// ---- the next one, please ----------------------------------------------------------------------------------------
static inline Node *after(Node *n) {
    if (n->right) { n = n->right; while (n->left) n = n->left; return n; }
    while (n != n->parent->left) n = n->parent;
    return n->parent;
}
static inline bool is_end(const Node *n) { return (uintptr_t)n - (uintptr_t)(g_dyn + DynamicWorld_dynamicObjects) < KINDS * 12; }      // the end is inside the DynamicWorld itself
static inline __attribute__((always_inline)) Node *walk(Node *n, Skip *skip, bool draw) {
    const Kind *k = NULL;
    for (; !is_end(n); n = after(n)) {
        char *thing = n->thing;
        if (!k || k->class != *(void **)(void *)thing) k = kind_of(thing);                   // one list, one kind
        __builtin_prefetch(n->right);
        if (__builtin_expect(g_verify, 0) ? !checked(thing, k, skip, draw) : !skip(thing, k)) break;
        if (!draw && AT(uint32_t, thing, DynamicObject_needsRemoved)) wipe_notes(thing);      // these four flags are one word
    }
    return n;
}
static Node *next(Node *n) {                     // std::__1::__tree_next
    uint32_t from = (uint32_t)((uintptr_t)__builtin_return_address(0) - g_app);
    n = after(n);
    if (!g_dyn || from - 0x8cbf40 >= 0x8dc07c - 0x8cbf40) return n;
    if (from == 0x8ce71c) return walk(n, idle, false);                    // -[DynamicWorld update:accurateDT:isSimulation:]
    if (from == 0x8d4fa8) return walk(n, out_of_sight, true);             // -[DynamicWorld drawFreeBlocks:...]
    if (from >= 0x8d4ff0) return walk(n, draws_nothing, true);            // -[DynamicWorld draw:...]
    return n;
}
static void (*g_update)(void *, void *, uint32_t, uint32_t, uint32_t);
static void update(void *self, void *cmd, uint32_t dt, uint32_t accurate, uint32_t simulation) {
    char *was = g_dyn;                           // only alone: other players must hear of everything
    g_dyn = AT(void *, self, DynamicWorld_server) || AT(void *, self, DynamicWorld_client) ? NULL : self;
    g_dt = dt; g_adt = accurate; g_sim = simulation;
    g_near.n = -1;
    g_update(self, cmd, dt, accurate, simulation);
    g_dyn = was;
}
typedef void (*Draw)(void *, void *, uint32_t, Matrix, Matrix, int, int, int, int, int);
static Draw g_draw_items, g_draw_things;
#define DRAWING(name, original) static void name(void *self, void *cmd, uint32_t dt, Matrix p, Matrix m, int x0, int x1, int y0, int y1, int hide) { \
    g_dyn = self; g_dt = dt; g_draw_dt = true; g_view.x0 = x0; g_view.x1 = x1; g_view.y0 = y0; g_view.y1 = y1; \
    if (g_verify) { g_m[0] = p; g_m[1] = m; } \
    original(self, cmd, dt, p, m, x0, x1, y0, y1, hide); \
    g_dyn = NULL; g_draw_dt = false; }
DRAWING(draw_items_theirs, g_draw_items)
DRAWING(draw_things, g_draw_things)
// The same loop for loose items, with the cubes among them drawn by items.c.
static void draw_items_ours(void *self, uint32_t dt, const Matrix *p, const Matrix *m, int x0, int x1, int y0, int y1) {
    const ItemsView v = { (const float *)(const void *)p, (const float *)(const void *)m, dt, x0, x1, y0, y1 };
    g_dyn = self; g_dt = dt; g_draw_dt = true; g_view.x0 = x0; g_view.x1 = x1; g_view.y0 = y0; g_view.y1 = y1;
    items_begin(self, &v);
    for (Node *n = AT(Node *, self, DynamicWorld_dynamicObjects + ITEMS * 12); !is_end(n); n = walk(after(n), out_of_sight, true)) {
        char *o = n->thing;
        if (items_too_many(AT(Square, o, DynamicObject_pos).x, AT(int, o, FreeBlock_itemType)) || (kind_of(o)->update == ITEM && items_draw(o))) continue;
        items_end();
        ((void (*)(void *, void *, uint32_t, Matrix, Matrix, int, int, int, int))(void *)g_send)(o, SEL(DRAW), dt, *p, *m, x0, x1, y0, y1);
    }
    items_end();
    g_dyn = NULL; g_draw_dt = false;
}
// Bench, BH_ITEMS=1 with BH_SAME=1: both ways, and compares what each draw had to go by.
extern void same_start(void) __attribute__((weak)); extern int same_stop(uint32_t *) __attribute__((weak)); extern bool same_on(void) __attribute__((weak));
extern void same_compare(const char *, const uint32_t *, int, const uint32_t *, int) __attribute__((weak));
static void both_ways(void *self, void *cmd, uint32_t dt, Matrix p, Matrix m, int x0, int x1, int y0, int y1, int hide) {
    static uint32_t a[4001], b[4001], was[4000][2], theirs[4000][2];
    int n = 0;
    g_dyn = self;
    #define EACH for (Node *q = (n = 0, AT(Node *, self, DynamicWorld_dynamicObjects + ITEMS * 12)); !is_end(q) && n < 4000; q = after(q), n++)
    EACH { was[n][0] = AT(uint32_t, q->thing, FreeBlock_bounceTimer); was[n][1] = AT(uint32_t, q->thing, FreeBlock_rotation); }
    same_start(); draw_items_theirs(self, cmd, dt, p, m, x0, x1, y0, y1, hide);
    const int na = same_stop(a);
    g_dyn = self;
    EACH { theirs[n][0] = AT(uint32_t, q->thing, FreeBlock_bounceTimer); theirs[n][1] = AT(uint32_t, q->thing, FreeBlock_rotation); AT(uint32_t, q->thing, FreeBlock_bounceTimer) = was[n][0]; AT(uint32_t, q->thing, FreeBlock_rotation) = was[n][1]; }
    same_start(); draw_items_ours(self, dt, &p, &m, x0, x1, y0, y1);
    const int nb = same_stop(b);
    static int clocks;
    g_dyn = self;
    EACH if ((theirs[n][0] != AT(uint32_t, q->thing, FreeBlock_bounceTimer) || theirs[n][1] != AT(uint32_t, q->thing, FreeBlock_rotation)) && clocks++ < 20) printf("SAME: item %d: its clocks are not the same\n", n);
    #undef EACH
    g_dyn = NULL;
    same_compare("items", a, na, b, nb);
}
static void draw_items(void *self, void *cmd, uint32_t dt, Matrix p, Matrix m, int x0, int x1, int y0, int y1, int hide) {
    static int how = -1;                         // BH_ITEMS=0: the game's own way
    if (how < 0) how = plat_is_bench() && getenv("BH_ITEMS") ? atoi(getenv("BH_ITEMS")) : 2;
    if (hide == 3) return;                       // as the game does
    if (!items_ready() || !how || g_verify) draw_items_theirs(self, cmd, dt, p, m, x0, x1, y0, y1, hide);
    else if (how == 1 && same_on && same_on()) both_ways(self, cmd, dt, p, m, x0, x1, y0, y1, hide);
    else draw_items_ours(self, dt, &p, &m, x0, x1, y0, y1);
}

void things_setup(uintptr_t app) {
    int missing = 0;
    #define CHECK(c, f, at) { const int *is = objc_field(#c, #f); missing += !is || *is != at; }
    FIELDS(CHECK)
    static const struct { const char *name; void *at; } wanted[] = { { "_Z11tileIsSolidP4Tile", &g_solid }, { "_Z11tileIsWaterP4Tile", &g_water }, { "_Z15tileIsAirOrSnowP4Tile", &g_air_snow },
        { "_Z25tileAtWorldPositionLoadediiP5World", &g_square }, { "_Z27itemTypeIsInteractionObject8ItemType", &g_is_object }, { "_Z33itemTypeRequiresOwnershipToRemove8ItemType", &g_owned }, { "class_getMethodImplementation", &g_method } };
    for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++) if (!(*(void **)wanted[i].at = so_symbol_any(wanted[i].name))) missing++;
    uintptr_t tree = app + 0x5dc5d8;             // its own copy; other libraries have one too
    // the functions as they were read, and the places that ask for the next one
    static const uint32_t starts[] = { 0x8cbf40, 0x8d4760, 0x8d4ff0 }, calls[] = { 0x8ce718, 0x8d4fa4, 0x8d6778, 0x8dc024 };
    for (int i = 0; i < 3; i++) missing += *(const uint32_t *)(app + starts[i]) != 0xe92d4df0u || *(const uint32_t *)(app + starts[i] + 4) != 0xe28db018u;
    for (int i = 0; i < 4; i++) { uint32_t w = *(const uint32_t *)(app + calls[i]); missing += w >> 24 != 0xeb || app + calls[i] + 8 + (uintptr_t)((int32_t)(w << 8) >> 6) != tree; }
    if (missing || *(const uint32_t *)tree != 0xe24dd010u) { LOGW("things", "not the code expected (%d): every thing is asked with every picture", missing); return; }
    if (plat_is_bench()) { const char *e = getenv("BH_THINGS"); g_verify = e ? atoi(e) : 0; if (g_verify < 0) return; }
    g_app = app;
    *(void **)&g_update = so_hook_arm_keep(app + starts[0], (void *)update);
    *(void **)&g_draw_items = so_hook_arm_keep(app + starts[1], (void *)draw_items);
    *(void **)&g_draw_things = so_hook_arm_keep(app + starts[2], (void *)draw_things);
    so_hook_arm(tree, (void *)next);
    items_setup(app);
}
