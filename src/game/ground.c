// The ground is drawn in blocks of 32 x 32 squares, and what stands in them is mostly part of that drawing. Building a block again is
// by far the most expensive thing the game does, 15 thousandths of a second for each on a Vita, as long as a whole picture may take.
// It does so far too often:
//   - for light: with every step the player takes, all four blocks around him are marked "the light has changed". Nearly always it
//     has not. So the squares a build looks at are compared first, by a sum over them (half a thousandth of a second);
//   - in turn: with every picture one of the blocks, for what changes slowly by itself (the seasons' colours). Here a block gets its
//     turn every 2.5 seconds, never two of them close together, and is only built if a square is different, or after 12 seconds.
// The game does not say so when a workbench is placed or gets better: it counts on the turns, which come many times a second there. So
// what stands on the squares is looked at ten times a second here, and the block is built at once when that is different.
// Two blocks that both have new light are built in different pictures. A block that was changed, by digging for example, is built at
// once, as always. (Water and such move by themselves, in the short part.)
// The big map is a by-product: a build gives a picture of the block for it, but not one that only had its turn, and not while a light
// is waiting to be added. So a block could stay black on the map for ever. One that has given no picture yet is asked for it.
// Zoomed out to the map everything goes as before: there the turns are what fills the map in.
#include "ground.h"
#include "dark.h"
#include "glow.h"
#include "map_save.h"
#include "../core/log.h"
#include "../gfx/still.h"
#include "objc.h"
#include "ahead.h"
#include "stops.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { signed char a, b, pad[2]; char *ground, *drawn; char rest[8]; } Part;       // the game's MacroTile, see faster.c
static int g_width, g_parts, g_zoom, g_dynamic;  // offsets in World
#define REBUILD 0xa1d730                         // +[WorldHelper reloadDrawBlock:world:waterAnimationIndex:slowAnimationIndex:mapPixelData:skyPixelData:]
#define TURN_MS 2500
#define APART_MS 120
#define STAND_MS 100
#define BENCH 46                                 // what stands on a square is byte 3 of its 64; this is a workbench
#define SEASON_MS 12000
#define MAP_US 12000                             // on the way to the map and there: so long a picture may build blocks, then the next one goes on
enum { CHANGED = 0x17c, LIGHT = 0x17d, TURN = 0x17e, SOON = 0x180 };      // in its DrawBlock: three flags and a countdown
static void *(*g_rebuild)(void *, void *, char *, void *, int, int, void *, void *);
static unsigned g_built, g_spared, g_aside, g_built_us, g_why[4];              // why not aside: the map is shown, new here, a neighbour is not loaded, what stands there is not

// The short part: water, lava and lamps are pictures that take turns, a few times a second. The game then goes over every square of
// every layer to find them, and which arrays it wrote in nobody knew, so all of them were compared again (1.3 million cycles a
// picture in a big base, a seventh of all its work). Here the squares that move are written down the first time after a build.
// A square is 4 corners of 16 bytes; bytes 3 and 10 of a corner say which picture it shows.
#define OLD_WATER 0x184
#define OLD_SLOW 0x188
#define NMOVES 19
static const struct { uint16_t array, count; bool fades; } g_layers[NMOVES] = {              // offsets in the DrawBlock; the first four only have water
    { 88, 268, true }, { 128, 308, false }, { 132, 312, false }, { 136, 316, false },
    { 8, 188, true }, { 56, 236, false }, { 68, 248, false }, { 32, 212, false }, { 44, 224, false },
    { 12, 192, true }, { 60, 240, false }, { 72, 252, false }, { 36, 216, false }, { 48, 228, false },
    { 16, 196, true }, { 64, 244, false }, { 76, 256, false }, { 40, 220, false }, { 52, 232, false } };
typedef struct { const uint8_t *array; int count, from, n; } Movers;       // the squares are in list[from .. from + n - 1]: number * 4 + which of the pictures
typedef struct { bool known; int room; uint32_t *list; Movers of[NMOVES]; } Moving;
static int (*g_painted)(int);                    // paintedIndexForImageIndex
#define SHOWS(q) ((q)[3] | (q)[10] << 8)          // column and row of the picture among all pictures, 32 in a row
#define CODE(picture) ((picture) % 32 | (picture) / 32 << 8)
static inline uint8_t faded(uint8_t v) { return v >= 255 ? 0 : (uint8_t)(255 - v); }
static void turn_square(uint8_t *q, uint8_t u, uint8_t v, bool fades) {
    if (fades) { q[21] = faded(q[23]); q[37] = faded(q[39]); }
    for (int k = 0; k < 4; k++) { q[k * 16 + 3] = u; q[k * 16 + 10] = v; }
}
static void find_moving(Moving *m, const char *b, const int old[2][3]) {
    int n = 0;
    for (int i = 0; i < NMOVES; i++) {
        Movers *o = &m->of[i];
        o->array = *(const uint8_t *const *)(const void *)(b + g_layers[i].array); o->count = *(const int *)(const void *)(b + g_layers[i].count); o->from = n; o->n = 0;
        const int *w = old[i >= 4];
        int kinds = i < 4 ? 1 : 3;
        for (int k = 0; k < o->count; k++) {
            const uint8_t *q = o->array + k * 64;
            __builtin_prefetch(q + 256);
            int at = SHOWS(q), j = 0;
            while (j < kinds && CODE(w[j]) != at) j++;
            if (j == kinds) continue;
            if (n == m->room) { uint32_t *more = realloc(m->list, (size_t)(m->room + 256) * 4); if (!more) return; m->list = more; m->room += 256; }
            m->list[n++] = (uint32_t)k << 2 | (uint32_t)j;
            o->n++;
        }
    }
    m->known = true;
}
static void take_turns(Moving *m, char *b, int water, int slow) {
    int was_water = *(int *)(void *)(b + OLD_WATER), was_slow = *(int *)(void *)(b + OLD_SLOW);
    const int old[2][3] = { { was_water + 14 }, { was_water + 46, was_slow + 672, was_slow + 704 } }, now[2][3] = { { water + 14 }, { water + 46, slow + 672, g_painted(slow + 672) } };
    for (int i = 0; m->known && i < NMOVES; i++) if (m->of[i].array != *(const uint8_t *const *)(const void *)(b + g_layers[i].array) || m->of[i].count != *(const int *)(const void *)(b + g_layers[i].count)) m->known = false;
    if (!m->known) find_moving(m, b, old);
    if (!m->known) return;
    for (int i = 0; i < NMOVES; i++) {
        const Movers *o = &m->of[i];
        const int *w = old[i >= 4], *t = now[i >= 4];
        bool any = false;
        for (int k = o->from; k < o->from + o->n; k++) {
            uint8_t *q = (uint8_t *)(uintptr_t)o->array + (m->list[k] >> 2) * 64;
            int j = (int)(m->list[k] & 3);
            if (SHOWS(q) != CODE(w[j]) || w[j] == t[j]) continue;
            turn_square(q, (uint8_t)(t[j] % 32), (uint8_t)(t[j] / 32), g_layers[i].fades);
            any = true;
        }
        if (any) still_changed_array(b, g_layers[i].array);
    }
    *(int *)(void *)(b + OLD_WATER) = water; *(int *)(void *)(b + OLD_SLOW) = slow;
}
// Bench, BH_TURNS=1: lets the game do it, puts everything back, does it here and compares.
static bool bench_turns(void *self, void *cmd, char *b, void *world, int water, int slow, void *map, void *sky, Moving *m) {
    static int on = -1, times, moved, wrong;
    if (on < 0) on = plat_is_bench() && getenv("BH_TURNS") != NULL;
    if (!on) return false;
    uint8_t *was[NMOVES], *theirs[NMOVES];
    int wi = *(int *)(void *)(b + OLD_WATER), si = *(int *)(void *)(b + OLD_SLOW), soon = *(int *)(b + SOON);
    signed char turn = b[TURN], light = b[LIGHT];       // light: when it was put off to the next picture
    #define EACH for (int i = 0; i < NMOVES; i++) { uint8_t *a = *(uint8_t **)(void *)(b + g_layers[i].array); size_t n = (size_t)*(int *)(void *)(b + g_layers[i].count) * 64;
    EACH was[i] = malloc(n + 1); theirs[i] = malloc(n + 1); if (n) memcpy(was[i], a, n); }
    b[TURN] = b[LIGHT] = 0;
    g_rebuild(self, cmd, b, world, water, slow, map, sky);
    int soon2 = *(int *)(b + SOON);
    EACH if (n) { memcpy(theirs[i], a, n); memcpy(a, was[i], n); } }
    *(int *)(void *)(b + OLD_WATER) = wi; *(int *)(void *)(b + OLD_SLOW) = si;
    take_turns(m, b, water, slow);
    EACH times++; for (size_t k = 0; k < n; k += 64) { moved += memcmp(theirs[i] + k, was[i] + k, 64) != 0; wrong += memcmp(theirs[i] + k, a + k, 64) != 0; } free(was[i]); free(theirs[i]); }
    #undef EACH
    wrong += soon2 != soon; b[TURN] = turn; b[LIGHT] = light; *(int *)(b + SOON) = soon;
    if (times % (NMOVES * 200) == 0) printf("BH_TURNS: %d arrays, %d squares moved, %d wrong\n", times, moved, wrong);
    return true;
}

// ---- does it have to be built? ------------------------------------------------------------------------------------------
// All that a build reads of the world: the block's squares, and three more on every side. A sum for the block (the one in the middle) and each of
// its eight neighbours; 0: not loaded. The game gives neighbours up that are out of sight, and loads them again when it builds this block, so a
// missing one says nothing about whether anything has changed. (It did once: a block at the edge was built every 2.5 seconds for nothing.)
typedef struct { uint32_t of[9]; } Squares;
static Squares squares_now(void *world, int x, int y) {
    const int w = *(const int *)(const void *)((const char *)world + g_width);
    Part *const parts = *(Part **)(void *)((char *)world + g_parts);
    Squares all;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        uint32_t s = 1, *to = &all.of[(dy + 1) * 3 + dx + 1];
        *to = 1;
        if ((unsigned)(y + dy) >= 32) continue;   // above or below the world
        const Part *p = parts + (y + dy) * w + ((x + dx) % w + w) % w;
        *to = 0;
        if (!p->ground) continue;
        const char *q = *(char *const *)(const void *)(p->ground + 8);    // 64 bytes a square, 32 in a row
        const int from = dy < 0 ? 29 : 0, rows = dy ? 3 : 32;
        if (!dx) s = still_sum(q + from * 2048, (uint32_t)rows * 2048);
        else for (int r = from; r < from + rows; r++) s = s * 31 + still_sum(q + r * 2048 + (dx < 0 ? 29 * 64 : 0), 3 * 64);
        *to = s ? s : 1;
    }
    return all;
}
static bool different(const Squares *now, const Squares *built) {
    for (int i = 0; i < 9; i++) if (now->of[i] && now->of[i] != built->of[i]) return true;
    return !now->of[4];
}
typedef struct { const void *block; int x, y; uint32_t built, looked, asked, stood, stand; Squares squares; bool pictured, drawn, again, here; Moving moving; } Seen;       // drawn: built at least once here; again: must be built
static Seen *seen_all(void) { static Seen seen[64]; return seen; }
static Seen *seen_block(const char *b, uint32_t now, bool *same) {
    Seen *const seen = seen_all();
    unsigned i = (unsigned)((uintptr_t)b >> 4) & 63, k = 0;
    while (k < 64 && seen[(i + k) & 63].block && seen[(i + k) & 63].block != b) k++;
    if (k == 64) { for (k = 0; k < 64; k++) free(seen[k].moving.list); memset(seen, 0, 64 * sizeof *seen); k = 0; }
    Seen *s = &seen[(i + k) & 63];
    const int *at = (const int *)(const void *)b;
    *same = s->block == b && s->x == at[0] && s->y == at[1];
    if (*same) return s;
    s->block = b; s->x = at[0]; s->y = at[1]; s->looked = now - TURN_MS; s->asked = s->stood = now; s->stand = 0; memset(&s->squares, 0, sizeof s->squares); s->pictured = s->drawn = s->again = s->here = false; s->moving.known = false;
    return s;
}
// All that a build makes: these arrays (offsets in the DrawBlock, with that of the count, bytes for each and room), the light's little picture,
// and where leaves and such blow about.
#define NARRAYS 39
static struct { uint16_t array, count, bytes, room; } g_arrays[NARRAYS];
#define BLOCK 504
#define PIXELS 0x178                             // 64 x 64, for the texture at 0x174
#define TEXTURE 0x174
#define BLOWN 0x1ec
#define ARRAY(b, i) (*(char **)(void *)((char *)(b) + g_arrays[i].array))
#define COUNT(b, i) (*(int *)(void *)((char *)(b) + g_arrays[i].count))
static void set_arrays(void) {
    static const uint16_t last[3] = { 40, 8, 16 };         // the last one counts corners, five for a square
    for (int i = 0; i < NARRAYS; i++) {
        int k = i < 36 ? i : 36 + (i - 36) * 3;
        g_arrays[i].array = (uint16_t)(8 + k * 4); g_arrays[i].count = (uint16_t)(188 + k * 4); g_arrays[i].bytes = i < 36 ? 64 : last[i - 36]; g_arrays[i].room = i == 38 ? 5120 : 1024;
    }
}
// The game's own building of a block, and then the dark in it with far fewer corners (dark.h).
static unsigned g_dark_was, g_dark_is;
static void *build_block(void *self, void *cmd, char *b, void *world, int water, int slow, void *map, void *sky) {
    void *r = g_rebuild(self, cmd, b, world, water, slow, map, sky);
    static int never = -1;                       // the bench, BH_DARK=1: as it was
    if (never < 0) never = plat_is_bench() && getenv("BH_DARK") != NULL;
    const int n = COUNT(b, NARRAYS - 1), m = never ? n : dark_merge((DarkCorner *)(void *)ARRAY(b, NARRAYS - 1), n);
    if (n >= 200 && m == n && !never) { static bool said; if (!said) LOGW("ground", "the dark is not as we know it"); said = true; }
    if (m != n) { COUNT(b, NARRAYS - 1) = m; __atomic_fetch_add(&g_dark_was, (unsigned)n, __ATOMIC_RELAXED); __atomic_fetch_add(&g_dark_is, (unsigned)m, __ATOMIC_RELAXED); }
    return r;
}
// Bench, BH_GROUND=1: what is not built is built after all, and must come out as it was.
static uint32_t arrays_sum(const char *b) {
    uint32_t h = 1;
    for (int i = 0; i < NARRAYS; i++) { int n = COUNT(b, i); h = h * 31 + (uint32_t)n + (n ? still_sum(ARRAY(b, i), (uint32_t)n * g_arrays[i].bytes) : 0); }
    return h;
}
static void bench_ground(void *self, void *cmd, char *b, void *world, void *map, void *sky) {
    static int on = -1, times, wrong;
    if (on < 0) on = plat_is_bench() && getenv("BH_GROUND") != NULL;
    if (!on) return;
    char was[4] = { b[CHANGED], b[LIGHT], b[TURN] };
    uint32_t before = arrays_sum(b);
    b[LIGHT] = 1;
    free(build_block(self, cmd, b, world, *(int *)(void *)(b + OLD_WATER), *(int *)(void *)(b + OLD_SLOW), map, sky));
    b[CHANGED] = was[0]; b[LIGHT] = was[1]; b[TURN] = was[2];
    times++; wrong += before != arrays_sum(b);
    if (times % 10 == 0 || before != arrays_sum(b)) printf("BH_GROUND: %d not built, %d of them would have been different\n", times, wrong);
}
// What stands on the block's own squares, with the kind and the level of its workbenches.
static void *(*g_bench_at)(void *, void *, int, int);
static uint32_t standing(void *world, int x, int y) {
    const Part *p = *(Part **)(void *)((char *)world + g_parts) + y * *(const int *)(const void *)((const char *)world + g_width) + x;
    void *const dynamic = g_dynamic ? *(void **)(void *)((char *)world + g_dynamic) : NULL;
    if (!p->ground) return 0;
    const unsigned char *q = *(unsigned char *const *)(const void *)(p->ground + 8) + 3;
    uint32_t s = 1;
    for (int i = 0; i < 1024; i++, q += 64) {
        s = s * 31 + *q;
        if (*q != BENCH || !dynamic || !g_bench_at) continue;
        void *bench = g_bench_at(dynamic, SEL("workbenchAtPos:"), x * 32 + (i & 31), y * 32 + (i >> 5));
        if (bench) s = (s * 31 + (uint32_t)INT(bench, "type") + 1) * 31 + (uint32_t)INT(bench, "level");
    }
    return s;
}
// ---- built by another processor -----------------------------------------------------------------------------------------
// The Vita has three processors for a game, and this one used a single one of them. A block that is shown already is built aside: from a copy
// of the squares, with a copy of the world that has nothing but those, into arrays of its own. The picture goes on with the block as it was
// and takes over what came out in the next picture or the one after. What a build looks up in the world besides the squares are the benches;
// they are looked up when the copy is made.
#define NJOB 2
#define NBENCH 64
enum { FREE, WAITING, WORKING, DONE };
typedef struct { int x, y; void *bench; } Bench;
typedef struct {
    int state, x, y, nbench, water, slow;
    char *b, *world, *dynamic, *squares;         // b: the block it is for, only to be used when the game asks for that block
    Part *parts;
    void *self, *cmd, *map, *sky, *result;
    Squares seen;
    unsigned us, picture;
    volatile bool lacks;                         // it needed squares that are not loaded: only the thread that draws may load them
    char block[BLOCK], ground[9][16];
    Bench bench[NBENCH];
} Job;
static Job g_job[NJOB];
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_less = PTHREAD_COND_INITIALIZER;
static int g_workers;                            // 0 not started, -1: there are none, everything is done by the thread that draws
static size_t g_world_size, g_dynamic_size, (*g_size)(void *);
static void (*g_bind)(unsigned, unsigned), (*g_picture)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
static void *bench_at(void *self, void *cmd, int x, int y) {
    for (int i = 0; i < NJOB; i++) if (self && self == g_job[i].dynamic) {
        for (int k = 0; k < g_job[i].nbench; k++) if (g_job[i].bench[k].x == x && g_job[i].bench[k].y == y) return g_job[i].bench[k].bench;
        return NULL;
    }
    return g_bench_at(self, cmd, x, y);
}
// A copy of the world has no more than was copied. Is this one of them, and does it ask for something else? (From faster.c and stops.c, before the game's
// own loading: on a copy that would be the end.) What it gets instead is a part full of air; what it builds is thrown away.
static char *nothing(void) { static char *part, empty[16]; if (!part) { char *q = calloc(1, 65536); if (!q) return NULL; memcpy(empty + 8, &q, sizeof q); part = empty; } return part; }
bool ground_is_copy(const void *world) {
    for (int i = 0; i < NJOB; i++) if (g_job[i].world && world == g_job[i].world) { g_job[i].lacks = true; return true; }
    return false;
}
char *ground_nothing(void) { return nothing(); }
static void *worker(void *arg) {
    plat_helper_thread("the ground");
    (void)arg;
    pthread_mutex_lock(&g_m);
    for (;;) {
        Job *j = NULL;
        for (int i = 0; i < NJOB; i++) if (g_job[i].state == WAITING && (!j || (int)(g_job[i].picture - j->picture) < 0)) j = &g_job[i];
        if (!j) { pthread_cond_wait(&g_more, &g_m); continue; }
        j->state = WORKING;
        pthread_mutex_unlock(&g_m);
        uint64_t t = plat_us();
        j->result = build_block(j->self, j->cmd, j->block, j->world, j->water, j->slow, j->map, j->sky);
        j->us = (unsigned)(plat_us() - t);
        pthread_mutex_lock(&g_m);
        j->state = DONE;
        pthread_cond_broadcast(&g_less);
    }
    return NULL;
}
static int job_state(const Job *j) { pthread_mutex_lock(&g_m); int s = j->state; pthread_mutex_unlock(&g_m); return s; }
static void job_free(Job *j) {                   // whatever it was doing, nobody wants it any more
    pthread_mutex_lock(&g_m);
    if (j->state == WAITING) j->state = DONE;
    while (j->state == WORKING) pthread_cond_wait(&g_less, &g_m);
    j->state = FREE;
    pthread_mutex_unlock(&g_m);
    free(j->result); j->result = NULL;
    for (int i = 0; i < j->nbench; i++) SEND(j->bench[i].bench, "release");
    j->nbench = 0; j->b = NULL;
}
static bool job_memory(Job *j, void *world, int w) {
    if (j->squares) return true;
    const size_t parts = (size_t)w * 32 * sizeof(Part);
    void *const dynamic = *(void **)(void *)((char *)world + g_dynamic);
    g_world_size = g_size(*(void **)world); g_dynamic_size = g_size(*(void **)dynamic);
    if (!(j->squares = calloc(1, 9 * 65536)) || !(j->parts = calloc(1, parts)) || !(j->world = malloc(g_world_size)) || !(j->dynamic = malloc(g_dynamic_size))) return false;
    memset(j->block, 0, BLOCK);
    for (int i = 0; i < NARRAYS; i++) if (!(ARRAY(j->block, i) = calloc(g_arrays[i].room, g_arrays[i].bytes))) return false;
    if (!(*(char **)(void *)(j->block + PIXELS) = calloc(1, 64 * 64 * 4))) return false;
    return true;
}
static void job_forget(Job *j) {
    if (job_state(j) != FREE) job_free(j);
    for (int i = 0; i < NARRAYS; i++) free(ARRAY(j->block, i));
    free(*(char **)(void *)(j->block + PIXELS)); free(*(char **)(void *)(j->block + BLOWN));
    free(j->squares); free(j->parts); free(j->world); free(j->dynamic);
    memset(j, 0, sizeof *j);
}
void ground_forget(void) { for (int i = 0; i < NJOB && g_arrays[0].bytes; i++) job_forget(&g_job[i]); }
static void upload(const char *b) {              // the end of the game's own function, which a worker may not do
    g_bind(3553, *(const unsigned *)(const void *)(b + TEXTURE));
    g_picture(3553, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, *(const void *const *)(const void *)(b + PIXELS));
    g_bind(3553, 0);
}
// The squares three deep around the block and the block itself, each at the place where it is in its own block.
static bool job_start(Job *j, void *self, void *cmd, char *b, void *world, int water, int slow, void *map, void *sky, int x, int y, const Squares *seen) {
    const int w = *(const int *)(const void *)((const char *)world + g_width);
    const Part *const parts = *(Part **)(void *)((char *)world + g_parts);
    void *const dynamic = *(void **)(void *)((char *)world + g_dynamic);
    if (!parts[y * w + x].pad[0]) g_why[3]++;
    if (!seen->of[4] || !nothing() || w < 4 || !dynamic || !parts[y * w + x].pad[0]) return false;           // pad[0]: what stands there is loaded
    if (!job_memory(j, world, w)) { LOGW("ground", "no memory for building aside"); ground_forget(); g_workers = -1; return false; }
    int n = 0;
    const char *const own = *(char *const *)(const void *)(parts[y * w + x].ground + 8);
    for (int i = 0; i < 1024; i++) if (own[i * 64 + 3] == BENCH) {
        void *bench = n < NBENCH ? g_bench_at(dynamic, SEL("workbenchAtPos:"), x * 32 + (i & 31), y * 32 + (i >> 5)) : NULL;
        if (n == NBENCH) break;
        if (bench) j->bench[n++] = (Bench){ x * 32 + (i & 31), y * 32 + (i >> 5), SEND(bench, "retain") };
    }
    j->nbench = n;
    memcpy(j->world, world, g_world_size);
    memcpy(j->dynamic, dynamic, g_dynamic_size);
    *(void **)(void *)(j->world + g_parts) = j->parts;
    *(void **)(void *)(j->world + g_dynamic) = j->dynamic;
    if (j->picture) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if ((unsigned)(j->y + dy) < 32) memset(&j->parts[(j->y + dy) * w + ((j->x + dx) % w + w) % w], 0, sizeof(Part));
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        if ((unsigned)(y + dy) >= 32) continue;
        const int at = (y + dy) * w + ((x + dx) % w + w) % w, k = (dy + 1) * 3 + dx + 1;
        if (!parts[at].ground) { j->parts[at].a = parts[at].a; continue; }                     // not loaded; a: and there is none on the card either
        const char *from = *(char *const *)(const void *)(parts[at].ground + 8);
        char *to = j->squares + k * 65536;
        const int first = dy < 0 ? 29 : 0, rows = dy ? 3 : 32;
        if (!dx) memcpy(to + first * 2048, from + first * 2048, (size_t)rows * 2048);
        else for (int r = first; r < first + rows; r++) memcpy(to + r * 2048 + (dx < 0 ? 29 * 64 : 0), from + r * 2048 + (dx < 0 ? 29 * 64 : 0), 3 * 64);
        j->parts[at] = parts[at];
        j->parts[at].ground = j->ground[k]; j->parts[at].drawn = NULL;
        memcpy(j->ground[k], parts[at].ground, 16);
        *(char **)(void *)(j->ground[k] + 8) = to;
    }
    memcpy(j->block, b, 8);
    memcpy(*(char **)(void *)(j->block + PIXELS), *(char **)(void *)(b + PIXELS), 64 * 64 * 4);                                  // not every one of them is written
    memcpy(j->block + CHANGED, b + CHANGED, 16);           // the flags, the countdown and the pictures of the short part
    b[CHANGED] = b[LIGHT] = b[TURN] = 0; *(int *)(void *)(b + SOON) = 0;
    j->lacks = false;
    j->b = b; j->x = x; j->y = y; j->seen = *seen; j->picture = still_now() | 1;
    j->self = self; j->cmd = cmd; j->water = water; j->slow = slow; j->map = map; j->sky = sky; j->result = NULL;
    pthread_mutex_lock(&g_m);
    j->state = WAITING;
    pthread_cond_signal(&g_more);
    pthread_mutex_unlock(&g_m);
    return true;
}
static void *job_fetch(Job *j, char *b) {        // the block gets what was built; returns the picture for the map
    for (int i = 0; i < NARRAYS; i++) {
        const int n = COUNT(j->block, i);
        const size_t bytes = (size_t)n * g_arrays[i].bytes;
        if (n == COUNT(b, i) && !memcmp(ARRAY(b, i), ARRAY(j->block, i), bytes)) continue;
        COUNT(b, i) = n;
        memcpy(ARRAY(b, i), ARRAY(j->block, i), bytes);
        still_changed_array(b, g_arrays[i].array);
    }
    char *pixels = *(char **)(void *)(b + PIXELS), *made = *(char **)(void *)(j->block + PIXELS);
    if (memcmp(pixels, made, 64 * 64 * 4)) { memcpy(pixels, made, 64 * 64 * 4); upload(b); }
    char blown[12];
    memcpy(blown, b + BLOWN, 12); memcpy(b + BLOWN, j->block + BLOWN, 12); memcpy(j->block + BLOWN, blown, 12);
    memcpy(b + OLD_WATER, j->block + OLD_WATER, 8);
    void *r = j->result;
    j->result = NULL;
    job_free(j);
    return r;
}
// Bench, BH_ASIDE=1: the game builds the block too, when the copy is made, and what comes out aside must be the same.
static int bench_aside(void) { static int on = -1; if (on < 0) on = plat_is_bench() && getenv("BH_ASIDE") != NULL; return on; }
static void bench_compare(const Job *j, const char *b) {
    static int times, wrong, benches;
    int bad = 0;
    for (int i = 0; i < NARRAYS; i++) if (COUNT(b, i) != COUNT(j->block, i) || memcmp(ARRAY(b, i), ARRAY(j->block, i), (size_t)COUNT(b, i) * g_arrays[i].bytes)) { if (!bad++) printf("   block %d,%d: array %d differs, %d and %d squares\n", j->x, j->y, i, COUNT(b, i), COUNT(j->block, i)); }
    if (memcmp(*(char *const *)(const void *)(b + PIXELS), *(char *const *)(const void *)(j->block + PIXELS), 64 * 64 * 4)) { bad++; printf("   block %d,%d: the light's picture differs\n", j->x, j->y); }
    const int *v = (const int *)(const void *)(b + BLOWN), *u = (const int *)(const void *)(j->block + BLOWN);
    if (v[1] - v[0] != u[1] - u[0] || *(const int *)(const void *)(j->block + CHANGED) & 0xffffff || memcmp(b + OLD_WATER, j->block + OLD_WATER, 8)) { bad++; printf("   block %d,%d: %d and %d things blow about; flags %08x %08x\n", j->x, j->y, (v[1] - v[0]) / 28, (u[1] - u[0]) / 28, *(const unsigned *)(const void *)(b + CHANGED), *(const unsigned *)(const void *)(j->block + CHANGED)); }
    times++; wrong += bad != 0; benches += j->nbench;
    if (bad || times % 20 == 0) printf("BH_ASIDE: %d built aside, %d of them wrong; %d benches\n", times, wrong, benches);
}
// A block the game takes into its list before it can be seen: its range is four squares wider than the screen on every side. That is time enough to have
// it built aside, instead of in the middle of a picture (50 to 60 ms for a full one). When it comes into view before it is ready, the picture waits for it, as
// it always did. The parts around it have to be there: one is loaded in a picture, if ahead.c has not done it.
#define NEAR 1.5f                                // squares outside the screen that count as in view: what stands in front looks larger
static int g_at = -1, g_window;                  // fields of World: where the view is, and how large
static unsigned g_early, g_waited, g_early_loads;
static bool out_of_view(void *world, int x, int y) {
    const float *size = *(const float *const *)(const void *)((const char *)world + g_window), *t = (const float *)(const void *)((const char *)world + g_at);
    if (!size || !g_zoom) return false;
    const double pinch = *(const double *)(const void *)((const char *)world + g_zoom);
    const float zoom = pinch < 0.5 ? 0.5f : pinch > 3 ? 3 : (float)pinch, wide = 32.0f * (float)*(const int *)(const void *)((const char *)world + g_width);
    const float dx = remainderf((float)x * 32 + 16 - t[0], wide), dy = (float)y * 32 + 16 - t[1];
    return fabsf(dx) - 16 > size[0] * 0.0125f * zoom + NEAR || fabsf(dy) - 16 > size[1] * 0.0125f * zoom + NEAR;
}
static bool nothing_in(const char *b) { for (int i = 0; i < NARRAYS; i++) if (COUNT(b, i)) return false; return true; }
static int around_loaded(void *world, int x, int y) {                     // 0: one of them is now, and the block has to wait; -1: it cannot be
    static unsigned at;
    static const Part *before;
    const int w = *(const int *)(const void *)((const char *)world + g_width);
    Part *const parts = *(Part **)(void *)((char *)world + g_parts);
    for (int i = 0; i < 9; i++) {
        const int dx = (i + 4) % 9 % 3 - 1, dy = (i + 4) % 9 / 3 - 1, px = ((x + dx) % w + w) % w;                                 // itself first
        if ((unsigned)(y + dy) >= 32) continue;
        Part *p = &parts[(y + dy) * w + px];
        if (p->ground ? i || p->pad[0] : p->a != 0) continue;
        if (at == still_now()) return 0;
        if (p == before && p->ground) return -1; // what stands on it did not come
        if (p == before && still_now() - at < 3) continue;                 // there is none
        before = p;
        at = still_now();
        g_early_loads++;
        ahead_load(world, p, px, y + dy);
        return 0;
    }
    return 1;
}
static void *rebuild(void *self, void *cmd, char *b, void *world, int water, int slow, void *map, void *sky) {
    static uint32_t last;                        // when a block was last built
    static const char *next;                     // the block that has waited longest for a free worker
    static unsigned next_at, map_picture, map_us;
    const uint32_t now = (uint32_t)plat_ms();
    const int soon = *(int *)(void *)(b + SOON);
    bool same, busy = false;
    Seen *s = seen_block(b, now, &same);
    void *ready = NULL;
    Job *idle = NULL;
    static int as_before = -1;                   // the bench, BH_FRESH=1
    if (as_before < 0) as_before = plat_is_bench() && getenv("BH_FRESH") != NULL;
    if (s->drawn && b[CHANGED] && nothing_in(b)) s->drawn = false;          // made anew at the place of an old one
    const bool early = !s->drawn && !as_before && g_at >= 0 && g_workers > 0 && g_painted && out_of_view(world, s->x, s->y);
    if (!s->drawn && !early) for (int i = 0; i < NJOB; i++) if (job_state(&g_job[i]) != FREE && g_job[i].b == b) {                           // it is wanted now
        pthread_mutex_lock(&g_m);
        while (g_job[i].state == WORKING) pthread_cond_wait(&g_less, &g_m);
        const bool begun = g_job[i].state == DONE;
        pthread_mutex_unlock(&g_m);
        g_waited += begun;
        if (!begun) { job_free(&g_job[i]); s->again = true; }
    }
    for (int i = 0; i < NJOB; i++) {
        Job *j = &g_job[i];
        int state = job_state(j);
        if (state != FREE && j->b == b && (j->x != s->x || j->y != s->y)) { job_free(j); state = FREE; }                                          // it has been given another place
        if (state == DONE && j->b == b) {
            if (j->lacks) { g_why[2]++; s->again = s->here = true; job_free(j); idle = j; continue; }
            if (bench_aside()) bench_compare(j, b);
            g_built_us += j->us;
            const bool first = !s->drawn;
            s->squares = j->seen; s->moving.known = false; s->drawn = true;
            ready = job_fetch(j, b);
            if (first) { upload(b); still_changed(b); }
            state = FREE;
        } else if (state == DONE && still_now() - j->picture > 30) {                                                                            // out of sight: once more when it is back
            for (Seen *o = seen_all(); o < seen_all() + 64; o++) if (o->block == j->b) o->again = true;
            job_free(j);
            state = FREE;
        }
        busy = busy || (state != FREE && j->b == b);
        if (state == FREE) idle = j;
    }
    const bool map_shown = !g_zoom || *(const double *)(const void *)((const char *)world + g_zoom) > 3.2;
    const bool moves = *(int *)(void *)(b + OLD_WATER) != water || *(int *)(void *)(b + OLD_SLOW) != slow;
    if (same && !busy && now - s->stood >= STAND_MS) {
        s->stood = now;
        if (standing(world, s->x, s->y) != s->stand) s->again = true;
    }
    bool must = b[CHANGED] || soon == 1 || soon == 2 || s->again, build = false;
    Squares sum;
    bool summed = false;
    if (!must && !busy && !soon && !b[LIGHT] && !s->pictured && now - s->asked > 1500 && now - last > APART_MS) {
        s->asked = now;
        *(int *)(void *)(b + SOON) = 1;          // "in one picture from now", which is this one
        must = true;
        g_map_asked++;
    }
    if (early && !map_shown && !s->here && !s->drawn) {
        const int all = busy || !idle ? 0 : around_loaded(world, s->x, s->y);
        if (!all) return ready;
        if (all < 0) s->here = true;
        if (!same) for (int i = 0; i < NARRAYS; i++) if (COUNT(b, i)) { COUNT(b, i) = 0; still_changed_array(b, g_arrays[i].array); }        // it was another block
        b[CHANGED] = 1;
        sum = squares_now(world, s->x, s->y);
        char flags[16];
        memcpy(flags, b + CHANGED, 16);
        if (!s->here && job_start(idle, self, cmd, b, world, water, slow, map, sky, s->x, s->y, &sum)) {
            s->stand = standing(world, s->x, s->y);
            s->built = s->looked = last = now; s->again = false;
            g_built++; g_aside++; g_early++;
            if (bench_aside()) { memcpy(b + CHANGED, flags, 16); free(build_block(self, cmd, b, world, water, slow, map, sky)); still_changed(b); }
            return ready;
        }
    }
    const bool aside = g_workers > 0 && !map_shown && same && s->drawn && g_painted && !s->here;
    if (aside && next && next != b && still_now() - next_at < 3) idle = NULL;                  // another one goes first
    if (busy) build = false;
    else if (must || map_shown || !same || !g_painted) build = must || b[LIGHT] || b[TURN];
    else if (b[LIGHT] || (b[TURN] && now - s->looked >= TURN_MS && now - last >= APART_MS)) {
        s->looked = now;
        sum = squares_now(world, s->x, s->y); summed = true;
        build = different(&sum, &s->squares) || now - s->built > SEASON_MS;
        if (!build) { b[LIGHT] = 0; g_spared++; bench_ground(self, cmd, b, world, map, sky); }
    }
    if (build && map_shown && !(plat_is_bench() && getenv("BH_OLD_MAP"))) {
        const bool hidden = g_zoom && *(const double *)(const void *)((const char *)world + g_zoom) > 6;              // behind the map nobody sees a block that is not built yet
        if (still_now() != map_picture) { map_picture = still_now(); map_us = 0; }
        static int most;
        if (!most) { const char *e = plat_is_bench() ? getenv("BH_MAP_US") : NULL; most = e ? atoi(e) : MAP_US; }
        if ((int)map_us > most && (hidden || (!must && same && s->drawn))) {   // its marks stay, so its turn comes
            if (same && s->drawn) build = false; else return ready;
        }
    }
    if (build && !summed) sum = squares_now(world, s->x, s->y);
    if (build && !aside) g_why[map_shown ? 0 : 1]++;
    if (build && aside && sum.of[4]) {
        char flags[16];
        if (s->again) b[CHANGED] = 1;
        memcpy(flags, b + CHANGED, 16);
        if (!idle) {                             // both workers are busy
            if (!next || still_now() - next_at >= 3 || next == b) { next = b; next_at = still_now(); }
            build = false;
        } else if (job_start(idle, self, cmd, b, world, water, slow, map, sky, s->x, s->y, &sum)) {
            if (next == b) next = NULL;
            s->stand = standing(world, s->x, s->y);
            s->built = s->looked = last = now; s->again = false;
            g_built++; g_aside++;
            if (bench_aside()) { memcpy(b + CHANGED, flags, 16); free(build_block(self, cmd, b, world, water, slow, map, sky)); still_changed(b); }
            if (ready) { g_map_blocks++; s->pictured = true; }
            return ready;
        }
    }
    if (!build && g_painted) {                   // only the short part
        if (soon > 1) *(int *)(void *)(b + SOON) = soon - 1;
        if (!(busy && bench_aside()) && moves && !bench_turns(self, cmd, b, world, water, slow, map, sky, &s->moving)) take_turns(&s->moving, b, water, slow);
        if (ready) { g_map_blocks++; s->pictured = true; }
        return ready;
    }
    if (build) {
        if (s->again) { b[CHANGED] = 1; s->again = false; }
        s->here = false;
        s->squares = sum;
        s->stand = standing(world, s->x, s->y);
        s->built = last = now; s->looked = now; s->moving.known = false; s->drawn = true;
        g_built++;
    }
    still_check_block(b, "before the rebuild call");                       // this only does something on the bench
    uint64_t t = plat_us();
    void *r = build_block(self, cmd, b, world, water, slow, map, sky);
    if (build && g_picture) upload(b);
    if (build) { const unsigned us = (unsigned)(plat_us() - t); g_built_us += us; if (map_shown) map_us += us; took(STOP_GROUND, t); }
    if (r) { free(ready); ready = r; }
    if (ready) { g_map_blocks++; s->pictured = true; }
    if (build || moves) still_changed(b);
    return ready;
}
GroundUse ground_use(void) { GroundUse u = { g_built, g_aside, g_spared, g_built_us, { g_why[0], g_why[1], g_why[2], g_why[3] }, g_early, g_waited, __atomic_exchange_n(&g_dark_was, 0, __ATOMIC_RELAXED), __atomic_exchange_n(&g_dark_is, 0, __ATOMIC_RELAXED) }; g_early = g_waited = 0; g_built = g_aside = g_spared = g_built_us = 0; memset(g_why, 0, sizeof g_why); return u; }

// The other arrays of a block: chests, benches, plants, lamps and so on, each in a function of its own.
static const uint32_t g_makers[6] = { 0x8fe4a4, 0x8fec40, 0x8ff3dc, 0x8ff8bc, 0x9007c0, 0x900ca0 };            // -[DynamicWorld reload...ForMacroTile:]
static void (*g_make[6])(void *, void *, Part *);
static const uint16_t g_makes[6] = { 0x190, 0x1dc, 0x1b0, 0, 0x1c4, 0x1d0 };                                    // the array each of them makes; not 0x1a4: flames and doors change that one while they are drawn
#define MAKER(n) static void make_##n(void *self, void *cmd, Part *p) { g_make[n](self, cmd, p); if (p && p->drawn && g_makes[n]) still_maybe_changed_array(p->drawn, g_makes[n]); }
MAKER(0) MAKER(1) MAKER(2) MAKER(3) MAKER(4)
static void make_5(void *self, void *cmd, Part *p) {                       // the glow of lamps
    g_make[5](self, cmd, p);
    if (!p || !p->drawn) return;
    glow_trim(*(float **)(void *)(p->drawn + g_makes[5]), *(int *)(void *)(p->drawn + g_makes[5] + 4));
    still_maybe_changed_array(p->drawn, g_makes[5]);
}
// Every picture the game looks through its whole map for parts that nobody needs any more. Every eighth is enough.
#define TIDY_UP 0x5c6ef8                         // -[World decommissionOldBlocks]
#define TIDY_FIRST 0xe92d4df0u
static void (*g_tidy)(void *, void *);
static void tidy(void *self, void *cmd) { static unsigned n; if ((++n & 7) == 0) g_tidy(self, cmd); }


static void aside_setup(uintptr_t app) {
    static const uint32_t end[2] = { 0xea000018u, 0 };                      // b +0x68: past the three calls that hand the light's picture to the graphics
    static const char *const names[2] = { "__wrap_glBindTexture", "__wrap_glTexImage2D" };
    *(void **)&g_bind = so_symbol_any(names[0]); *(void **)&g_picture = so_symbol_any(names[1]);
    *(void **)&g_size = so_symbol_any("class_getInstanceSize");
    const int *dynamic = objc_field("World", "dynamicWorld");
    const bool known = *(const uint32_t *)(app + 0xa2f118) == 0xe3000de1u && *(const uint32_t *)(app + 0xa2f180) == 0xe3000000u;                // movw r0, #0xde1 (GL_TEXTURE_2D); movw r0, #0
    if (!g_bind || !g_picture || !g_size || !dynamic || !g_painted || !known) { g_picture = NULL; LOGW("ground", "nothing is built aside"); return; }
    const int *at = objc_field("World", "roundedTranslation"), *window = objc_field("World", "windowInfo");
    if (at && window) { g_window = *window; g_at = *at; }
    g_dynamic = *dynamic;
    plat_code_write((void *)(app + 0xa2f118), end, 4);
    plat_flush_code((void *)(app + 0xa2f118), 4);
    *(void **)&g_bench_at = so_hook_arm_keep(app + 0x8efe3c, (void *)bench_at);
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    for (int i = 0; i < NJOB; i++) if (!pthread_create(&t, &a, worker, NULL)) g_workers++;
    pthread_attr_destroy(&a);
    if (!g_workers) g_workers = -1;
}
void ground_setup(uintptr_t app, int width, int parts, int zoom) {
    g_width = width; g_parts = parts; g_zoom = zoom;
    static const uint32_t turns[3] = { 0xe51b0160u, 0xe5900184u, 0xe280002eu };              // ldr r0, [fp, #-352]; ldr r0, [r0, #0x184]; add r0, r0, #46: the short part is the one known
    if (!memcmp((const void *)(app + 0xa2f6a0), turns, sizeof turns)) g_painted = (int (*)(int))so_symbol_any("_Z25paintedIndexForImageIndexi");
    if (*(const uint32_t *)(app + REBUILD) == 0xe92d4df0u && *(const uint32_t *)(app + REBUILD + 4) == 0xe28db018u) g_rebuild = (void *(*)(void *, void *, char *, void *, int, int, void *, void *))so_hook_arm_keep(app + REBUILD, (void *)rebuild);
    else LOGW("ground", "the ground is built as often as before");
    set_arrays();
    if (g_rebuild) aside_setup(app);
    void (*const make[6])(void *, void *, Part *) = { make_0, make_1, make_2, make_3, make_4, make_5 };
    for (int i = 0; i < 6; i++) {
        if ((*(const uint32_t *)(app + g_makers[i]) & 0xffff4800u) != 0xe92d4800u) { LOGW("ground", "not the code expected at %#x", g_makers[i]); continue; }
        g_make[i] = (void (*)(void *, void *, Part *))so_hook_arm_keep(app + g_makers[i], (void *)make[i]);
    }
    if (*(const uint32_t *)(app + TIDY_UP) == TIDY_FIRST) g_tidy = (void (*)(void *, void *))so_hook_arm_keep(app + TIDY_UP, (void *)tidy);
}
