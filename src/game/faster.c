// The game's own code was built without optimisation, for phones with four fast cores. In a big base one picture asked 10,000 times
// how wide the world is and set 24,000 memory barriers, each of which costs a Cortex-A9 dozens of cycles. These functions give the
// same answers in a few instructions. Every place is checked first (its first instructions, or the exact shape of a getter); where
// something else is found, the game's own function stays. faster_check() compares old and new on the bench.
#include "faster.h"
#include "ground.h"
#include "../core/log.h"
#include "../gfx/still.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { signed char a, b, pad[2]; char *ground, *drawn; char rest[8]; } Part;       // the game's MacroTile: 32 x 32 squares; ground: their data, or NULL
_Static_assert(sizeof(void *) != 4 || sizeof(Part) == 20, "MacroTile is 20 bytes");
typedef struct { int x, y; } Square;
#define HIGH 1024
static int g_width, g_parts, g_zoom;             // offsets in World
#define WIDTH(w) (*(const int *)((const char *)(w) + g_width))
static int g_done, g_wanted;
static struct { uintptr_t at; int n; uint32_t old[6], now[6]; } g_put[96];                 // what was changed; the bench puts it back to compare
static int g_nput;

// ---- where is this square? ---------------------------------------------------------------------------------
static Part *part_at(int x, int y, Part *parts, void *world) {            // macroTileAtMacroPostion
    if ((unsigned)y >= HIGH / 32) return NULL;
    int w = WIDTH(world);
    while (x >= w) x -= w;
    while (x < 0) x += w;
    return parts + y * w + x;
}
static Part *part_of(int x, int y, Part *parts, void *world) {            // macroTileAtWorldPostion
    int w = WIDTH(world) * 32;
    while (x >= w) x -= w;
    while (x < 0) x += w;
    y /= 32;
    if ((unsigned)y >= HIGH / 32) return NULL;
    return parts + y * (w / 32) + x / 32;
}
static char *square_in(const char *ground, int x, int y) { return *(char *const *)(ground + 8) + (size_t)((y & 31) * 32 + (x & 31)) * 64; }
static void *square_at(int x, int y, Part *parts, void *world) {          // tileAtWorldPosition
    if ((unsigned)y >= HIGH) return NULL;
    int w = WIDTH(world);
    while (x >= w * 32) x -= w * 32;
    while (x < 0) x += w * 32;
    const Part *p = parts + (y >> 5) * w + (x >> 5);
    return p->ground ? square_in(p->ground, x, y) : NULL;
}
static char *(*g_load)(Square, void *);
static char *load_part(Square at, void *world) {                          // loadBlockAtMacroPos: from the card when it is not there yet
    const Part *p = part_at(at.x, at.y, *(Part *const *)((const char *)world + g_parts), world);
    if (!p) return NULL;
    if (p->ground && !p->b) return p->ground;
    return ground_is_copy(world) ? p->ground ? p->ground : ground_nothing() : g_load(at, world);
}
static void *square_loaded(int x, int y, void *world) {                   // tileAtWorldPositionLoaded
    if ((unsigned)y >= HIGH) return NULL;
    int w = WIDTH(world) * 32;
    while (x >= w) x -= w;
    while (x < 0) x += w;
    const char *g = load_part((Square){ x >> 5, y >> 5 }, world);
    return g ? square_in(g, x, y) : NULL;
}

// ---- what is this square? ----------------------------------------------------------------------------------
// These depend on a single byte of the square each (tried out on the bench with random squares), so the answers fit in a table
// that the game's own function fills in once.
enum { TRUNK, DEAD_TRUNK, TREE, DEAD_TREE, BUSH, PLANT, WATER, SOLID, AIR, AIR_WATER_SNOW, AIR_SNOW, GATE, DOOR, TRAPDOOR, HALF_CLEAR, BURNS, BENCH_, OBJECT, ROCK, NASK };
static const struct { const char *name; uint8_t byte; } g_ask[NASK] = {
    [TRUNK] = { "_Z15tileIsTreeTrunkP4Tile", 3 }, [DEAD_TRUNK] = { "_Z19tileIsDeadTreeTrunkP4Tile", 3 }, [TREE] = { "_Z10tileIsTreeP4Tile", 3 }, [DEAD_TREE] = { "_Z14tileIsDeadTreeP4Tile", 3 },
    [BUSH] = { "_Z10tileIsBushP4Tile", 3 }, [PLANT] = { "_Z11tileIsPlantP4Tile", 11 }, [WATER] = { "_Z11tileIsWaterP4Tile", 0 }, [SOLID] = { "_Z11tileIsSolidP4Tile", 0 }, [AIR] = { "_Z9tileIsAirP4Tile", 0 },
    [AIR_WATER_SNOW] = { "_Z20tileIsAirWaterOrSnowP4Tile", 0 }, [AIR_SNOW] = { "_Z15tileIsAirOrSnowP4Tile", 0 }, [GATE] = { "_Z16tileContainsGateP4Tile", 3 }, [DOOR] = { "_Z16tileContainsDoorP4Tile", 12 },
    [TRAPDOOR] = { "_Z20tileContainsTrapDoorP4Tile", 12 }, [HALF_CLEAR] = { "_Z31tileIsSemiTransparentSolidBlockP4Tile", 0 }, [BURNS] = { "_Z19tileIsBurnableBlockP4Tile", 0 },
    [BENCH_] = { "_Z15tileIsWorkbenchP4Tile", 3 }, [OBJECT] = { "_Z23tileIsInteractionObjectP4Tile", 3 }, [ROCK] = { "_Z10tileIsRockP4Tile", 0 },
};
static int8_t g_yes[NASK][256];

static int light_through(const uint8_t *t, int layer, void *world) {      // transparencyLevelForTile
    (void)world;
    if (!t) return 5;
    uint8_t k = layer == 1 || layer == 2 ? t[0] : t[1];
    bool glass = k == 4 || k == 0x18 || k == 0x3b || (unsigned)(k - 0x47) < 5;
    if (glass) return 2;
    if (layer == 1) {
        if (k != 2 && k != 3 && k != 5) return t[5] || t[12] == 0x45 ? 2 : 0;
        if (g_yes[TRUNK][t[3]] || t[3] == 0x2e || t[3] == 0x2b || t[3] == 0x2c) return t[5] ? 2 : 0;
        return g_yes[BUSH][t[3]] ? 2 : k == 3 ? 3 : 5;
    }
    if (layer == 2) {
        if (k == 2 || k == 5) return 5;
        if (k == 3) return 3;
        return g_yes[DOOR][t[12]] || g_yes[TRAPDOOR][t[12]] ? 5 : t[5] ? 2 : 0;
    }
    return k == 2 ? 5 : k == 3 ? 3 : t[12] == 0x45 || t[12] == 0x5f ? 2 : 0;
}

// ---- Objective-C ---------------------------------------------------------------------------------------------
// objc_copyStruct: what a property of 8 or 16 bytes is read with, behind two locks. Its words are copied one by one here; only
// the drawing thread changes the positions this is used for.
static void copy_struct(void *to, const void *from, long n, signed char atomic, signed char strong) {
    (void)atomic; (void)strong;
    uint32_t *d = to; const uint32_t *s = from;
    if (n == 8) { uint32_t a = s[0], b = s[1]; d[0] = a; d[1] = b; return; }
    if (n & 3 || (uintptr_t)to & 3 || (uintptr_t)from & 3) { memcpy(to, from, (size_t)n); return; }
    for (long i = 0; i < n / 4; i++) d[i] = s[i];
}

// ---- putting them in place --------------------------------------------------------------------------------------
static void write(uintptr_t at, const uint32_t *code, int n) {
    if (g_nput < (int)(sizeof g_put / sizeof g_put[0])) { g_put[g_nput].at = at; g_put[g_nput].n = n; memcpy(g_put[g_nput].old, (const void *)at, (size_t)n * 4); memcpy(g_put[g_nput++].now, code, (size_t)n * 4); }
    plat_code_write((void *)at, code, (size_t)n * 4);
    plat_flush_code((void *)at, (size_t)n * 4);
    g_done++;
}
// A getter: "return self->field", 13 to 15 instructions with a barrier, becomes three. The field's offset is read the way the getter does.
static bool shorten_getter(uintptr_t at) {
    const uint32_t *w = (const uint32_t *)at;
    g_wanted++;
    if ((w[0] & 0xffffff00u) != 0xe24dd000u || (w[3] & 0xffffff00u) != 0xe59d0000u || (w[4] & 0xfffff000u) != 0xe59f1000u || (w[5] & 0xfffff000u) != 0xe59f2000u || w[6] != 0xe08f2002u || w[7] != 0xe7911002u) return false;
    uint32_t base = (uint32_t)at + 0x18 + 8 + *(const uint32_t *)(at + 0x14 + 8 + (w[5] & 0xfff)), v = *(const uint32_t *)(uintptr_t)(base + *(const uint32_t *)(at + 0x10 + 8 + (w[4] & 0xfff)));
    int i = 8;
    if (w[i] == 0xe5911000u) { v = *(const uint32_t *)(uintptr_t)v; i++; }
    uint32_t load = w[i] == 0xe7900001u ? 0xe790000cu : w[i] == 0xe19000d1u ? 0xe19000dcu : 0;      // ldr / ldrsb r0, [r0, ip]
    if (!load || v > 0xffff) return false;
    write(at, (uint32_t[]){ 0xe300c000u | (v & 0xf000) << 4 | (v & 0xfff), load, 0xe12fff1eu }, 3);
    return true;
}
// A position: "copy the 8 bytes at self + offset to r0", through objc_copyStruct
static bool shorten_position(uintptr_t at, const char *field) {
    const int *off = so_symbol_any(field);
    g_wanted++;
    if (!off || (unsigned)*off > 0xff || *(const uint32_t *)at != 0xe92d4830u) return false;
    write(at, (uint32_t[]){ 0xe2811000u | (uint32_t)*off, 0xe891000cu, 0xe880000cu, 0xe12fff1eu }, 4);    // add r1, r1, #off; ldm r1, {r2, r3}; stm r0, {r2, r3}; bx lr
    return true;
}
static void *replace(const char *name, uint32_t first, void *with, bool keep) {               // returns the old function, if it is kept
    uintptr_t at = (uintptr_t)so_symbol_any(name);
    g_wanted++;
    if (!at || *(const uint32_t *)at != first) { LOGW("faster", "%s is not the code expected", name); return NULL; }
    if (keep) { g_done++; return so_hook_arm_keep(at, with); }
    write(at, (uint32_t[]){ 0xe51ff004u /* ldr pc, [pc, #-4] */, (uint32_t)(uintptr_t)with }, 2);
    return (void *)at;
}

void faster_setup(uintptr_t app) {
    const int *width = so_symbol_any("OBJC_IVAR_$_World.worldWidthMacro"), *parts = so_symbol_any("OBJC_IVAR_$_World.macroTiles");
    if (!width || !parts) { LOGW("faster", "the world's fields are not known"); return; }
    const int *zoom = so_symbol_any("OBJC_IVAR_$_World.pinchScale");
    g_width = *width; g_parts = *parts; g_zoom = zoom ? *zoom : 0;
    static const uint32_t getters[] = { 0x5d9824, 0x5d989c, 0x5d98e0, 0x5da63c, 0x5d9ce0,     // World worldWidthMacro, macroTiles, dynamicWorld, uiManager, windowInfo
        0x7c70b4, 0x7c70f0, 0xc8a440, 0x634640, 0x9a7014, 0x9a704c, 0x9a7090,               // Shader program, uniformLocations; Blockhead rideObject; FreeBlock itemType; CPTexture2D name, maxS, maxT
        0xb0bd58, 0xb0bd1c, 0xac745c, 0xac7498 };                                             // Workbench level, type; InventoryItem itemType, subItems
    for (size_t i = 0; i < sizeof getters / sizeof getters[0]; i++) if (!shorten_getter(app + getters[i])) LOGW("faster", "no getter as expected at %#x", getters[i]);
    if (!shorten_position(app + 0x83cfcc, "OBJC_IVAR_$_DynamicObject.pos")) LOGW("faster", "the position getter stays");
    if (!shorten_position(app + 0x83d02c, "OBJC_IVAR_$_DynamicObject.floatPos")) LOGW("faster", "the float position getter stays");

    for (int i = 0; i < NASK; i++) {             // the tables first: they ask the old functions
        int (*f)(const void *) = (int (*)(const void *))so_symbol_any(g_ask[i].name);
        uint8_t t[64] = { 0 };
        if (!f) continue;
        for (int v = 0; v < 256; v++) { t[g_ask[i].byte] = (uint8_t)v; g_yes[i][v] = (int8_t)f(t); }
    }
    for (int i = 0; i < NASK; i++) {             // cmp r0, #0; ldrbne r0, [r0, #byte]; ldrne ip, [pc, #4]; ldrsbne r0, [ip, r0]; bx lr; table
        uintptr_t at = (uintptr_t)so_symbol_any(g_ask[i].name);
        g_wanted++;
        const uint32_t w = at ? *(const uint32_t *)at : 0;
        if (w != 0xe92d4800u && (w & 0xffffff00u) != 0xe24dd000u) { LOGW("faster", "%s is not the code expected", g_ask[i].name); continue; }
        write(at, (uint32_t[]){ 0xe3500000u, 0x15d00000u | g_ask[i].byte, 0x159fc004u, 0x119c00d0u, 0xe12fff1eu, (uint32_t)(uintptr_t)g_yes[i] }, 6);
    }
    replace("_Z23macroTileAtMacroPostioniiP9MacroTileP5World", 0xe92d4800u, (void *)part_at, false);
    replace("_Z23macroTileAtWorldPostioniiP9MacroTileP5World", 0xe92d4800u, (void *)part_of, false);
    replace("_Z19tileAtWorldPositioniiP9MacroTileP5World", 0xe92d4830u, (void *)square_at, false);
    g_load = (char *(*)(Square, void *))replace("_Z19loadBlockAtMacroPos7intpairP5World", 0xe92d4830u, (void *)load_part, true);
    if (g_load) replace("_Z25tileAtWorldPositionLoadediiP5World", 0xe92d4800u, (void *)square_loaded, false);
    replace("_Z24transparencyLevelForTileP4TileiP5World", 0xe92d4800u, (void *)light_through, false);
    replace("objc_copyStruct", 0xe92d4c10u, (void *)copy_struct, false);
    // Vector2 and Vector: "as float *" and "from 2 or 4 floats" (r1.. hold the floats' bits)
    static const struct { const char *name; uint32_t first; int n; uint32_t code[4]; } small[] = {
        { "_ZN7Vector2cvPfEv", 0xe24dd004u, 1, { 0xe12fff1eu } }, { "_ZN6VectorcvPfEv", 0xe24dd004u, 1, { 0xe12fff1eu } },
        { "_ZN7Vector2C2Eff", 0xe24dd00cu, 2, { 0xe8800006u, 0xe12fff1eu } },                 // stm r0, {r1, r2}
        { "_ZN6VectorC2Effff", 0xe24dd014u, 3, { 0xe59dc000u, 0xe880100eu, 0xe12fff1eu } },   // ldr ip, [sp]; stm r0, {r1, r2, r3, ip}
    };
    for (size_t i = 0; i < sizeof small / sizeof small[0]; i++) {
        uintptr_t at = (uintptr_t)so_symbol_any(small[i].name);
        g_wanted++;
        if (!at || *(const uint32_t *)at != small[i].first) { LOGW("faster", "%s is not the code expected", small[i].name); continue; }
        write(at, small[i].code, small[i].n);
    }
    ground_setup(app, *width, *parts, g_zoom);
    LOGI("faster", "%d of %d small functions made shorter", g_done, g_wanted);
}

static void swap_all(bool old) {
    for (int i = 0; i < g_nput; i++) { plat_code_write((void *)g_put[i].at, old ? g_put[i].old : g_put[i].now, (size_t)g_put[i].n * 4); plat_flush_code((void *)g_put[i].at, (size_t)g_put[i].n * 4); }
}
int faster_check(void *world) {                  // the same questions to both, with the world as it is now
    enum { N = 40000 };
    uint32_t *a = malloc(N * 4), *b = malloc(N * 4);
    int bad = 0;
    Part *parts = *(Part **)((char *)world + g_parts);
    void *(*at)(int, int, Part *, void *) = (void *(*)(int, int, Part *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    void *(*pa)(int, int, Part *, void *) = (void *(*)(int, int, Part *, void *))so_symbol_any("_Z23macroTileAtMacroPostioniiP9MacroTileP5World");
    void *(*pw)(int, int, Part *, void *) = (void *(*)(int, int, Part *, void *))so_symbol_any("_Z23macroTileAtWorldPostioniiP9MacroTileP5World");
    int (*light)(const void *, int, void *) = (int (*)(const void *, int, void *))so_symbol_any("_Z24transparencyLevelForTileP4TileiP5World");
    for (int pass = 0; pass < 2; pass++) {
        uint32_t *to = pass ? b : a;
        swap_all(pass == 0);
        srand(7);
        for (int i = 0; i < N; i++) {
            int w = WIDTH(world) * 32, x = rand() % (w * 3) - w, y = rand() % (HIGH + 200) - 100, what = i % 7;
            if (i & 8) { x = 13274 + rand() % 200 - 100; y = 531 + rand() % 200 - 100; }                // around the test worlds' base
            uint8_t t[64];
            for (int k = 0; k < 64; k++) t[k] = (uint8_t)(rand() >> 7);
            if (i & 16) t[0] = (uint8_t)(rand() % 8);
            if (i & 32) t[5] = 0;
            if (i & 64) t[12] = (uint8_t)(0x40 + rand() % 0x30);
            if (i & 128) t[3] = (uint8_t)(rand() % 100);
            void *sq = at(x, y, parts, world);
            to[i] = what == 0 ? (uint32_t)(uintptr_t)sq : what == 1 ? (uint32_t)(uintptr_t)pa(x / 32, y / 32, parts, world) : what == 2 ? (uint32_t)(uintptr_t)pw(x, y, parts, world) :
                    what == 3 ? (uint32_t)light(sq, 1 + rand() % 3, world) : what == 4 ? (uint32_t)light(t, 1 + rand() % 3, world) : 0;
            if (what > 4) { const char *n = g_ask[rand() % NASK].name; to[i] = (uint8_t)((int (*)(const void *))so_symbol_any(n))(what == 5 || !sq ? t : sq); }
        }
    }
    for (int i = 0; i < N; i++) if (a[i] != b[i]) { if (bad++ < 10) LOGE("faster", "question %d (kind %d): %#x before, %#x now", i, i % 7, (unsigned)a[i], (unsigned)b[i]); }
    free(a); free(b);
    return bad;
}
