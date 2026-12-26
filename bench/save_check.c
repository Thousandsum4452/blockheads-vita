// Bench only: is a save complete? BH_SAVES=1: right before the game ends the transaction of a save, everything that is in memory is compared
// with what the database holds then: the squares of every loaded piece of the world, and all things in it, which the game writes once more
// for this (into our hands, not into the database). What differs is counted with the field it is in: things that change all the time without
// being marked (the game saves those late as well) are expected, and must be the same with and without saving ahead (BH_NOAHEAD=1).
// BH_COMMITS=1: after each save the whole database as it is in memory then goes to data/commits; tests/kill.sh compares that with what a hard
// stop left on the card.
#include "../src/android/bionic.h"
#include "../src/core/log.h"
#include "../src/game/objc.h"
#include "../src/loader/so_loader.h"
#include "../src/platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define FINISH 0x5d8da4                          // -[World finishBulkDatabaseUpdate]
#define SETDATA 0x77fa04                         // -[Database setData:forKey:]
typedef struct { int x, y; } Piece;
typedef struct { Piece *first, *end, *room; } Pieces;
static void *(*g_finish)(void *, void *), *(*g_set)(void *, void *, void *, void *);
static bool g_hands;                             // what is written now is only compared
static struct { char name[64]; unsigned n; } g_seen[400];
static int g_nseen;
extern unsigned long g_swaps;
static unsigned g_lists, g_other, g_none;
static int g_kind, g_pages_at = 9;
static char g_key[64];
static void note(const char *what) {
    char s[64];
    snprintf(s, sizeof s, "%d:%s", g_kind, what);
    for (int i = 0; i < g_nseen; i++) if (!strcmp(g_seen[i].name, s)) { g_seen[i].n++; return; }
    if (g_nseen < 400) { snprintf(g_seen[g_nseen].name, 64, "%s", s); g_seen[g_nseen++].n = 1; }
}
static void *class(const char *n) { return ((void *(*)(const char *))so_symbol_any("objc_getClass"))(n); }
static bool is(void *o, const char *cls) { return o && YES(o, "isKindOfClass:", class(cls)); }
static void differ(void *a, void *b, const char *name, int depth) {
    if (a == b || (a && b && YES(a, "isEqual:", b))) return;
    char s[64];
    if (is(a, "NSDictionary") && is(b, "NSDictionary") && depth < 4) {
        void *keys = SEND(a, "allKeys");
        for (int i = 0, n = count_of(keys); i < n; i++) { void *k = item_at(keys, i); differ(SEND(a, "objectForKey:", k), SEND(b, "objectForKey:", k), text_of(k, s, sizeof s), depth + 1); }
        if (count_of(keys) != count_of(SEND(b, "allKeys"))) note("OTHER KEYS");
        return;
    }
    if (is(a, "NSArray") && is(b, "NSArray") && depth < 4) {
        if (count_of(a) != count_of(b)) { char t[64]; snprintf(t, sizeof t, "NOT AS MANY %s", name); note(t); return; }
        for (int i = 0, n = count_of(a); i < n; i++) differ(item_at(a, i), item_at(b, i), name, depth + 1);
        return;
    }
    note(name);
    if (!strcmp(name, "uniqueID")) { char u[64], v[64]; printf("BH_SAVES: kind %d at %s: number %s in memory, %s saved\n", g_kind, g_key, text_of(SEND(a, "description"), u, sizeof u), b ? text_of(SEND(b, "description"), v, sizeof v) : "none"); }
}
// BH_MARKS="KIND,X,Y": when that kind of thing in that piece is marked as changed, and when its list is written.
static int g_mk = -1, g_mx, g_my;
static void *(*g_mark)(void *, void *, int, int, int);
static void *mark(void *self, void *cmd, int x, int y, int kind) {
    if (kind == g_mk && (x >> 5) == g_mx && (y >> 5) == g_my) printf("MARKED: picture %lu: kind %d at %d,%d by %p\n", g_swaps, kind, x, y, (void *)((char *)__builtin_return_address(0) - so_module_at((uintptr_t)__builtin_return_address(0))->base));
    return g_mark(self, cmd, x, y, kind);
}
static void wrote(void *key, void *data) {
    char k[64], want[64];
    snprintf(want, sizeof want, "%d_%d/%d", g_mx, g_my, g_mk);
    if (strcmp(text_of(key, k, sizeof k), want)) return;
    void *(*read)(void *, void *, unsigned long, long *, void *) = (void *(*)(void *, void *, unsigned long, long *, void *))so_symbol_any("CFPropertyListCreateWithData");
    void *all = SEND(read(NULL, data, 0, NULL, NULL), "objectForKey:", objc_text("dynamicObjects"));
    printf("WRITTEN: picture %lu: %s:", g_swaps, want);
    for (int i = 0, n = count_of(all); i < n; i++) printf(" %s", text_of(SEND(SEND(item_at(all, i), "objectForKey:", objc_text("uniqueID")), "description"), k, sizeof k));
    printf("\n");
}
static void release(void *o) { static void (*let_go)(void *); if (!let_go) *(void **)&let_go = so_symbol_any("CFRelease"); if (o) let_go(o); }
static void *set_data(void *self, void *cmd, void *data, void *key) {
    if (!g_hands) { if (g_mk >= 0) wrote(key, data); return g_set(self, cmd, data, key); }
    void *(*read)(void *, void *, unsigned long, long *, void *) = (void *(*)(void *, void *, unsigned long, long *, void *))so_symbol_any("CFPropertyListCreateWithData");
    void *was = SEND(self, "dataForKey:", key);
    g_lists++;
    if (was && YES(was, "isEqual:", data)) return (void *)1;
    void *now = read(NULL, data, 0, NULL, NULL), *old = was ? read(NULL, was, 0, NULL, NULL) : NULL;
    if (!old) { if (count_of(SEND(now, "objectForKey:", objc_text("dynamicObjects")))) { g_none++; note("NEVER SAVED"); } release(now); return (void *)1; }
    g_other++;
    text_of(key, g_key, sizeof g_key);
    differ(now, old, "?", 0);
    release(now); release(old);
    return (void *)1;
}
static bool waits(const char *d, const int *list, int x, int y) { const Pieces *l = (const Pieces *)(const void *)(d + *list); for (const Piece *p = l->first; p < l->end; p++) if (p->x == x && p->y == y) return true; return false; }
static void check(void *world) {
    void *(*at)(int, int, void *, void *) = (void *(*)(int, int, void *, void *))so_symbol_any("_Z23macroTileAtMacroPostioniiP9MacroTileP5World");
    const int wide = AT(int, world, objc_field("World", "worldWidthMacro"));
    char *d = AT(char *, world, objc_field("World", "dynamicWorld"));
    void *blocks = AT(void *, world, objc_field("World", "blockDatabase"));
    const int *l1 = objc_field("DynamicWorld", "worldChangedDontSendMacroPositions"), *l2 = objc_field("DynamicWorld", "worldChangedSendUnreliablyMacroPositions"), *l3 = objc_field("DynamicWorld", "snowChangedMacroPositions"),
              *l4 = objc_field("DynamicWorld", "worldChangedMacroPositions"), *lt = objc_field("DynamicWorld", "dynamicWorldChangedMacroPositions");
    unsigned pieces = 0, same = 0, waiting = 0, new_ones = 0, bad = 0, fields[64] = { 0 };
    g_nseen = 0; g_lists = g_other = g_none = 0;
    for (int k = 0; k < 65; k++) if (((Pieces *)(void *)(d + *lt))[k].first != ((Pieces *)(void *)(d + *lt))[k].end) { g_kind = k; note("STILL MARKED"); }
    for (int y = 0; y < 32; y++) for (int x = 0; x < wide; x++) {
        void **m = at(x, y, AT(void *, world, objc_field("World", "macroTiles")), world);
        const uint8_t *b = m ? m[1] : NULL, *t = b ? *(const uint8_t *const *)(b + 8) : NULL;
        if (!t) continue;
        char key[40];
        snprintf(key, sizeof key, "%d_%d", x, y);
        void *k = SEND(class("NSString"), "stringWithUTF8String:", key), *data = SEND(blocks, "dataForKey:", k), *whole = data ? SEND(data, "gzipInflate") : NULL;
        pieces++;
        if (!whole) new_ones++;
        else {
            const uint8_t *w = SEND(whole, "bytes");
            unsigned n = 0;
            for (int i = 0; i < 65536; i++) if (w[i] != t[i]) { n++; }
            if (!n) same++;
            else if (waits(d, l1, x, y) || waits(d, l2, x, y) || waits(d, l3, x, y)) waiting++;
            else { bad++; for (int i = 0; i < 65536; i++) if (w[i] != t[i]) { fields[i & 63]++; if (!(i & 63)) printf("BH_SAVES: picture %lu: square %d,%d is %d on %d, saved as %d on %d\n", g_swaps, x * 32 + (i >> 6) % 32, y * 32 + (i >> 6) / 32, t[i], t[i + 1], w[i], w[i + 1]); } if (waits(d, l4, x, y)) note("STILL MARKED"); }
        }
        if (!*((const uint8_t *)m + 2)) continue;
        g_hands = true;
        for (g_kind = 0; g_kind < 65; g_kind++) if (g_kind != 24 && g_kind != 22 && g_kind != 29) SEND(d, "saveDynamicObjectsForMacroTile:objectType:xPos:yPos:", m, g_kind, x, y);
        g_hands = false;
    }
    printf("BH_SAVES: %u pieces: %u the same, %u wait in the list for light and snow, %u never saved, %u DIFFERENT;", pieces, same, waiting, new_ones, bad);
    for (int i = 0; i < 64; i++) if (fields[i]) printf(" byte %d: %u", i, fields[i]);
    printf("; %u lists of things, %u different, %u never saved:", g_lists, g_other, g_none);
    for (int i = 0; i < g_nseen; i++) printf(" %s=%u", g_seen[i].name, g_seen[i].n);
    printf("\n");
}
// BH_PAGES=1: what the open transaction holds in memory when it ends (LMDB keeps every page it will write until then), and the heap meanwhile.
static void pages(void *world) {
    extern size_t g_heap_low, g_heap_high;
    void *txn = AT(void *, AT(void *, world, objc_field("World", "databaseEnvironment")), objc_field("DatabaseEnvironment", "bulkTransaction"));
    if (!txn) return;
    const uint32_t *list = ((const uint32_t *const *)txn)[g_pages_at];      // MDB_txn.mt_u.dirty_list: a number, then pairs of page number and address
    unsigned n = list[0], all = 0, large = 0;
    for (unsigned i = 1; i <= n; i++) {
        const uint8_t *p = (const uint8_t *)(uintptr_t)list[i * 2 + 1];
        const uint32_t many = *(const uint16_t *)(const void *)(p + 6) & 4 ? *(const uint32_t *)(const void *)(p + 8) : 1;               // P_OVERFLOW
        if (*(const uint32_t *)(const void *)p != list[i * 2]) { printf("BH_PAGES: not the list expected\n"); return; }
        all += many; large += many > 1;
    }
    printf("BH_PAGES: picture %lu: the transaction holds %u pages, %u KB (%u large pieces); the heap went from %u to %u KB since the last save\n", g_swaps, all, all * 4, large, (unsigned)(g_heap_low >> 10), (unsigned)(g_heap_high >> 10));
    g_heap_low = ~(size_t)0; g_heap_high = 0;
}
static void *finish(void *self, void *cmd) {
    void *(*push)(void) = (void *(*)(void))so_symbol_any("objc_autoreleasePoolPush"), (*pop)(void *) = (void (*)(void *))so_symbol_any("objc_autoreleasePoolPop");
    const bool ready = AT(char, self, objc_field("World", "loadComplete")) != 0;
    if (ready && getenv("BH_PAGES")) pages(self);
    if (ready && getenv("BH_SAVES")) { void *pool = push(); check(self); pop(pool); }
    void *r = g_finish(self, cmd);
    if (ready && getenv("BH_COMMITS")) {
        extern int bionic_maps_dump(const char *dir, int n);
        static int n;
        char dir[300];
        snprintf(dir, sizeof dir, "%s/commits", plat_data_dir());
        mkdir(dir, 0777);
        printf("BH_COMMITS: save %d, %d databases\n", n, bionic_maps_dump(dir, n % 16)); n++;
    }
    return r;
}
void save_check(void) {
    if (!getenv("BH_SAVES") && !getenv("BH_COMMITS") && !getenv("BH_PAGES")) return;
    uintptr_t app = 0;
    for (const SoModule *m = so_modules(); m; m = m->next) if (!strcmp(m->name, "libApplication.so")) app = m->base;
    *(void **)&g_finish = so_hook_arm_keep(app + FINISH, (void *)finish);
    if (getenv("BH_MARKS") && sscanf(getenv("BH_MARKS"), "%d,%d,%d", &g_mk, &g_mx, &g_my) == 3) *(void **)&g_mark = so_hook_arm_keep(app + 0x8e1390, (void *)mark);
    if (getenv("BH_SAVES")) *(void **)&g_set = so_hook_arm_keep(app + SETDATA, (void *)set_data);
}
