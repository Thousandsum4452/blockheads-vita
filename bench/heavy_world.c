// Bench only: turns the open world into a late-game one, to measure speed and memory with. Everything is placed with the
// game's own functions, so the result is a normal save. BH_HEAVY=PICTURE starts it; one step per picture, on the game's thread.
#include "../src/core/log.h"
#include "../src/game/patches.h"
#include "../src/loader/so_loader.h"
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct { int x, y; } Pos;
static void *(*g_send)(void *, void *, ...);
static void (*g_send_pos)(Pos *, void *, void *);
static void *(*g_sel)(const char *), *(*g_class)(const char *), *(*g_tile)(int, int, void *, void *);
#define SEL(s) ({ static void *x_; x_ ? x_ : (x_ = g_sel(s)); })
#define SEND(o, s, ...) g_send((o), SEL(s), ##__VA_ARGS__)
static int iv(const char *n) { char s[160]; snprintf(s, sizeof s, "OBJC_IVAR_$_%s", n); const int *p = so_symbol_any(s); if (!p) { LOGE("heavy", "no field %s", n); exit(1); } return *p; }
static void *field(void *o, const char *n) { return *(void **)((char *)o + iv(n)); }

static void *g_world, *g_dyn;
static Pos g_home;
static int g_wide;                               // tiles around the world
#define FLOORS 12
#define HIGH 4
#define X0 (g_home.x + 5)
#define W 62
#define Y0 (g_home.y - 1 - 5 * HIGH)              // five floors under the ground, the rest above it

static int wrapx(int x) { return ((x % g_wide) + g_wide) % g_wide; }
static uint32_t rnd(void) { static uint32_t s = 20261223; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static void *tile(int x, int y) { return y < 1 || y > 1010 ? NULL : g_tile(wrapx(x), y, field(g_world, "World.macroTiles"), g_world); }
static void clear(int x, int y) { if (tile(x, y)) SEND(g_world, "removeTileAtWorldX:worldY:createContentsFreeblockCount:createForegroundContentsFreeblockCount:removeBlockhead:", wrapx(x), y, 0, 0, NULL); }
static void fill(int x, int y, int type) { void *t = tile(x, y); if (t) SEND(g_world, "fillTile:atPos:withType:", t, ((Pos){ wrapx(x), y }), type); }
static void *item(int type, int a, int b) { return SEND(SEND(g_class("InventoryItem"), "alloc"), "initWithType:dataA:dataB:subItems:dynamicObjectSaveDict:", type, a, b, NULL, NULL); }
static int count(void *a) { return a ? (int)(intptr_t)SEND(a, "count") : 0; }
static int g_placed[8];

static void *place(int type, int x, int y) {
    if (!tile(x, y)) return NULL;
    void *o = SEND(g_world, "placeInteractionObjectWithItem:atPos:saveDict:placedByClient:placedByBlockhead:placedByClientName:", item(type, 0, 0), ((Pos){ wrapx(x), y }), NULL, NULL, NULL, NULL);
    if (o) g_placed[0]++;
    return o;
}
static void bench(int type, int x, int y) { if (tile(x, y)) { SEND(g_world, "placeWorkbenchOfType:atPos:saveDict:placedByClient:placedByBlockhead:placedByClientName:", type, ((Pos){ wrapx(x), y }), NULL, NULL, NULL, NULL); g_placed[1]++; } }
static void fill_chest(void *chest, int seed) {  // full stacks and half ones, as in an old base
    static const int stuff[] = { 1024, 1048, 1049, 1027, 1029, 1035, 1037, 1053, 1063, 1026, 1042, 1066, 1067, 1068, 1069, 1070, 1045, 31, 32, 36, 51, 14, 35, 38, 65, 72, 92, 44, 55, 83, 120, 121, 184, 186, 178, 21, 22, 60, 77, 62, 71, 310, 316 };
    void *slots = SEND(chest, "inventoryItems");
    int n = count(slots);
    for (int i = 0; i < n; i++) {
        void *slot = SEND(slots, "objectAtIndex:", i);
        int t = stuff[(size_t)(seed * 7 + i * 3) % (sizeof stuff / sizeof stuff[0])];
        int full = i % 3 == 0 ? 99 : 20 + (int)(rnd() % 60);
        for (int k = count(slot); k < full; k++) SEND(slot, "addObject:", item(t, 0, 0));
        g_placed[2] += full;
    }
    SEND(chest, "contentsDidChange");
}
#define ADD(what, x, y, type) do { if (tile(x, y)) { SEND(g_dyn, what "AtPos:ofType:saveDict:placedByClient:", ((Pos){ wrapx(x), y }), type, NULL, NULL); g_placed[3]++; } } while (0)

static void load_around(int x, int y) { SEND(g_world, "fullyLoadIfNeededAroundPos:clientLightBlockIndex:forBlockhead:", ((Pos){ wrapx(x), y }), -1, NULL); }

static bool step(int n) {                        // false: finished
    if (n < 12) { load_around(X0 + (n % 6) * 16, Y0 + (n / 6) * 32 + 8); return true; }
    n -= 12;
    if (n < FLOORS * HIGH + 1) {                 // empty space, floors of all kinds of blocks, outer walls
        static const int kind[] = { 1, 2, 3, 8, 1, 3, 7, 8 };         // NPCType: dodo, drop bear, donkey, yak, (4 clown fish, 5 shark, 6 cave troll,) scorpion
        int y = Y0 + n, f = n / HIGH;
        for (int x = 0; x < W; x++) {
            clear(X0 + x, y);
            if (n % HIGH == 0) { if (x % 16 != 15) fill(X0 + x, y, kind[f % 13]); }
            else if (x == 0 || x == W - 1) fill(X0 + x, y, kind[(f + 3) % 13]);
        }
        return true;
    }
    n -= FLOORS * HIGH + 1;
    if (n < FLOORS) {
        int y = Y0 + n * HIGH + 1;
        for (int i = 0; i < W - 1; i++) {
            int x = X0 + i;
            if (i % 16 == 15) { for (int k = -1; k < HIGH - 1; k++) { ADD("addLadder", x, y + k, 53); uint8_t *t = tile(x, y + k); if (t) t[11] = 0x42; } continue; }
            if (i % 4 == 2) { if (tile(x, y + 2)) { SEND(g_dyn, "addTorchAtPos:ofType:dataA:dataB:saveDict:placedByClient:", ((Pos){ wrapx(x), y + 2 }), i % 8 == 2 ? 17 : 47, 0, 0, NULL, NULL); g_placed[4]++; } }
            switch ((i + n) % 9) {
            case 0: { void *c = place(n % 4 == 3 ? 1072 : n % 4 == 2 ? 1065 : 1043, x, y); if (c) fill_chest(c, n * 64 + i); break; }
            case 3: place(n % 2 ? 161 : 207, x, y); break;
            case 1: case 6: { static const int b[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 19, 21, 22, 23, 24, 25, 26, 27, 28, 30, 31 }; bench(b[(n * 7 + i / 9) % 27], x, y); break; }
            case 4: for (int k = 0; k < HIGH - 1; k++) ADD("addColumn", x, y + k, 222 + (n * 3 + i) % 7); break;
            case 5: place(n % 3 == 0 ? 207 : n % 3 == 1 ? 63 : 163, x, y); break;
            case 7: ADD("addDoor", x, y, 52); break;
            default: break;
            }
        }
        return true;
    }
    n -= FLOORS;
    if (n < 24) {                                // wires over two floors, sun panels on the roof
        for (int i = 0; i < 3; i++) { int x = X0 + (n * 3 + i) % (W - 1); ADD("addWire", x, Y0 + 3 * HIGH + 3, 178); ADD("addWire", x, Y0 + 7 * HIGH + 3, 178); }
        if (n % 2 == 0) bench(20, X0 + 1 + n * 2, Y0 + FLOORS * HIGH + 1);
        return true;
    }
    n -= 24;
    if (n < 60) {                                // animals on the roof, in the rooms and on the land
        static const int kind[] = { 1030, 1049, 1045, 1026, 1024, 1038, 1054, 1063, 1068, 1070, 1103, 1028, 1036 };         // item numbers (mined kinds)
        int f = (int)(rnd() % (FLOORS + 1));
        Pos p = { wrapx(X0 + 2 + (int)(rnd() % (W - 4))), Y0 + f * HIGH + 1 };
        if (tile(p.x, p.y)) { SEND(g_dyn, "loadNPCAtPosition:type:saveDict:isAdult:wasPlaced:placedByClient:", p, kind[n % 8], NULL, 1, 1, NULL); g_placed[5]++; }
        return true;
    }
    n -= 60;
    if (n == 0) { SEND(SEND(g_dyn, "activeBlockhead"), "teleportToPos:", ((Pos){ wrapx(X0 + 28), Y0 + 6 * HIGH + 1 })); return true; }
    if (n < 5) {                                 // three more Blockheads, looking like the first
        static const char *const names[] = { "MARA", "OTTO", "PIP" };
        if (n > 1 && count(SEND(g_dyn, "blockheads")) < 5) {
            struct { uint32_t w[31]; } craft = { { 0 } };                    // CraftableItem
            struct { uint32_t w[5]; } skin;                                   // BlockheadSkinOptions
            memcpy(&skin, (char *)SEND(g_dyn, "activeBlockhead") + iv("Blockhead.skinOptions"), sizeof skin);
            void *name = ((void *(*)(void *, const char *, uint32_t))so_symbol_any("CFStringCreateWithCString"))(NULL, names[n - 2], 0x08000100);
            void *how = SEND(SEND(g_class("BlockheadCraftableItemObject"), "alloc"), "initWithCraftableItem:name:skinOptions:", craft, name, skin);
            SEND(g_dyn, "loadNewBlockheadAtPos:craftableItemObject:uniqueID:", ((Pos){ wrapx(X0 + 8 + n * 9), Y0 + (3 + n) * HIGH + 1 }), how, 900000001ull + (unsigned)n);
            g_placed[6]++;
        }
        return true;
    }
    n -= 5;
    if (n < 40) {                                // things lying about
        for (int i = 0; i < 4; i++) { Pos p = { wrapx(X0 + 2 + (int)(rnd() % (W - 4))), Y0 + (int)(rnd() % FLOORS) * HIGH + 2 };
            if (tile(p.x, p.y)) { SEND(g_dyn, "createFreeBlockAtPosition:ofType:dataA:dataB:subItems:dynamicObjectSaveDict:hovers:playSound:priorityBlockhead:", p, 1024 + (int)(rnd() % 6), 0, 0, NULL, NULL, 0, 0, NULL); g_placed[7]++; } }
        return true;
    }
    n -= 40;
    int far = getenv("BH_HEAVY_FAR") ? atoi(getenv("BH_HEAVY_FAR")) : 60;                      // the land the player has walked: 32 tiles a step, both ways, all heights he saw
    if (n < far * 2) { int d = (n / 2 + 1) * 32 * (n % 2 ? -1 : 1); for (int k = -4; k <= 1; k++) load_around(g_home.x + d, g_home.y + k * 32); return true; }
    return false;
}

// BH_TUTORIAL="PICTURE:FIRST:LAST": in a new world, shows the message of each step of the tutorial, 150 pictures each.
static void tutorial_tick(unsigned long picture, void *controller) {
    const char *e = getenv("BH_TUTORIAL");
    int from, first, last;
    if (!e || !controller || sscanf(e, "%d:%d:%d", &from, &first, &last) != 3 || (long)picture < from || (picture - (unsigned)from) % 150) return;
    const int k = first + (int)((picture - (unsigned)from) / 150);
    if (k > last) return;
    g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend"); g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName");
    void *world = field(field(controller, "EvolutionViewController.gameView"), "GameView.world"), *t = world ? SEND(world, "tutorial") : NULL;
    printf("TUTORIAL picture %lu: step %d%s\n", picture, k, t ? "" : ", no tutorial here");
    struct timespec c0, c1;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
    if (t) SEND(t, "showAlertForState:", k);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
    printf("TUTORIAL step %d: %.1f ms of the processor\n", k, (double)(c1.tv_sec - c0.tv_sec) * 1e3 + (double)(c1.tv_nsec - c0.tv_nsec) / 1e6);
}
// BH_BREAK="PICTURE:EVERY": in the open world, every so many pictures a block near him goes, a back wall goes, or one of the two comes, by the game's own
// functions. With BH_BEHIND=1 each picture is then made both ways: is the sky there in the picture in which the wall is not?
static void break_tick(unsigned long picture, void *controller) {
    static unsigned from, every, n[4];
    if (!every && (!getenv("BH_BREAK") || sscanf(getenv("BH_BREAK"), "%u:%u", &from, &every) != 2 || !every)) { every = 1; from = ~0u; }
    if (picture < from || picture % every || !controller) return;
    g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend"); g_send_pos = (void (*)(Pos *, void *, void *))so_symbol_any("objc_msgSend_stret");
    g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName"); g_tile = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    g_world = field(field(controller, "EvolutionViewController.gameView"), "GameView.world");
    if (!g_world) return;
    g_wide = *(int *)((char *)g_world + iv("World.worldWidthMacro")) * 32;
    static Pos at;
    if (!n[0] && !n[1]) g_send_pos(&at, g_world, SEL("activeBlockheadPos"));
    const int x = at.x - 7 + (int)(rnd() % 15), y = at.y + (int)(rnd() % 7), what = (int)(rnd() % 4);
    unsigned char *t = tile(x, y);
    if (!t || (x == at.x && y <= at.y + 1)) return;
    n[what]++;
    if (what == 0) clear(x, y);
    else if (what == 1) SEND(g_world, "removeBackWallAtPos:removeBlockhead:", ((Pos){ wrapx(x), y }), NULL);
    else if (what == 2) fill(x, y, 1024 + (int)(rnd() % 6));
    else { fill(x, y, 1);  clear(x, y); }
    if ((n[0] + n[1] + n[2] + n[3]) % 50 == 0) printf("BREAK: %u blocks away, %u back walls away, %u blocks put, %u stones put and broken\n", n[0], n[1], n[2], n[3]);
}
// BH_SHAFT="PICTURE:DEPTH:WIDTH:TORCH": a shaft straight down beside him, one row every 20 pictures, a torch every so many rows; says how much of the
// processor each square needs, and the whole picture in which it goes.
static void shaft_tick(unsigned long picture, void *controller) {
    static unsigned from, deep, wide = 1, torch;
    static struct timespec before;
    if (from && from != ~0u && picture > from && (picture - from) % 20 == 1 && (picture - from) / 20 < deep) {
        struct timespec n;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &n);
        printf("SHAFT %lu picture: %.1f ms\n", (picture - from) / 20 + 1, (double)(n.tv_sec - before.tv_sec) * 1e3 + (double)(n.tv_nsec - before.tv_nsec) / 1e6);
    }
    if (!deep && (!getenv("BH_SHAFT") || sscanf(getenv("BH_SHAFT"), "%u:%u:%u:%u", &from, &deep, &wide, &torch) < 2)) { deep = 1; from = ~0u; }
    if (picture < from || (picture - from) % 20 || (picture - from) / 20 >= deep || !controller) return;
    g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend"); g_send_pos = (void (*)(Pos *, void *, void *))so_symbol_any("objc_msgSend_stret");
    g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName"); g_tile = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    g_world = field(field(controller, "EvolutionViewController.gameView"), "GameView.world");
    if (!g_world) return;
    g_wide = *(int *)((char *)g_world + iv("World.worldWidthMacro")) * 32;
    static Pos at;
    if (picture == from) g_send_pos(&at, g_world, SEL("activeBlockheadPos"));
    struct timespec c0, c1;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
    before = c0;
    g_dyn = field(g_world, "World.dynamicWorld");
    const int k = (int)((picture - from) / 20);
    for (unsigned i = 0; i < wide; i++) clear(at.x + 3 + (int)i, at.y - 1 - k);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
    if (k == 2 && getenv("BH_GEM")) for (int i = 0; i < 3; i++) { uint8_t *t = tile(at.x + 5 + i, at.y - 2 - i * 3); if (t) t[11] = (uint8_t)(52 + i * 2); }                       // gems that wake up when light reaches them
    if (torch && k % (int)torch == (int)torch - 1 && tile(at.x + 3, at.y - 1 - k)) SEND(g_dyn, "addTorchAtPos:ofType:dataA:dataB:saveDict:placedByClient:", ((Pos){ wrapx(at.x + 3), at.y - 1 - k }), 17, 0, 0, NULL, NULL);
    printf("SHAFT %d deep: %.1f ms\n", k + 1, (double)(c1.tv_sec - c0.tv_sec) * 1e3 + (double)(c1.tv_nsec - c0.tv_nsec) / 1e6);
}
void heavy_tick(unsigned long picture, void *controller) {
    shaft_tick(picture, controller);
    tutorial_tick(picture, controller);
    break_tick(picture, controller);
    static int n = -1;
    static bool done;
    if (done || !getenv("BH_HEAVY") || picture < (unsigned long)atol(getenv("BH_HEAVY")) || !controller) return;
    if (n < 0) {
        g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend");
        g_send_pos = (void (*)(Pos *, void *, void *))so_symbol_any("objc_msgSend_stret");
        g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName");
        g_class = (void *(*)(const char *))so_symbol_any("objc_getClass");
        g_tile = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
        g_world = field(field(controller, "EvolutionViewController.gameView"), "GameView.world");
        if (!g_world) return;
        g_dyn = SEND(g_world, "dynamicWorld");
        g_wide = *(int *)((char *)g_world + iv("World.worldWidthMacro")) * 32;
        g_send_pos(&g_home, g_world, SEL("activeBlockheadPos"));
        LOGI("heavy", "building at %d,%d in a world %d wide", g_home.x, g_home.y, g_wide);
        n = getenv("BH_EACH_FROM") ? atoi(getenv("BH_EACH_FROM")) : 0;
    }
    if (picture % 2) return;
    if (n == 61 || n == 100 || n == 160 || n == 200) {                       // which floors stand
        char line[200]; int at = 0;
        for (int f = 0; f <= FLOORS; f++) { unsigned char *t = tile(X0 + 5, Y0 + f * HIGH); at += snprintf(line + at, sizeof line - (size_t)at, " %d", t ? t[0] : -1); }
        LOGI("heavy", "step %d, floors:%s", n, line);
    }
    if (!step(n++)) { done = true; LOGI("heavy", "done: %d objects, %d benches, %d things in chests, %d parts, %d lights, %d animals, %d Blockheads, %d loose", g_placed[0], g_placed[1], g_placed[2], g_placed[3], g_placed[4], g_placed[5], g_placed[6], g_placed[7]); }
    else if (n % 20 == 0) LOGI("heavy", "step %d", n);
}

// BH_TOUR="PICTURE:ZOOM[:FIRST]": from that picture on every window of the game is opened, one after the other, STRIDE pictures each, with the camera
// that far away (1: as delivered). Prints what can be pressed in it and how much of that is on the screen. BH_TOUR_ONLY=N: only that one.
#include "../src/game/spots.h"
#define STRIDE (getenv("BH_TOUR_PAD") ? 120 : 60)                // BH_TOUR_PAD=1: buttons do the rest (tests/tour_pad.sh): what is still open at 70, does he walk at 110
typedef struct { const char *name; int how, type; } Stop;
enum { OBJECT, BENCH, CHOICE, BENCH_CHOICE, UI };
static const Stop g_stops[] = {
    { "chest", OBJECT, 1043 }, { "safe", OBJECT, 1065 }, { "golden chest", OBJECT, 1072 }, { "portal chest", OBJECT, 1074 }, { "feeder chest", OBJECT, 1104 }, { "shelf", OBJECT, 161 }, { "cabinet", OBJECT, 207 },
    { "sign", OBJECT, 163 }, { "ownership sign", OBJECT, 301 }, { "trade portal", OBJECT, 210 }, { "shop", OBJECT, 168 }, { "mirror", OBJECT, 331 }, { "station", OBJECT, 200 },
    { "metalwork", BENCH, 14 }, { "workbench", BENCH, 2 }, { "furnace", BENCH, 5 }, { "easel", BENCH, 24 }, { "compost", BENCH, 25 }, { "generator", BENCH, 20 }, { "battery", BENCH, 21 },
    { "chest: choice", CHOICE, 1043 }, { "bed: choice", CHOICE, 63 }, { "shop: choice", CHOICE, 168 }, { "bench: choice", BENCH_CHOICE, 2 }, { "press: choice", BENCH_CHOICE, 9 }, { "stove: choice", BENCH_CHOICE, 12 },
    { "his page", UI, 0 }, { "sleep", UI, 1 }, { "regenerate", UI, 2 }, { "inventory full", UI, 3 }, { "jet pack", UI, 4 }, { "pause", UI, 6 }, { "crystals", UI, 7 }, { "double time", UI, 8 }, { "pet", UI, 9 }, { "portal", BENCH, 1 },
    { "food", UI, 10 }, { "clothes", UI, 11 }, { "jet pack to wear", UI, 12 }, { "fishing rod", UI, 13 }, { "fuel", UI, 14 }, { "crafting", UI, 15 }, { "trade mission", UI, 16 }, { "animal: choice", UI, 17 }, { "ride: stop", UI, 18 },
    { "paint mixer", UI, 19 }, { "sell", UI, 20 }, { "buy", UI, 21 }, { "camera", UI, 5 } };
#define NSTOPS (int)(sizeof g_stops / sizeof g_stops[0])
static Pos free_place(Pos me, int k) { int d = 2 + k / 2; return (Pos){ me.x + (k & 1 ? -d : d), me.y }; }
void tour_tick(unsigned long picture, void *controller) {
    static Pos put;
    const char *e = getenv("BH_TOUR");
    if (!e || !controller) return;
    unsigned long from = strtoul(e, NULL, 10);
    const char *first = strchr(e, ':');
    first = first ? strchr(first + 1, ':') : NULL;                                          // "PICTURE:ZOOM:FIRST"
    if (picture < from) return;
    int n = (int)(picture - from) / STRIDE + (first ? atoi(first + 1) : 0), at = (int)(picture - from) % STRIDE;
    if (getenv("BH_TOUR_ONLY")) { if (picture - from >= STRIDE - 5) return; n = atoi(getenv("BH_TOUR_ONLY")); }         // and it stays open
    if (n >= NSTOPS) return;
    g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend");
    g_send_pos = (void (*)(Pos *, void *, void *))so_symbol_any("objc_msgSend_stret");
    g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName");
    g_class = (void *(*)(const char *))so_symbol_any("objc_getClass");
    g_tile = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    void *view = field(controller, "EvolutionViewController.gameView");
    g_world = field(view, "GameView.world");
    if (!g_world) return;
    g_dyn = SEND(g_world, "dynamicWorld");
    g_wide = *(int *)((char *)g_world + iv("World.worldWidthMacro")) * 32;
    void *ui = SEND(g_world, "uiManager"), *head = SEND(g_dyn, "activeBlockhead");
    Pos me;
    g_send_pos(&me, g_world, SEL("activeBlockheadPos"));
    if (picture == from) {
        double z = strchr(e, ':') ? atof(strchr(e, ':') + 1) : 1;
        *(double *)(void *)((char *)view + iv("GameView.pinchScale")) = z;
        SEND(view, "pinchScaleChanged");
        SEND(g_world, "setFollowingBlockhead:", 1);
        for (int d = -14; d <= 14; d++) {        // a room for it
            for (int y = 0; y < 3; y++) { const Pos p = { wrapx(me.x + d), me.y + y }; if (d) { SEND(g_dyn, "removeInteractionObjectAtPos:removeBlockhead:", p, NULL); SEND(g_dyn, "removeWorkbenchAtPos:removeBlockhead:", p, NULL); clear(p.x, p.y); } }
            fill(me.x + d, me.y - 1, 1030);
        }
    }
    const Stop *s = &g_stops[n];
    if (at == 10) {
        void *o = NULL;
        put = (Pos){ 0, 0 };
        for (int k = 0; s->how != UI && !o && k < 40; k++) {
            put = free_place(me, k);
            unsigned char *here = tile(put.x, put.y), *over = tile(put.x, put.y + 1), *under = tile(put.x, put.y - 1);
            if (!here || !over || !under || here[0] != 2 || over[0] != 2 || here[3] || over[3] || under[0] == 2) { if (n == 0) printf("  %d,%d: here %d %d over %d %d under %d\n", put.x, put.y, here ? here[0] : -1, here ? here[3] : -1, over ? over[0] : -1, over ? over[3] : -1, under ? under[0] : -1); continue; }
            if (s->how == BENCH || s->how == BENCH_CHOICE) { bench(s->type, put.x, put.y); o = SEND(g_dyn, "workbenchAtPos:", ((Pos){ wrapx(put.x), put.y })); }
            else o = place(s->type, put.x, put.y);
        }
        if (s->how != UI && !o) { printf("TOUR %d %s: could not be placed, he is at %d,%d\n", n, s->name, me.x, me.y); return; }
        switch (s->how) {
        case OBJECT: SEND(ui, "showUIForActiveBlockheadReachingInteractionObject:", o); break;
        case BENCH: SEND(ui, "showUIForTappedWorkbench:", o); break;
        case CHOICE: SEND(ui, "interactionObjectTapped:hasCancel:", o, 0); break;
        case BENCH_CHOICE: SEND(ui, "workbenchTapped:hasCancel:", o, 0); break;
        case UI: switch (s->type) {
            case 0: { void *w = field(ui, "UIManager.worldUI"), *b = field(w, "WorldUI.blockheadButtons"); void *first = count(b) ? SEND(b, "objectAtIndex:", 0) : NULL; if (first) SEND(w, "blockheadButton:", first); break; }
            case 1: SEND(ui, "displaySleepUIForBlockhead:", head); break;
            case 2: SEND(ui, "displayRegenerateUIForBlockhead:", head); break;
            case 3: SEND(ui, "displayInventoryFullPopUpForPos:", me); break;
            case 4: SEND(ui, "showJetPackUIForActiveBlockhead"); break;
            case 5: SEND(ui, "showCameraUI"); break;
            case 6: SEND(ui, "displayPauseUIIfAble"); break;
            case 7: SEND(ui, "showTimeCrystalUITapped"); break;
            case 8: SEND(ui, "showPurchaseDoubleTimeDialog"); break;
            case 9: case 17: printf("TOUR animal: %d, number %llu\n", (int)(intptr_t)SEND(g_dyn, "loadNPCAtPosition:type:saveDict:isAdult:wasPlaced:placedByClient:", ((Pos){ wrapx(me.x + 2), me.y }), getenv("BH_TOUR_PET") ? atoi(getenv("BH_TOUR_PET")) : 1, NULL, 1, 1, NULL) & 255, *(unsigned long long *)((char *)g_dyn + iv("DynamicWorld.dynamicObjectIDCount"))); break;       // (it exists from the next picture on)
            case 10: { void *w = field(ui, "UIManager.hungerUI"); SEND(w, "setDisplayed:", 1); SEND(w, "setBlockhead:", head); break; }
            case 11: case 12: case 13: { void *w = field(ui, "UIManager.wearUI"); SEND(w, "setDisplayed:", 1); SEND(w, "setBlockhead:type:", head, s->type == 11 ? 0 : s->type == 12 ? 1 : 4); break; }
            case 14: SEND(ui, "setFuelUIShouldBeDisplayed:forBlockhead:fuelObject:", 1, head, NULL); break;
            case 15: SEND(ui, "displayCraftProgressUIForTradeMissionForBlockhead:", head); break;
            case 16: { o = place(210, put.x = wrapx(me.x + 2), put.y = me.y); void *w = field(ui, "UIManager.tradeMissionUI"); SEND(w, "setTradePortal:blockhead:", o, head); SEND(w, "setDisplayed:", 1); break; }
            case 18: SEND(ui, "displayDismountUI"); break;
            case 19: SEND(field(ui, "UIManager.paintMixUI"), "setDisplayed:", 1); break;
            case 20: case 21: { o = place(168, put.x = wrapx(me.x + 2), put.y = me.y); void *w = field(ui, s->type == 20 ? "UIManager.tradingPostSellUI" : "UIManager.tradingPostBuyUI"); SEND(w, "setTradingPost:", o); SEND(w, "setDisplayed:", 1); break; }
            }
        }
    }
    if (at == 10 && s->how == UI && (s->type == 9 || s->type == 17)) {
        void *pet = NULL;
        uint64_t last = *(uint64_t *)((char *)g_dyn + iv("DynamicWorld.dynamicObjectIDCount"));
        for (int k = -2; k < 40 && !pet; k++) pet = SEND(g_dyn, "npcWithID:", last - (uint64_t)(int64_t)k);
        if (!pet) printf("TOUR %d %s: no animal\n", n, s->name);
        else if (s->type == 9) SEND(ui, "showPetUIForPet:", pet); else SEND(ui, "inspectNPCTapped:", pet);
    }
    static Pos home;
    if (picture == from) g_send_pos(&home, g_world, SEL("activeBlockheadPos"));
    if (getenv("BH_TOUR_PAD") && at == STRIDE - 2) SEND(SEND(g_dyn, "activeBlockhead"), "teleportToPos:", home);              // the next window again from there
    if (getenv("BH_TOUR_PAD") && (at == 30 || at == 70 || at == 112)) {
        static Pos then;
        Pos now;
        g_send_pos(&now, g_world, SEL("activeBlockheadPos"));
        char shown[300] = "";
        void *all = field(ui, "UIManager.uiViews");
        for (int i = 0, q = count(all); i < q; i++) { void *v = SEND(all, "objectAtIndex:", i); if (*((char *)v + iv("GameUIView.displayed"))) { strncat(shown, " ", 2); strncat(shown, ((const char *(*)(void *))so_symbol_any("object_getClassName"))(v), 40); } }
        if ((int)(intptr_t)SEND(ui, "gameBlockingUIDisplayed") & 255) strcat(shown, " a whole screen");
        bool follows = *((char *)g_world + iv("World.followingBlockhead"));
        if (at == 30) then = now, printf("PAD %d %s: open:%s\n", n, s->name, shown);
        if (at == 70) printf("PAD %d %s: after Circle:%s%s\n", n, s->name, *shown ? shown : " nothing", *shown ? "   <-- STILL OPEN" : "");
        if (at == 112) printf("PAD %d %s: walked %d,%d, the view follows: %d%s%s\n", n, s->name, now.x - then.x, now.y - then.y, follows, !follows ? "   <-- NOT" : "", shown);
    }
    if (at == STRIDE - 10) {
        int c;
        const Spot *p = spots(&c);
        char shown[300] = "";
        void *all = field(ui, "UIManager.uiViews");
        for (int i = 0, q = (int)(intptr_t)SEND(all, "count"); i < q; i++) { void *v = SEND(all, "objectAtIndex:", i); if (*((char *)v + iv("GameUIView.displayed"))) { strncat(shown, " ", 2); strncat(shown, ((const char *(*)(void *))so_symbol_any("object_getClassName"))(v), 40); } }
        int can = 0, cut = 0; float least = 1;
        for (int i = 0; i < c; i++) if (!p[i].world) { can += p[i].enabled; if (p[i].shown < 0.95f) cut++; if (p[i].shown < least) least = p[i].shown; }
        printf("TOUR %d %s (picture %lu):%s; %d to press, %d not whole (least %.2f)\n", n, s->name, picture, shown, can, cut, (double)least);
    }
    if (at == STRIDE - 5) {
        SEND(ui, "hideAnyHideableUI");
        void *all = field(ui, "UIManager.uiViews");
        for (int i = 0, q = count(all); i < q; i++) { void *v = SEND(all, "objectAtIndex:", i); if (*((char *)v + iv("GameUIView.displayed"))) SEND(v, "setDisplayed:", 0); }
        if (s->how == UI && s->type == 6) SEND(field(ui, "UIManager.pauseUI"), "resumeButton:", NULL);
        if (s->how == UI && s->type == 7) SEND(ui, "timeCrystalCloseButtonTapped");
        if (s->how == OBJECT || s->how == CHOICE || (s->how == UI && (s->type == 16 || s->type >= 20))) SEND(g_dyn, "removeInteractionObjectAtPos:removeBlockhead:", ((Pos){ wrapx(put.x), put.y }), NULL);
        if (s->how == BENCH || s->how == BENCH_CHOICE) SEND(g_dyn, "removeWorkbenchAtPos:removeBlockhead:", ((Pos){ wrapx(put.x), put.y }), NULL);
    }
}

// BH_EACH="PICTURE[:ZOOM]": puts one of each thing there is beside him, one after another, and says how much geometry and how many draws each
// adds to a picture. BH_EACH_COUNT=N: N of them side by side.
extern unsigned long still_all_draws(void);
extern uint64_t still_all_sent(void);
void each_tick(unsigned long picture, void *controller) {
    static int n = -1, step, side;
    static double kb, draws, was_kb, was_draws;
    static uint64_t b0; static unsigned long d0;
    static Pos me;
    static char what[80];
    const char *e = getenv("BH_EACH");
    if (!e || !controller || picture < strtoul(e, NULL, 10)) return;
    if (n < 0) {
        g_send = (void *(*)(void *, void *, ...))so_symbol_any("objc_msgSend");
        g_send_pos = (void (*)(Pos *, void *, void *))so_symbol_any("objc_msgSend_stret");
        g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName");
        g_class = (void *(*)(const char *))so_symbol_any("objc_getClass");
        g_tile = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
        void *view = field(controller, "EvolutionViewController.gameView");
        g_world = field(view, "GameView.world");
        if (!g_world) return;
        g_dyn = SEND(g_world, "dynamicWorld");
        g_wide = *(int *)((char *)g_world + iv("World.worldWidthMacro")) * 32;
        g_send_pos(&me, g_world, SEL("activeBlockheadPos"));
        if (strchr(e, ':')) { *(double *)(void *)((char *)view + iv("GameView.pinchScale")) = atof(strchr(e, ':') + 1); SEND(view, "pinchScaleChanged"); }
        for (int d = -14; d <= 14; d++) { for (int y = 0; y < 4; y++) { const Pos p = { wrapx(me.x + d), me.y + y }; if (d) { SEND(g_dyn, "removeInteractionObjectAtPos:removeBlockhead:", p, NULL); SEND(g_dyn, "removeWorkbenchAtPos:removeBlockhead:", p, NULL); clear(p.x, p.y); } } fill(me.x + d, me.y - 1, 1048); }
        n = getenv("BH_EACH_FROM") ? atoi(getenv("BH_EACH_FROM")) : 0;
        printf("EACH: at %d,%d\n", me.x, me.y);
        step = -40;
        return;
    }
    step++;
    if (step == 0) { b0 = still_all_sent(); d0 = still_all_draws(); }
    if (step == 32) {                            // 32 pictures, as some things flash now and then
        kb = (double)(still_all_sent() - b0) / 32768; draws = (double)(still_all_draws() - d0) / 32;
        if (*what) { printf("EACH %-28s %+7.1f KB %+6.1f draws   (%.0f KB, %.0f draws)\n", what, kb - was_kb, draws - was_draws, kb, draws); fflush(stdout); }
        was_kb = kb; was_draws = draws;
        *what = 0;
        const int many = getenv("BH_EACH_COUNT") ? atoi(getenv("BH_EACH_COUNT")) : 1;
        for (; !*what && n < 2600; n++) for (int k = 0; k < many; k++) {
            side = side >= 11 ? -11 : side + 1; if (side >= -1 && side <= 1) side = 2;
            const Pos p = { wrapx(me.x + side), me.y };
            void *o = NULL;
            if (n < 1200) { static int (*is)(int); if (!is) *(void **)&is = so_symbol_any("_Z27itemTypeIsInteractionObject8ItemType"); if (!(is(n) & 255) || (n >= 1024 && n < 1043)) break;
                SEND(g_dyn, "removeInteractionObjectAtPos:removeBlockhead:", p, NULL); clear(p.x, p.y); o = place(n, p.x, p.y); if (o) snprintf(what, sizeof what, "object item %d", n); }
            else if (n < 1240) { SEND(g_dyn, "removeWorkbenchAtPos:removeBlockhead:", p, NULL); clear(p.x, p.y); bench(n - 1200, p.x, p.y); if (SEND(g_dyn, "workbenchAtPos:", p)) snprintf(what, sizeof what, "bench %d", n - 1200); }
            else if (n < 1260) { if (n > 1240 && n < 1249) { SEND(g_dyn, "loadNPCAtPosition:type:saveDict:isAdult:wasPlaced:placedByClient:", p, n - 1240, NULL, 1, 1, NULL); snprintf(what, sizeof what, "animal %d", n - 1240); } }
            else if (n < 1290) { if (n > 1260 && n < 1275) { clear(p.x, p.y); fill(p.x, p.y - 1, 1024 + 24); o = SEND(g_dyn, "loadPlantAtPosition:type:maxAgeGene:growthRateGene:adult:", p, n - 1260, 50, 50, 1); if (o) snprintf(what, sizeof what, "plant %d", n - 1260); } }
            else if (n < 1320) { if (n > 1290 && n < 1306) { o = SEND(g_dyn, "loadTreeAtPosition:type:maxHeight:growthRate:adultTree:adultMaxAge:", p, n - 1290, 6, 50, 1, 0); if (o) snprintf(what, sizeof what, "tree %d", n - 1290); } }
            else if (n == 1321) { ADD("addLadder", p.x, p.y, 53); snprintf(what, sizeof what, "ladder"); }
            else if (n == 1322) { ADD("addDoor", p.x, p.y, 52); snprintf(what, sizeof what, "door"); }
            else if (n == 1323) { ADD("addColumn", p.x, p.y, 222); snprintf(what, sizeof what, "column"); }
            else if (n == 1324) { ADD("addStairs", p.x, p.y, 229); snprintf(what, sizeof what, "stairs"); }
            else if (n == 1325) { ADD("addWindow", p.x, p.y, 58); snprintf(what, sizeof what, "window"); }
            else if (n == 1326) { ADD("addWire", p.x, p.y, 178); snprintf(what, sizeof what, "wire"); }
            else if (n == 1327) { ADD("addElevatorMotor", p.x, p.y, 1088); snprintf(what, sizeof what, "elevator motor"); }
            else if (n == 1328) { ADD("addElevatorShaft", p.x, p.y, 1087); snprintf(what, sizeof what, "elevator shaft"); }
            else if (n == 1341) { ADD("addColumn", p.x, p.y, 244); snprintf(what, sizeof what, "ice column"); }
            else if (n == 1342) { ADD("addStairs", p.x, p.y, 253); snprintf(what, sizeof what, "ice stairs"); }
            else if (n > 1330 && n < 1341) { if (n == 1340) break; SEND(g_dyn, "addPaintingAtPos:ofType:saveDict:placedByClient:clientName:", ((Pos){ p.x, p.y + 1 }), 212 + n - 1331, NULL, NULL, NULL); snprintf(what, sizeof what, "painting %d", 212 + n - 1331); }
            else if (n > 1350 && n < 1356) { static const int car[] = { 204, 205, 206, 207, 208 }; SEND(g_dyn, "addRailAtPos:ofType:ownedByStation:", p, 201, NULL); o = SEND(g_dyn, "placeTrainCarAtPos:ofType:saveDict:placedByClient:", p, car[n - 1351], NULL, NULL); snprintf(what, sizeof what, "train car %d (%s)", car[n - 1351], o ? "yes" : "no"); }
            else if (n > 1360 && n < 1380) { static const int lamp[] = { 17, 47, 254, 255, 256, 257, 258, 59, 1045 }; if (n - 1361 >= (int)(sizeof lamp / sizeof *lamp)) break; SEND(g_dyn, "addTorchAtPos:ofType:dataA:dataB:saveDict:placedByClient:", ((Pos){ p.x, p.y + 1 }), lamp[n - 1361], 0, 0, NULL, NULL); snprintf(what, sizeof what, "lamp %d", lamp[n - 1361]); }
            else if (n >= 1400 && n < 2600) { static int (*is)(int); if (!is) *(void **)&is = so_symbol_any("_Z27itemTypeIsInteractionObject8ItemType"); if (!getenv("BH_EACH_LOOSE") || (n - 1400) % 40) break; SEND(g_dyn, "createFreeBlockAtPosition:ofType:dataA:dataB:subItems:dynamicObjectSaveDict:hovers:playSound:priorityBlockhead:", p, n - 1400 + 1, 0, 0, NULL, NULL, 0, 0, NULL); snprintf(what, sizeof what, "loose %d", n - 1400 + 1); }
        }
        if (n >= 2600 && !*what) { printf("EACH: done\n"); fflush(stdout); _exit(0); }
        step = -14;
    }
}
