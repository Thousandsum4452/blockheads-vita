// See shape.h. -[WorldTileLoader init...] fills six lists, a number for each column, in five loops. Everything they need is in the key: the
// world's own number for chance, its rules, how wide it is. So the answers go into a file, and the next time the loops are told that the world has
// no columns (their question for its width becomes "0") and the lists come from the file. The unexplored ground is made from these lists, so they
// have to be right: the file has a checksum, and whatever does not fit is worked out by the game as before.
#include "shape.h"
#include "objc.h"
#include "../../libs/libdeflate/libdeflate.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define INIT 0x849728
#define FIRST_INIT 0xe92d4df0u                   // its first instruction
static const uint32_t g_ask[5] = { 0x84b4bc, 0x84bd18, 0x84c758, 0x84e54c, 0x8532e4 };       // the five loops: "bl objc_msgSend", for the width
#define SEND_STUB 0x1c281c
#define NO_COLUMNS 0xe3a00000u                   // mov r0, #0
static uintptr_t g_app;
static uint32_t bl_at(uint32_t at) { return 0xeb000000u | (((SEND_STUB - at - 8) >> 2) & 0xffffffu); }

#define FIELDS(F) F(WorldTileLoader, randomSeed) F(WorldTileLoader, treePositions) F(WorldTileLoader, npcPositions) F(WorldTileLoader, plantPositions) \
    F(WorldTileLoader, dirtHeights) F(WorldTileLoader, rockHeights) F(WorldTileLoader, lakeHeights) F(WorldTileLoader, highestPoint) F(WorldTileLoader, bestStartPosition) \
    F(World, worldWidthMacro) F(World, customRules)
FIELDS(DECLARE_FIELD)

#define MAGIC 0x31504853u                        // "SHP1"
#define RULES 64
#define ID 32
typedef struct {                                 // no gaps in it: it is compared as bytes
    uint32_t magic, seed, wide, version;
    uint8_t rules[RULES];
    char id[ID];
    uint64_t chance;                             // where the row of chances stands before: the game always begins it with the seed
} Key;
typedef struct {
    Key key;
    uint32_t packed, sum;                        // of what follows, packed; and its checksum when it is unpacked
    Square highest;
    uint64_t chance;                             // where the row of chances stood afterwards
} Head;
_Static_assert(sizeof(Key) == 16 + RULES + ID + 8, "no gaps");
#define LISTS 6
static uint32_t length(uint32_t columns) { return columns * 4 * LISTS; }

uint64_t bionic_chance(const uint64_t *set);     // libc_string.c

static void path_of(char *p, size_t n, const char *id) { snprintf(p, n, "%s/app/shapes%s%s", plat_data_dir(), *id ? "/" : "", id); }
static uint8_t *wrap(const Head *h, const uint8_t *raw, uint32_t n, uint32_t *all) {           // the whole file
    struct libdeflate_compressor *c = libdeflate_alloc_compressor(1);
    const size_t most = c ? libdeflate_deflate_compress_bound(c, n) : 0;
    uint8_t *f = most ? malloc(sizeof *h + most) : NULL;
    if (f) {
        Head *to = (Head *)(void *)f;
        *to = *h;
        to->sum = libdeflate_crc32(0, raw, n);
        to->packed = (uint32_t)libdeflate_deflate_compress(c, raw, n, f + sizeof *h, most);
        *all = (uint32_t)sizeof *h + to->packed;
        if (!to->packed) { free(f); f = NULL; }
    }
    if (c) libdeflate_free_compressor(c);
    return f;
}

// ---- writing: on a thread, with what belongs to worlds that are gone taken away ---------------------------------------------------
typedef struct { uint8_t *raw; uint32_t n; Head head; } Job;
static void clean(void) {
    char p[400], q[700];
    path_of(p, sizeof p, "");
    DIR *dir = opendir(p);
    char gone[16][ID + 1];
    int n = 0;
    for (struct dirent *e; dir && n < 16 && (e = readdir(dir));) {
        if (strlen(e->d_name) != ID || strspn(e->d_name, "0123456789abcdef") != ID) continue;
        struct stat st;
        snprintf(q, sizeof q, "%s/app/files/Library/Application Support/saves/%s", plat_data_dir(), e->d_name);
        if (stat(q, &st) != 0) strcpy(gone[n++], e->d_name);
    }
    if (dir) closedir(dir);
    while (n--) { path_of(p, sizeof p, gone[n]); remove(p); }
}
static void *writer(void *arg) {
    Job *j = arg;
    char p[400], fresh[410], id[ID + 1] = "";
    uint32_t all = 0;
    plat_helper_thread("the shape of a world");
    path_of(p, sizeof p, "");
    mkdir(p, 0777);
    clean();
    memcpy(id, j->head.key.id, ID);
    path_of(p, sizeof p, id);
    snprintf(fresh, sizeof fresh, "%s.new", p);
    uint8_t *f = wrap(&j->head, j->raw, j->n, &all);
    FILE *to = f ? fopen(fresh, "wb") : NULL;
    bool ok = to && fwrite(f, 1, all, to) == all;
    if (to) ok = fclose(to) == 0 && ok;
    if (ok) { remove(p); ok = rename(fresh, p) == 0; }
    if (ok) LOGI("load", "the shape of this world is kept: %u KB", all >> 10); else { remove(fresh); LOGW("load", "the shape of this world could not be kept"); }
    free(f); free(j->raw); free(j);
    return NULL;
}

// ---- reading ------------------------------------------------------------------------------------------------------------------------
static uint8_t *read_it(const Key *key, uint32_t n, Head *h) {
    char p[400], id[ID + 1] = "";
    memcpy(id, key->id, ID);
    path_of(p, sizeof p, id);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    uint8_t *packed = NULL, *raw = NULL;
    bool ok = fread(h, 1, sizeof *h, f) == sizeof *h && !memcmp(&h->key, key, sizeof *key) && h->packed && h->packed <= n + 65536;
    if (ok) { packed = malloc(h->packed); raw = malloc(n); ok = packed && raw && fread(packed, 1, h->packed, f) == h->packed; }
    fclose(f);
    struct libdeflate_decompressor *d = ok ? libdeflate_alloc_decompressor() : NULL;
    size_t got = 0;
    ok = d && libdeflate_deflate_decompress(d, packed, h->packed, raw, n, &got) == LIBDEFLATE_SUCCESS && got == n && libdeflate_crc32(0, raw, n) == h->sum;
    if (d) libdeflate_free_decompressor(d);
    free(packed);
    if (!ok) { LOGI("load", "the shape that was kept does not fit; it is worked out again"); free(raw); raw = NULL; }
    return raw;
}

static void lists_of(void *self, int32_t *l[LISTS]) {
    l[0] = AT(int32_t *, self, WorldTileLoader_dirtHeights); l[1] = AT(int32_t *, self, WorldTileLoader_rockHeights); l[2] = AT(int32_t *, self, WorldTileLoader_lakeHeights);
    l[3] = AT(int32_t *, self, WorldTileLoader_treePositions); l[4] = AT(int32_t *, self, WorldTileLoader_npcPositions); l[5] = AT(int32_t *, self, WorldTileLoader_plantPositions);
}
static bool all_there(int32_t *const l[LISTS]) { for (int i = 0; i < LISTS; i++) if (!l[i]) return false; return true; }
static void columns(uint32_t with) {             // 0: the loops ask as they do
    for (int i = 0; i < 5; i++) {
        const uint32_t w = with ? with : bl_at(g_ask[i]);
        plat_code_write((void *)(g_app + g_ask[i]), &w, 4);
        plat_flush_code((void *)(g_app + g_ask[i]), 4);
    }
}

typedef void *(*Init)(void *, void *, void *, uint32_t, int, void *, int, void *);
static Init g_init;
static void *init(void *self, void *cmd, void *world, uint32_t seed, int is_new, void *save, int version, void *database) {
    static int check = -1;                       // the bench, BH_SHAPE=1: the game works it out all the same, and both are compared; 2: as before
    if (check < 0) check = plat_is_bench() && getenv("BH_SHAPE") ? atoi(getenv("BH_SHAPE")) : 0;
    Key key = { .magic = MAGIC, .seed = seed, .version = (uint32_t)version };
    char id[ID + 8];
    text_of(save, id, sizeof id);
    if ((char)is_new || !world || strlen(id) != ID || strspn(id, "0123456789abcdef") != ID || check == 2) return g_init(self, cmd, world, seed, is_new, save, version, database);
    memcpy(key.id, id, ID);
    key.wide = (uint32_t)AT(int, world, World_worldWidthMacro);
    memcpy(key.rules, (const char *)world + *World_customRules, RULES);
    if (key.wide < 1 || key.wide > 8192) return g_init(self, cmd, world, seed, is_new, save, version, database);
    const uint32_t wide = key.wide * 32, n = length(wide);
    const uint64_t t0 = plat_us();
    key.chance = bionic_chance(NULL);
    Head h;
    uint8_t *raw = read_it(&key, n, &h);
    const uint64_t t1 = plat_us();
    const bool use = raw && !check;
    if (use) columns(NO_COLUMNS);
    void *me = g_init(self, cmd, world, seed, is_new, save, version, database);
    if (use) columns(0);
    int32_t *l[LISTS] = { 0 };
    if (me) lists_of(me, l);
    if (!me || !all_there(l)) { free(raw); return me; }
    if (use) {
        const uint8_t *from = raw;
        for (int i = 0; i < LISTS; i++) { const uint32_t bytes = wide * 4; memcpy(l[i], from, bytes); from += bytes; }
        AT(Square, me, WorldTileLoader_highestPoint) = h.highest;
        bionic_chance(&h.chance);
        LOGI("load", "the shape of this world was kept: %u ms, of that %u to read it", (unsigned)((plat_us() - t0) / 1000), (unsigned)((t1 - t0) / 1000));
        free(raw);
        return me;
    }
    Job *j = calloc(1, sizeof *j);
    uint8_t *mine = j ? malloc(n) : NULL, *to = mine;
    for (int i = 0; mine && i < LISTS; i++) { const uint32_t bytes = wide * 4; memcpy(to, l[i], bytes); to += bytes; }
    if (check) {
        printf("BH_SHAPE: %u columns, seed %u, sum %08x, highest %d,%d, chance %llx -> %llx, %u ms\n", wide, seed, mine ? libdeflate_crc32(0, mine, n) : 0, AT(Square, me, WorldTileLoader_highestPoint).x,
               AT(Square, me, WorldTileLoader_highestPoint).y, (unsigned long long)key.chance, (unsigned long long)bionic_chance(NULL), (unsigned)((plat_us() - t1) / 1000));
        if (raw && mine) for (int i = 0; i < LISTS; i++) {
            const uint32_t at = wide * 4 * (uint32_t)i, bytes = wide;
            unsigned wrong = 0;
            for (uint32_t k = 0; k < bytes; k++) wrong += ((const uint32_t *)(const void *)(raw + at))[k] != ((const uint32_t *)(const void *)(mine + at))[k];
            printf("BH_SHAPE: list %d: %u of %u numbers differ\n", i, wrong, bytes);
        }
    }
    free(raw);
    if (!mine) { free(j); return me; }
    j->raw = mine; j->n = n;
    j->head = (Head){ .key = key, .highest = AT(Square, me, WorldTileLoader_highestPoint), .chance = bionic_chance(NULL) };
    pthread_t t;
    if (pthread_create(&t, NULL, writer, j) == 0) pthread_detach(t); else { free(mine); free(j); }
    return me;
}

void shape_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    bool ok = !missing && *(const uint32_t *)(app + INIT) == FIRST_INIT;
    for (int i = 0; i < 5; i++) ok = ok && *(const uint32_t *)(app + g_ask[i]) == bl_at(g_ask[i]);
    if (!ok) { LOGW("load", "not the code expected; the shape of a world is worked out each time"); return; }
    g_app = app;
    *(void **)&g_init = so_hook_arm_keep(app + INIT, (void *)init);
}
