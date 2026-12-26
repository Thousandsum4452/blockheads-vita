// Loose items: what is dug out, dropped or falls from a tree. Most of them are small turning cubes. For every single one the game puts
// together four lists of names, looks up a shader and two pictures by name, asks for seven places in the shader one by one, sets three of
// them twice, and multiplies its matrices with code that was not optimised: 22 thousand cycles each, and in a big base with the camera
// far away there are 180 of them, a third of the time a picture may take. All of them use the same shader and the same pictures.
//
// Here that is set up once for as many cubes as follow one another; each only brings its place, its turn and its light. What reaches the
// graphics library is what the game would have sent, to the last bit: BH_ITEMS=1 on the bench draws everything both ways and compares
// what every draw had to go by. Items that are still falling into place, and those that are flat pictures, go the game's own way.
#include "items.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdlib.h>

#define SFP __attribute__((pcs("aapcs")))
#define FIELDS(F) F(DynamicObject, pos) F(DynamicObject, floatPos) F(DynamicObject, needsRemoved) F(DynamicObject, world) F(DynamicObject, cache) F(FreeBlock, bounceTimer) F(FreeBlock, rotation) F(FreeBlock, blockCube) \
    F(DrawCube, vertices) F(DrawCube, texCoords) F(DrawCube, normals) F(DrawCube, multitexture) F(DrawCube, luminous) F(World, worldWidthMacro) F(World, macroTiles) F(CPCache, shaderCache)
FIELDS(DECLARE_FIELD)
#define DRAW 0x62f868                            // -[FreeBlock draw:projectionMatrix:...]
#define NAMES 7                                  // places in the shader "FreeBlock": mvp_matrix, texture, daylight, normal_matrix, destruct_texture, artificalLight, lightPosition

static bool g_ok;
static void *g_cube_class;
static const uint8_t *(*g_square)(int, int, void *, void *);              // tileAtWorldPosition: NULL when that part is not loaded
static void (*g_vector)(float *, void *, void *);                         // objc_msgSend_stret, for an answer of four floats
static void (*g_push_test)(int), (*g_push_mask)(int), (*g_pop_test)(void), (*g_pop_mask)(void);
static void (*g_use)(unsigned), (*g_one)(int, int), (*g_bind)(unsigned, unsigned), (*g_active)(unsigned), (*g_enable)(unsigned), (*g_disable)(unsigned);
static void (*g_matrix)(int, int, int, const float *), (*g_draw)(unsigned, int, int);
static SFP void (*g_four)(int, float, float, float, float);
static void (*g_pointer)(unsigned, int, unsigned, int, int, const void *);

static ItemsView g_v;
static char *g_world;
static bool g_open, g_known;                     // the shader is in use; the names have been looked up for this picture
static unsigned g_program, g_blocks, g_cracks;
static int g_at[NAMES], g_wide;
static float g_day[4];

// ---- eight of a kind in a column -------------------------------------------------------------------------------------
#define NKIND 2048                               // a power of two
static struct { uint32_t key; uint16_t round; uint8_t n; } g_kinds[NKIND];
static uint16_t g_round;
bool items_too_many(int x, int type) {
    const uint32_t key = ((uint32_t)x << 11) + (uint32_t)type;
    uint32_t h = key * 2654435761u >> 21;
    for (int k = 0; k < 64; k++, h++) {
        h &= NKIND - 1;
        if (g_kinds[h].round != g_round) { g_kinds[h].key = key; g_kinds[h].round = g_round; g_kinds[h].n = 1; return false; }
        if (g_kinds[h].key == key) { if (g_kinds[h].n >= 8) return true; g_kinds[h].n++; return false; }
    }
    return false;
}

// ---- the shader ------------------------------------------------------------------------------------------------------------
static bool look_up(void *cache) {               // once a picture; false: the game has not made it yet, so it draws this one itself
    static void *name, *blocks, *cracks, *shine;
    if (!name) { name = objc_text("FreeBlock"); blocks = objc_text("TileMap.png"); cracks = objc_text("TileDestruct.png"); shine = objc_text("TileReflect.png"); }
    void *shader = cache ? SEND(AT(void *, cache, CPCache_shaderCache), "objectForKey:", name) : NULL;
    if (!shader) return false;
    void *places = SEND(shader, "uniformLocations"), *b = SEND(cache, "textureNamed:", blocks), *c = SEND(cache, "textureNamed:withAlpha:", cracks, shine);
    if (count_of(places) < NAMES || !b || !c) return false;
    for (int i = 0; i < NAMES; i++) g_at[i] = INT(item_at(places, i), "intValue");
    g_program = (unsigned)INT(shader, "program"); g_blocks = (unsigned)INT(b, "name"); g_cracks = (unsigned)INT(c, "name");
    if (g_world) g_vector(g_day, g_world, SEL("dayColor")); else memset(g_day, 0, sizeof g_day);
    return g_known = true;
}
static void open_shader(void) {
    g_open = true;
    g_push_test(1); g_push_mask(1);
    g_use(g_program);
    g_one(g_at[1], 0); g_one(g_at[4], 1);
    g_four(g_at[5], 0, 0, 0, 1); g_four(g_at[6], 0, 0, 0, 0);
    g_enable(2);
    g_bind(0x0de1, g_blocks);
    g_active(0x84c1);
    g_bind(0x0de1, g_cracks);
}
void items_end(void) {
    if (!g_open) return;
    g_open = false;
    g_bind(0x0de1, 0);
    g_active(0x84c0);
    g_disable(2);
    g_pop_test(); g_pop_mask();
}
void items_begin(void *dyn, const ItemsView *v) {
    static const int *world;
    if (!world) { world = objc_field("DynamicWorld", "world"); g_cube_class = ((void *(*)(const char *))so_symbol_any("objc_getClass"))("DrawCube"); }
    g_v = *v;
    g_world = AT(char *, dyn, world);
    g_wide = AT(int, g_world, World_worldWidthMacro) * 32;
    g_known = g_open = false;
    if (!++g_round) { memset(g_kinds, 0, sizeof g_kinds); g_round = 1; }
}

// ---- one of them -------------------------------------------------------------------------------------------------------------
typedef float V4 __attribute__((vector_size(16), aligned(4), may_alias));
static void times(float *to, const float *a, const float *b) {             // columns, as everywhere here; added up in the game's order
    const V4 c0 = *(const V4 *)(const void *)a, c1 = *(const V4 *)(const void *)(a + 4), c2 = *(const V4 *)(const void *)(a + 8), c3 = *(const V4 *)(const void *)(a + 12);
    for (int i = 0; i < 16; i += 4) *(V4 *)(void *)(to + i) = c0 * b[i] + c1 * b[i + 1] + c2 * b[i + 2] + c3 * b[i + 3];
}
bool items_draw(char *o) {
    float *bounce = &AT(float, o, FreeBlock_bounceTimer), *turn = &AT(float, o, FreeBlock_rotation), dt;
    char *cube = AT(char *, o, FreeBlock_blockCube);
    if (!(*bounce > 1.01f) || !cube || *(void **)(void *)cube != g_cube_class || AT(char, cube, DrawCube_multitexture) || !AT(void *, cube, DrawCube_normals) || AT(char *, o, DynamicObject_world) != g_world) return false;
    if (!g_known && !look_up(AT(void *, o, DynamicObject_cache))) return false;
    memcpy(&dt, &g_v.dt, 4);
    *bounce += dt; *turn += dt;
    const Square p = AT(Square, o, DynamicObject_pos);
    int a = g_v.x0, b = g_v.x1;
    a += a - p.x >= g_wide / 2 ? -g_wide : a - p.x < -g_wide / 2 ? g_wide : 0;
    b += b - p.x >= g_wide / 2 ? -g_wide : b - p.x < -g_wide / 2 ? g_wide : 0;
    if (p.x < a || p.x > b || p.y < g_v.y0 || p.y > g_v.y1 || AT(char, o, DynamicObject_needsRemoved)) return true;
    const uint8_t *t = g_square(p.x, p.y, AT(void *, g_world, World_macroTiles), g_world);
    if (!t) return true;

    // where it is: beside the view when the world's seam lies between them; a little up and down
    const float *at = &AT(float, o, DynamicObject_floatPos), *v = g_v.view, r = *turn;
    float x = at[0], from = x - (float)g_v.x1;
    if (from > (float)(g_wide / 2)) x -= (float)g_wide; else if (from < (float)(-g_wide / 2)) x += (float)g_wide;
    const float y = at[1] + (0.0f + sinf(r * 4.0f) * 0.1f), z = -0.3f, c = cosf(r), s = sinf(r), one = c + (1.0f - c);
    float m[16], mvp[16];
    for (int i = 0; i < 4; i++) {
        m[i] = v[i] * c + v[8 + i] * -s;
        m[4 + i] = v[4 + i] * one;
        m[8 + i] = v[i] * s + v[8 + i] * c;
        m[12 + i] = i < 3 ? v[i] * x + v[4 + i] * y + v[8 + i] * z + v[12 + i] : v[15];
    }
    times(mvp, g_v.projection, m);
    const float normal[16] = { c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1 };

    // its light: that of lamps, no brighter than white and lifted where it is dark, and the sun's
    float red = (float)*(const uint16_t *)(const void *)(t + 14) / 1024.0f, green = (float)*(const uint16_t *)(const void *)(t + 16) / 1024.0f, blue = (float)*(const uint16_t *)(const void *)(t + 18) / 1024.0f;
    float most = red >= green ? red : green;
    if (!(most >= blue)) most = blue;
    if (most > 1.0f) { red /= most; green /= most; blue /= most; most = 1.0f; }
    const float lift = 1.0f / (most + 0.3f), sun = (float)t[7] / 255.0f;
    red = red * lift + sun * g_day[0]; green = green * lift + sun * g_day[1]; blue = blue * lift + sun * g_day[2];
    if (AT(char, cube, DrawCube_luminous)) { red = red * 0.5f + 0.5f; green = green * 0.5f + 0.5f; blue = blue * 0.5f + 0.5f; }

    if (!g_open) open_shader();
    g_four(g_at[2], red, green, blue, 1.0f);
    g_matrix(g_at[0], 1, 0, mvp);
    g_matrix(g_at[3], 1, 0, normal);
    g_pointer(0, 3, 0x1406, 0, 0, AT(void *, cube, DrawCube_vertices));
    g_pointer(1, 2, 0x1406, 0, 0, AT(void *, cube, DrawCube_texCoords));
    g_pointer(2, 3, 0x1406, 0, 0, AT(void *, cube, DrawCube_normals));
    g_draw(4, 0, 36);
    return true;
}

bool items_ready(void) { return g_ok; }
void items_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    static const struct { const char *name; void *at; } wanted[] = { { "_Z19tileAtWorldPositioniiP9MacroTileP5World", &g_square }, { "objc_msgSend_stret", &g_vector }, { "pushDepthTestState", &g_push_test }, { "pushDepthMaskState", &g_push_mask },
        { "popDepthTestState", &g_pop_test }, { "popDepthMaskState", &g_pop_mask }, { "__wrap_glUseProgram", &g_use }, { "__wrap_glUniform1i", &g_one }, { "__wrap_glBindTexture", &g_bind }, { "__wrap_glActiveTexture", &g_active },
        { "__wrap_glEnableVertexAttribArray", &g_enable }, { "__wrap_glDisableVertexAttribArray", &g_disable }, { "__wrap_glUniformMatrix4fv", &g_matrix }, { "__wrap_glDrawArrays", &g_draw }, { "__wrap_glUniform4f", &g_four }, { "__wrap_glVertexAttribPointer", &g_pointer } };
    for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++) if (!(*(void **)wanted[i].at = so_symbol_any(wanted[i].name))) { LOGW("items", "no %s", wanted[i].name); missing++; }
    // the function that was read: how far they hang below the middle, how much they move up and down, and what each cube is drawn with
    static const struct { uint32_t at, is; } know[] = { { DRAW, 0xe92d4df0u }, { 0x630514, 0xe309099au }, { 0x630518, 0xe34b0e99u }, { 0x6303b0, 0x3dcccccdu }, { 0x630bd0, 0x3e99999au }, { 0x631fc8, 0xe92d4df0u }, { 0x6303d4, 0xeeb11a00u } };
    for (size_t i = 0; i < sizeof know / sizeof *know; i++) if (*(const uint32_t *)(app + know[i].at) != know[i].is) { LOGW("items", "%#x is %08x", (unsigned)know[i].at, (unsigned)*(const uint32_t *)(app + know[i].at)); missing++; }
    if (missing) { LOGW("items", "not the code expected: the game draws loose items itself"); return; }
    g_ok = true;
}
