// Bench only: does the inventory with buttons ever lose or make an item? BH_FUZZ=PICTURE,SECONDS[,MASK]: from that picture on,
// random buttons are pressed very fast, and every tick all pieces the Blockhead and the open chest have are counted.
#include "../src/core/log.h"
#include "../src/game/camera.h"
#include "../src/game/scene.h"
#include "../src/game/spots.h"
#include "../src/ui/hints.h"
#include "../src/loader/so_loader.h"
#include "../src/platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile bool g_go;
static int g_count[4096], g_was[4096], g_wrong, g_ticks, g_actions;
static bool g_have;
static char g_keys[400];

static void count_stack(void *stack, int depth) {
    for (int i = 0, n = count_of(stack); i < n; i++) {
        void *it = item_at(stack, i);
        int t = INT(it, "itemType");
        if (t != 11) g_count[t & 4095]++;
        void *sub = SEND(it, "subItems");
        if (depth < 4) for (int k = 0, m = count_of(sub); k < m; k++) count_stack(item_at(sub, k), depth + 1);
    }
}
// BH_GIVE="PICTURE:TYPE,COUNT;TYPE,COUNT": puts items into the inventory. BH_NAMES=1: the game's names of all its items.
static void give(const Scene *s) {
    extern unsigned long g_swaps;
    static char *what;
    static unsigned long at;
    if (!what) { what = getenv("BH_GIVE"); if (!what) what = ""; at = strtoul(what, &what, 10); }
    if (*what != ':' || g_swaps < at) return;
    void *cls = ((void *(*)(const char *))so_symbol_any("objc_getClass"))("InventoryItem");
    char *rest;
    for (char *t = strtok_r(strdup(what + 1), ";", &rest); t; t = strtok_r(NULL, ";", &rest)) {
        int type = 0, n = 1;
        sscanf(t, "%d,%d", &type, &n);
        while (n-- > 0) SEND(s->head, "addItemToInventory:", SEND(SEND(cls, "alloc"), "initWithType:dataA:dataB:subItems:dynamicObjectSaveDict:", type, 0, 0, NULL, NULL));
    }
    what = "";
}
// BH_KINDS=PICTURE: which kind of work the game sees on the squares around him, for each thing he can hold.
static void kinds(const Scene *s) {
    extern unsigned long g_swaps;
    extern bool bag_hold(const Scene *, int, int);
    static bool done;
    if (done || !getenv("BH_KINDS") || g_swaps < strtoul(getenv("BH_KINDS"), NULL, 10)) return;
    done = true;
    static void *(*tile_at)(int, int, void *, void *);
    *(void **)&tile_at = so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    const int *tiles = objc_field("World", "macroTiles");
    static uint32_t seen[4000];
    int n = 0;
    Square at = { 0, 0 };
    g_send_square(&at, s->world, SEL("activeBlockheadPos"));
    for (int slot = 0; slot < 8; slot++) {
        bag_hold(s, slot, -1);
        void *held = SEND(s->head, "currentItem");
        int type = held ? INT(held, "itemType") : 0;
        for (int y = at.y - 14; y <= at.y + 14; y++) for (int x = at.x - 22; x <= at.x + 22; x++) {
            uint8_t *t = tile_at(x, y, AT(void *, s->world, tiles), s->world);
            char full = 0;
            if (!t) continue;
            int kind = INT(s->head, "currentInteractionTypeForTile:atPos:pickupRejectedDueToInventoryFull:includeActions:faceIndex:allowProtectedActions:", t, ((Square){ x, y }), &full, 1, -1, 1);
            uint32_t key = ((uint32_t)kind << 24 | (uint32_t)(type & 2047) << 12 | (uint32_t)(t[0] << 4 ^ t[3])) + 1;
            bool old = false;
            for (int i = 0; i < n && !old; i++) old = seen[i] == key;
            if (old || n >= 4000) continue;
            seen[n++] = key;
            if (kind) printf("KIND %d holding %d: tile %d back %d contents %d at %d,%d\n", kind, type, t[0], t[1], t[3], x - at.x, y - at.y);
        }
    }
}
// BH_TIME="PICTURE:SECONDS": from that picture on it is so much later in the world (a day is 900 seconds).
static void later(const Scene *s) {
    extern unsigned long g_swaps;
    static const int *time;
    const char *e = getenv("BH_TIME"), *c = e ? strchr(e, ':') : NULL;
    if (!c || time || g_swaps < strtoul(e, NULL, 10)) return;
    time = objc_field("World", "worldTime");
    double *t = (double *)(void *)((char *)s->world + *time);
    printf("BH_TIME: %.0f", *t);
    *t += atof(c + 1);
    printf(" -> %.0f\n", *t);
}
// BH_RAIN="PICTURE:FRACTION": the weather from that picture on (1: as wet as it gets; snow where it is cold).
static float g_rain;
static uint32_t weather(void) { return bits(g_rain); }
static void rain(void) {
    extern unsigned long g_swaps;
    static bool done;
    const char *e = getenv("BH_RAIN"), *c = e ? strchr(e, ':') : NULL;
    if (!c || done || g_swaps < strtoul(e, NULL, 10)) return;
    done = true;
    g_rain = (float)atof(c + 1);
    so_hook_arm((uintptr_t)so_symbol_any("_Z15tileIsTreeTrunkP4Tile") - 0xa11390 + 0x582488, (void *)weather);
    printf("BH_RAIN: %.2f\n", (double)g_rain);
}
// BH_GO="PICTURE:X,Y[;PICTURES:X,Y...]": puts the active Blockhead there (and so many pictures later there). BH_GO="PICTURE:water,N": at the edge of water, after N squares of it.
static int yes(void) { return 1; }
// BH_SLEEP="PICTURE:SECONDS": everybody lies down there, and the game believes it was away for so long and catches up on the time.
static void lie_down(const Scene *s) {
    extern unsigned long g_swaps;
    static bool done;
    const char *e = getenv("BH_SLEEP");
    if (!e || done || g_swaps < strtoul(e, NULL, 10)) return;
    done = true;
    void *all = SEND(SEND(s->world, "dynamicWorld"), "blockheads");
    for (int i = 0, n = count_of(all); i < n; i++) { void *h = item_at(all, i); int a = YES(h, "sleepOnSpotIfPossible"); if (!YES(h, "asleep")) *(int *)(void *)((char *)h + *objc_field("Blockhead", "state") + 80) = 6; printf("BH_SLEEP: %d, asleep %d\n", a, YES(h, "asleep")); }
    if (!strchr(e, ':')) return;
    so_hook_arm((uintptr_t)so_symbol_any("_Z15tileIsTreeTrunkP4Tile") - 0xa11390 + 0xbb8fe0, (void *)yes);     // -[Blockhead shouldContinueSimulating]: to the end
    typedef double (*Double)(void *, void *) __attribute__((pcs("aapcs")));
    double now = ((Double)so_symbol_any("objc_msgSend"))(SEND(((void *(*)(const char *))so_symbol_any("objc_getClass"))("NSDate"), "date"), SEL("timeIntervalSinceReferenceDate"));
    AT(double, s->world, objc_field("World", "lastUpdateTime")) = now - atof(strchr(e, ':') + 1);
    printf("BH_SLEEP: catching up: %d\n", YES(s->world, "startSimulatingIfNeeded"));
}
// BH_NAP="PICTURE:SECONDS": the Vita sleeps that long there, in the middle of a picture.
static void nap(void) {
    extern unsigned long g_swaps;
    extern void bionic_set_clock_offset_ms(int64_t); extern int64_t bionic_clock_offset_ms(void);
    static bool done;
    const char *e = getenv("BH_NAP");
    if (!e || done || g_swaps < strtoul(e, NULL, 10)) return;
    done = true;
    bionic_set_clock_offset_ms(bionic_clock_offset_ms() + atoll(strchr(e, ':') + 1) * 1000);
    printf("BH_NAP: %s s\n", strchr(e, ':') + 1);
}
// BH_TIRED="PICTURE:ENERGY": from then on everybody has only so much of it left, so that they can go to bed the way a player sends them.
static void tire(const Scene *s) {
    extern unsigned long g_swaps;
    static bool done;
    const char *e = getenv("BH_TIRED"), *c = e ? strchr(e, ':') : NULL;
    if (!c || done || g_swaps < strtoul(e, NULL, 10)) return;
    done = true;
    void *all = SEND(SEND(s->world, "dynamicWorld"), "blockheads");
    for (int i = 0, n = count_of(all); i < n; i++) {
        float *energy = (float *)(void *)((char *)item_at(all, i) + *objc_field("Blockhead", "state") + 44);
        printf("BH_TIRED: energy %.3f -> %s, can sleep %d", (double)*energy, c + 1, YES(item_at(all, i), "canSleepOnSpot"));
        *energy = (float)atof(c + 1); printf(" -> %d\n", YES(item_at(all, i), "canSleepOnSpot"));
    }
}
// BH_IDLE=1: how far the game's timer for pausing by itself is, every 5 seconds.
static void idle(const Scene *s) {
    static uint64_t next;
    if (!getenv("BH_IDLE") || !s->world || plat_ms() < next) return;
    next = plat_ms() + 5000;
    printf("BH_IDLE: %.1f s, %s\n", (double)AT(float, s->world, objc_field("World", "pauseIdleTimer")), s->ui && AT(void *, s->ui, objc_field("UIManager", "pauseUI")) ? "PAUSED" : "playing");
}
// BH_LIT=N: every N pictures the explored squares of every loaded piece go to data/lit.txt, to be compared with what is on the card (tests/lit.py).
static void lit(const Scene *s) {
    extern unsigned long g_swaps;
    static int every = -1;
    if (every < 0) every = getenv("BH_LIT") ? atoi(getenv("BH_LIT")) : 0;
    if (!every || g_swaps % (unsigned long)every) return;
    void *(*at)(int, int, void *, void *) = (void *(*)(int, int, void *, void *))so_symbol_any("_Z23macroTileAtMacroPostioniiP9MacroTileP5World");
    if (!at) { printf("BH_LIT: no such function\n"); every = 0; return; }
    char path[300], part[320];
    snprintf(path, sizeof path, "%s/lit.txt", plat_data_dir()); snprintf(part, sizeof part, "%s.new", path);
    FILE *f = fopen(part, "w");
    int all = 0, blocks = 0, wide = AT(int, s->world, objc_field("World", "worldWidthMacro"));
    for (int y = 0; y < 32; y++) for (int x = 0; x < wide; x++) {
        void **m = at(x, y, AT(void *, s->world, objc_field("World", "macroTiles")), s->world);
        const uint8_t *b = m ? m[1] : NULL, *t = b ? *(const uint8_t *const *)(b + 8) : NULL;
        if (!t) continue;
        int n = 0;
        for (int i = 0; i < 1024; i++) n += t[i * 64 + 6] != 0;
        fprintf(f, "%d %d %d\n", x, y, n);
        all += n; blocks++;
    }
    fclose(f); rename(part, path);
    printf("BH_LIT: picture %lu, %d squares explored in %d loaded pieces\n", g_swaps, all, blocks);
}
static void go(const Scene *s) {
    typedef struct { int x, y; } Pos;
    extern unsigned long g_swaps;
    static bool done;
    static const char *e;
    static unsigned long at_picture;
    if (!e) { e = getenv("BH_GO") ? getenv("BH_GO") : ""; at_picture = strtoul(e, NULL, 10); }
    const char *c = strchr(e, ':');
    if (!c || done || g_swaps < at_picture) return;
    if (strchr(c, ';')) { e = strchr(c, ';') + 1; at_picture += strtoul(e, NULL, 10); } else done = true;     // ";PICTURES:X,Y": from there to the next place
    Pos to = { 0, 0 };
    const uint8_t *(*at)(int, int, void *) = (const uint8_t *(*)(int, int, void *))so_symbol_any("_Z25tileAtWorldPositionLoadediiP5World");
    if (sscanf(c + 1, "%d,%d", &to.x, &to.y) != 2) {
        int skip = strchr(c, ',') ? atoi(strchr(c, ',') + 1) : 0, wide = AT(int, s->world, objc_field("World", "worldWidthMacro")) * 32;
        Pos me = AT(Pos, s->head, objc_field("DynamicObject", "pos"));
        for (int d = 0; d < wide && !to.y; d++) for (int y = me.y + 60; y > me.y - 90; y--) {
            const uint8_t *t = at(me.x + d, y, s->world), *over = at(me.x + d, y + 1, s->world);
            if (t && over && t[0] == 3 && over[0] == 2 && skip-- <= 0) { to = (Pos){ (me.x + d) % wide, y + 2 }; break; }
        }
    }
    char (*tp)(void *, void *, Pos) = (char (*)(void *, void *, Pos))so_symbol_any("objc_msgSend");
    void *sel = ((void *(*)(const char *))so_symbol_any("sel_registerName"))("teleportToPos:");
    bool there = false;
    so_hook_arm((uintptr_t)so_symbol_any("_Z15tileIsTreeTrunkP4Tile") - 0xa11390 + 0xc8122c, (void *)yes);     // whatever he is busy with
    for (int r = 0; r < 30 && !there; r++) for (int k = 0; k < 40 && !there; k++) {          // the nearest place he can stand
        Pos p = { to.x + (k & 1 ? r : -r), to.y + 12 - k / 2 };
        const uint8_t *t = at(p.x, p.y, s->world), *under = at(p.x, p.y - 1, s->world);
        if (t && under && t[0] == 2 && under[0] != 2 && under[0] != 3 && tp(s->head, sel, p)) { there = true; to = p; }
    }
    if (there) SEND(s->world, "setFollowingBlockhead:", 1);
    printf("BH_GO: %d,%d %s\n", to.x, to.y, there ? "yes" : "no");
}
// BH_BENCH="PICTURE:N,ZOOM": opens the N-th workbench around the active Blockhead, with the camera that far away (1: as delivered).
static void open_bench(const Scene *s) {
    typedef struct { int x, y; } Pos;
    extern unsigned long g_swaps;
    static bool done;
    static unsigned from;
    const char *e = getenv("BH_BENCH"), *c = e ? strchr(e, ':') : NULL;
    if (!c || g_swaps < strtoul(e, NULL, 10)) return;
    void *dynamic = SEND(s->world, "dynamicWorld");
    if (!from) {
        from = (unsigned)g_swaps;
        double zoom = strchr(c, ',') ? atof(strchr(c, ',') + 1) : 1;
        AT(double, s->view, objc_field("GameView", "pinchScale")) = zoom; SEND(s->view, "pinchScaleChanged");
    }
    if (!done && g_swaps > from + 40) {
        done = true;
        const uint8_t *(*at)(int, int, void *) = (const uint8_t *(*)(int, int, void *))so_symbol_any("_Z25tileAtWorldPositionLoadediiP5World");
        Pos me = AT(Pos, s->head, objc_field("DynamicObject", "pos"));
        int skip = atoi(c + 1);
        for (int r = 0; r < 60; r++) for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {
            if (abs(x) != r && abs(y) != r) continue;
            const uint8_t *t = at(me.x + x, me.y + y, s->world);
            if (!t || t[3] != 46) continue;
            void *b = SEND(dynamic, "workbenchAtPos:", me.x + x, me.y + y);
            if (b && strstr(c, "list")) { const uint8_t *u = at(me.x + x, me.y + y - 1, s->world), *o = at(me.x + x, me.y + y + 1, s->world); printf("BH_BENCH: type %d at %+d,%+d, below %d, above %d\n", INT(b, "type"), x, y, u ? u[0] : -1, o ? o[0] : -1); }
            if (!b || skip-- > 0) continue;
            printf("BH_BENCH: type %d at %d,%d, he is at %d,%d\n", INT(b, "type"), me.x + x, me.y + y, me.x, me.y);
            if (strstr(c, "tap")) SEND(s->ui, "workbenchTapped:hasCancel:", b, 0); else SEND(s->ui, "showUIForTappedWorkbench:", b);          // ...,tap: first the choice, as when he uses it
            return;
        }
        printf("BH_BENCH: none\n");
    }
    if (g_swaps - from < 400 && g_swaps % 40 == 0) { const float *t = &AT(float, s->world, objc_field("World", "accurateTranslation")), *go = &AT(float, s->world, objc_field("World", "translationGoal")); printf("BH_BENCH: view at %.2f,%.2f going to %.2f,%.2f (%d), following %d, zoom %.2f\n", (double)-t[0], (double)-t[1], (double)-go[0], (double)-go[1], AT(char, s->world, objc_field("World", "translatingToGoal")), AT(char, s->world, objc_field("World", "followingBlockhead")), AT(double, s->world, objc_field("World", "pinchScale"))); }
}
// BH_STUCK=1: is there ever a moment without anything the buttons can do, a window that stays off the screen, or a view that stays away from him?
static void stuck(const Scene *s) {
    if (s->world && getenv("BH_SLEEP")) { static int was = -1; const int now = YES(s->world, "isSimulating"); extern unsigned long g_swaps; if (now != was || (now && g_swaps % 200 == 0)) printf("SIM %lu: %d, %.0f of %.0f s left, at %.1f s\n", g_swaps, now, AT(double, s->world, objc_field("World", "timeLeftToSimulate")), (double)AT(float, s->world, objc_field("World", "totalTimeToSimulate")), (double)plat_ms() / 1000); was = now; }
    extern unsigned long g_swaps;
    static int none, away, many;
    static struct { const void *o; int n; } cut[8];
    if (!getenv("BH_STUCK")) return;
    if (!s->wui) { none = away = 0; return; }
    char open[300] = "";
    static const char *(*name)(void *);
    if (!name) *(void **)&name = so_symbol_any("object_getClassName");
    void *all = AT(void *, s->ui, objc_field("UIManager", "uiViews"));
    int windows = 0;
    for (int i = 0, n = count_of(all); i < n; i++) { void *v = item_at(all, i); if (AT(char, v, objc_field("GameUIView", "displayed"))) { strcat(open, " "); strncat(open, name(v), 40); windows++; } }
    if (YES(s->ui, "gameBlockingUIDisplayed")) { strcat(open, " a whole screen"); windows++; }
    if (YES(s->world, "mapVisible")) { strcat(open, " the map"); windows++; }
    none = hints_last() || !s->head ? 0 : none + 1;
    if (none == 75 && many++ < 40) printf("STUCK %lu: the buttons have nothing to do. Open:%s; last buttons:%s\n", g_swaps, open, g_keys);
    away = windows || camera_away() || AT(char, s->world, objc_field("World", "followingBlockhead")) || !s->head ? 0 : away + 1;
    if (away == 150 && many++ < 40) printf("STUCK %lu: the view stays away from him; last buttons:%s\n", g_swaps, g_keys);
    int c;
    const Spot *p = spots(&c);
    for (int k = 0; k < 8; k++) { bool still = false; for (int i = 0; i < c; i++) still |= p[i].object == cut[k].o && p[i].shown < 0.7f; if (!still) cut[k].o = NULL; }
    for (int i = 0; i < c; i++) {
        if (p[i].world || !p[i].enabled || p[i].shown >= 0.7f) continue;
        int k = 0, f = -1;
        for (; k < 8 && cut[k].o != p[i].object; k++) if (!cut[k].o) f = k;
        if (k == 8) { if (f < 0) continue; k = f; cut[k].o = p[i].object; cut[k].n = 0; }
        if (++cut[k].n == 90 && many++ < 40) printf("STUCK %lu: %s %s is cut off (%.2f shown, at %.0f,%.0f). Open:%s\n", g_swaps, p[i].owner_class, p[i].action, (double)p[i].shown, (double)p[i].x, (double)p[i].y, open);
    }
}
// BH_RULES=1: the game's own rules for worlds, with their names and values.
static void rules(void) {
    static bool done;
    if (done || !getenv("BH_RULES")) return;
    done = true;
    const char *const names[2] = { "CUSTOM_RULE_GAME_OPTIONS", "CUSTOM_RULE_WORLD_GEN_OPTIONS" };
    static char t[60000];
    uintptr_t app = (uintptr_t)so_symbol_any("_Z17itemTypeCanBeWorn8ItemType") - 0x886fa8;
    void *cls = ((void *(*)(const char *))so_symbol_any("objc_getClass"))("NSMutableDictionary");
    static const char *const words[][2] = { { "", "" }, { "health", "infinite health" }, { "hunger", "always full" }, { "happiness", "always happy" }, { "clothing decay", "no decay" }, { "tool decay", "no decay" }, { "death", "no death" }, { "npc/mob difficulty", "passive" }, { "trade portals", "everything free" }, { "trade portal items", "all items available" }, { "trade prices", "buy and sell prices equal" }, { "pole items", "lasts forever" }, { "teleportation", "enabled" }, { "meditation", "enabled" } };
    for (unsigned k = 0; k < sizeof words / sizeof *words; k++) {
        void *d = SEND(cls, "dictionary");
        uint8_t b[64] = { 0 };
        if (k) SEND(d, "setObject:forKey:", objc_text(words[k][1]), objc_text(words[k][0]));
        ((void (*)(void *, void *, int))(app + 0x559f78))(b, d, 0);
        printf("RULE %s=%s:", words[k][0], words[k][1]);
        for (int i = 0; i < 64; i++) printf(" %d", (int8_t)b[i]);
        printf("\n");
    }
    for (int i = 0; i < 2; i++) { void **o = so_symbol_any(names[i]); printf("RULES %s: %s\n", names[i], o && *o ? text_of(SEND(*o, "description"), t, sizeof t) : "none"); }
}
// BH_DOORS="PICTURE": lists the doors near him that stand in something solid. BH_DOORS="PICTURE:X,Y": opens and closes that one, again and again.
static void doors(const Scene *s) {
    extern unsigned long g_swaps;
    static int step;
    const char *e = getenv("BH_DOORS"), *c = e ? strchr(e, ':') : NULL;
    static const uint8_t *(*at)(int, int, void *);
    static int (*solid)(const void *);
    if (!e || g_swaps < strtoul(e, NULL, 10)) return;
    if (!at) { *(void **)&at = so_symbol_any("_Z25tileAtWorldPositionLoadediiP5World"); *(void **)&solid = so_symbol_any("_Z11tileIsSolidP4Tile"); }
    void *dyn = SEND(s->world, "dynamicWorld");
    Square p = { 0, 0 };
    if (c) {
        int way = 1;                             // BH_DOORS="PICTURE:X,Y,WAY"
        sscanf(c + 1, "%d,%d,%d", &p.x, &p.y, &way);
        if (++step % 40 == 0) SEND(dyn, "setDoorAtPos:toOpen:direction:", p, step / 40 % 2, way);
        return;
    }
    if (step++) return;
    Square me = { 0, 0 };
    g_send_square(&me, s->world, SEL("activeBlockheadPos"));
    printf("DOORS: he is at %d,%d\n", me.x, me.y);
    int n = 0;
    for (int x = me.x - 90; x < me.x + 90; x++) for (int y = me.y - 60; y < me.y + 60; y++) {
        const uint8_t *t = at(x, y, s->world);
        void *d = t ? SEND(dyn, "doorAtPos:", ((Square){ x, y })) : NULL;
        if (!d) continue;
        n++;
        if (abs(x - me.x) < 12 && abs(y - me.y) < 6) printf("door %d,%d type %d open %d\n", x, y, INT(d, "itemType"), YES(d, "isOpen"));
        if ((char)solid(t)) printf("DOOR in something solid at %d,%d: tile %d back %d contents %d\n", x, y, t[0], t[1], t[3]);
    }
    printf("DOORS: %d squares with a door\n", n);
}
// BH_ALL="PICTURE[,FROM]": in a world with creative mode: takes every item there is, one after another, holds it, uses it on the marked
// square, and throws it away again. The number of the last one is in the output when something goes wrong.
static void all_items(const Scene *s) {
    extern unsigned long g_swaps;
    extern int creative_bench(const Scene *, int);
    extern void bag_empty_hand(const Scene *);
    static int at = -1, step;
    const char *e = getenv("BH_ALL");
    if (!e || g_swaps < strtoul(e, NULL, 10)) return;
    if (at < 0) at = strchr(e, ',') ? atoi(strchr(e, ',') + 1) : 0;
    if (g_swaps % 4) return;                     // some pictures between two steps
    if (step == 0) {
        const int type = creative_bench(s, at);
        if (type < 0) { printf("ALL: done, %d things\n", at); at = 1 << 20; return; }
        if (type == 0) return;
        printf("ALL %d: %d\n", at, type); fflush(stdout);
    } else if (step == 1) { PadState p = { .held = 1u << PAD_CROSS }; controls_pad(&p); }
    else if (step == 2) { PadState p = { 0 }; controls_pad(&p); }
    else if (step == 7) {
        SEND(s->head, "stopAllActions");
        if (AT(void *, s->ui, objc_field("UIManager", "worldUI"))) SEND(s->ui, "hideAnyHideableUI");
        for (int i = 1; i < 8; i++) { const int n = count_of(item_at(SEND(s->head, "inventoryItems"), i)); if (n) SEND(s->head, "removeInventoryItemsFromIndex:fromSubIndex:count:", i, -1, n); }
        at++;
    }
    step = (step + 1) % 8;
}
void bench_controls(const Scene *s) {
    rules(); nap();
    stuck(s);
    if (s->head) { lit(s); idle(s); }
    if (s->head) { go(s); lie_down(s); tire(s); open_bench(s); }
    if (s->head) { rain(); all_items(s); doors(s); }
    if (s->head) later(s);
    static const int *chest_ui, *shown, *chest;
    if (s->head) { give(s); kinds(s); }
    static bool named;
    if (getenv("BH_NAMES") && s->head && !named) {
        named = true;
        const int *isa = so_symbol_any("OBJC_IVAR_$_GameUIView.displayed");      // only to be sure the game is there
        uintptr_t app = (uintptr_t)so_symbol_any("_Z17itemTypeCanBeWorn8ItemType") - 0x886fa8;
        for (int t = 1; isa && t < 1200; t++) { char n[80]; void *str = ((void *(*)(int))(app + 0xcec8e4))(t); if (str && text_of(str, n, sizeof n)[0]) printf("ITEM %d %s\n", t, n); }
    }
    if (!g_go || !s->head) return;
    if (!chest_ui) { chest_ui = objc_field("WorldUI", "chestUI"); shown = objc_field("GameUIView", "displayed"); chest = objc_field("ChestUI", "currentChest"); }
    memset(g_count, 0, sizeof g_count);
    void *everybody = SEND(SEND(s->world, "dynamicWorld"), "blockheads"), *cu = AT(void *, s->wui, chest_ui), *c = cu && AT(char, cu, shown) ? AT(void *, cu, chest) : NULL;
    static void *last_chest;
    if (c) last_chest = c;
    for (int k = 0, n = count_of(everybody); k < n; k++) { void *all = SEND(item_at(everybody, k), "inventoryItems"); for (int i = 0; i < 8; i++) count_stack(item_at(all, i), 0); }
    void *in = last_chest ? SEND(last_chest, "inventoryItems") : NULL;     // also after it was closed
    for (int i = 0, n = count_of(in); i < n; i++) count_stack(item_at(in, i), 0);
    g_ticks++;
    if (g_have) for (int t = 0; t < 4096; t++) if (g_count[t] != g_was[t] && g_wrong++ < 40) printf("FUZZ: type %d: %d pieces, %d before; last buttons:%s\n", t, g_count[t], g_was[t], g_keys);
    memcpy(g_was, g_count, sizeof g_was);
    g_have = true;
}
static void *fuzz(void *arg) {
    extern unsigned long g_swaps;
    unsigned long at = 0;
    int seconds = 20;
    unsigned mask = 1u << PAD_CROSS | 1u << PAD_SQUARE | 1u << PAD_TRIANGLE | 1u << PAD_L | 1u << PAD_R | 1u << PAD_SELECT | 1u << PAD_CIRCLE, seed = getenv("BH_SEED") ? (unsigned)atoi(getenv("BH_SEED")) : 7;
    static const char *const names[PAD_COUNT] = { "X", "O", "Sq", "Tr", "L", "R", "St", "Se", "up", "down", "left", "right" };
    sscanf(getenv("BH_FUZZ"), "%lu,%d,%u", &at, &seconds, &mask);
    while (__atomic_load_n(&g_swaps, __ATOMIC_RELAXED) < at) plat_sleep_ms(5);
    g_go = true;
    uint64_t end = plat_ms() + (uint64_t)seconds * 1000;
    while (plat_ms() < end) {
        int b;
        seed = seed * 1103515245u + 12345u;
        unsigned r = seed >> 8;
        if (r % 100 < 55) b = PAD_UP + (int)(r / 100 % 4);
        else do { seed = seed * 1103515245u + 12345u; b = (int)((seed >> 8) % PAD_BUTTONS); if (b == PAD_CIRCLE && (seed >> 20) % 8) b = PAD_CROSS; } while (!(mask >> b & 1));
        PadState p = { .held = 1u << b }, none = { 0 };
        size_t n = strlen(g_keys);
        if (n > 300) { memmove(g_keys, g_keys + 150, n - 149); n = strlen(g_keys); }
        snprintf(g_keys + n, sizeof g_keys - n, " %s", names[b]);
        g_actions++;
        controls_pad(&p);
        unsigned long w = g_swaps;
        while (__atomic_load_n(&g_swaps, __ATOMIC_RELAXED) < w + 2 && plat_ms() < end) plat_sleep_ms(1);
        controls_pad(&none);
        w = g_swaps;
        while (__atomic_load_n(&g_swaps, __ATOMIC_RELAXED) < w + 1 && plat_ms() < end) plat_sleep_ms(1);
    }
    g_go = false;
    int total = 0, kinds = 0;
    for (int t = 0; t < 4096; t++) { total += g_was[t]; kinds += g_was[t] > 0; }
    printf("FUZZ: %d buttons, %d ticks looked at, %d times something was lost or made; %d pieces of %d kinds at the end\n", g_actions, g_ticks, g_wrong, total, kinds);
    fflush(stdout);
    return arg;
}
// BH_REOPEN=SECONDS: opens the world, plays in it at random for so long, leaves it through the pause menu, and all over again.
static void pictures(unsigned long n) { extern unsigned long g_swaps; const unsigned long w = __atomic_load_n(&g_swaps, __ATOMIC_RELAXED); while (__atomic_load_n(&g_swaps, __ATOMIC_RELAXED) < w + n) plat_sleep_ms(1); }
static void push(int b, unsigned long after) { PadState p = { .held = 1u << b }, none = { 0 }; controls_pad(&p); pictures(2); controls_pad(&none); pictures(after); }
extern void leaks_round(int round) __attribute__((weak));                    // leaks.c: what was made in earlier rounds and is still there
static void *reopen(void *arg) {
    const int seconds = atoi(getenv("BH_REOPEN"));
    unsigned seed = getenv("BH_SEED") ? (unsigned)atoi(getenv("BH_SEED")) : 7;
    pictures(60);
    for (int round = 1; ; round++) {
        for (int k = 0; !controls_in_world(); k++) { push(PAD_CROSS, 60); if (k % 8 == 7 && !controls_in_world()) push(PAD_CIRCLE, 60); }
        printf("REOPEN: in a world, round %d\n", round); fflush(stdout);
        uint64_t end = plat_ms() + (uint64_t)seconds * 1000;
        while (plat_ms() < end) {
            seed = seed * 1103515245u + 12345u;
            const unsigned r = seed >> 8;
            static const int those[] = { PAD_CROSS, PAD_CROSS, PAD_CROSS, PAD_R, PAD_L, PAD_SQUARE, PAD_TRIANGLE, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_DOWN };
            if (r % 5 == 0) { PadState p = { .lx = r & 64 ? 1 : -1 }, none = { 0 }; controls_pad(&p); pictures(20 + r % 40); controls_pad(&none); } else push(those[r / 5 % 12], 2 + r % 3);
        }
        for (int tries = 0; controls_in_world() && tries < 6; tries++) {
            for (int i = 0; i < 4; i++) push(PAD_CIRCLE, 8);
            push(PAD_START, 40);
            for (int i = 0; i < 5; i++) push(PAD_UP, 6);
            push(PAD_CROSS, 90);
        }
        printf("REOPEN: left, round %d\n", round); fflush(stdout);
        if (leaks_round) { pictures(60); leaks_round(round); }
    }
    return arg;
}
void bag_fuzz_start(void) { pthread_t t; if (getenv("BH_FUZZ")) pthread_create(&t, NULL, fuzz, NULL); if (getenv("BH_REOPEN")) pthread_create(&t, NULL, reopen, NULL); }
