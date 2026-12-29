#include "autosave.h"
#include "hud.h"
#include "ground.h"
#include "objc.h"
#include "pack.h"
#include "plist.h"
#include "../android/writer.h"
#include "../gfx/still.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT_AT 0x5c7d4cu                       // in -[World preUpdate:]: moveq r2, #61
#define NEVER 0xffff                             // pictures; the counter is set beyond it when it is time
uint32_t g_autosave_ms = 20000;                  // at most this much is lost when the console switches off (the bench changes it)
#define RESTING_MS 30000
#define SETTLED_MS 1500                          // this long after the last touch or button

static const int *g_view, *g_world, *g_counter, *g_loaded;
static bool g_ok;
static bool g_playing;                           // a world is open and loaded
bool autosave_playing(void) { return g_playing; }
static bool g_asked;                             // a save is on its way
static enum { NOT_YET, PACK, PIECES, AGAIN } g_step;                      // what is done for the next one while the game goes on
bool autosave_busy(void) { return g_step == PIECES; }
static uint32_t g_input_ms = 1;                  // when the player last did something (0 is never used)

void autosave_input(void) { __atomic_store_n(&g_input_ms, (uint32_t)plat_ms() | 1, __ATOMIC_RELAXED); }
static uint32_t since(uint32_t input, uint32_t t) { const int32_t ms = (int32_t)(t - input); return ms > 0 ? (uint32_t)ms : 0; }            // another thread may have noted it just after t
uint32_t autosave_idle_ms(void) { const uint32_t input = __atomic_load_n(&g_input_ms, __ATOMIC_RELAXED); return since(input, (uint32_t)plat_ms()); }

// Half of a save's work for the processor was turning the world's summary, with its preview picture, into XML text (base64). The
// game's own library writes the same list in its binary form as well, 10 times faster, and reads both.
#define XML 100
#define BINARY 200
static void *(*g_list_data)(void *, void *, long, uint32_t, void *);
static pthread_once_t g_lists = PTHREAD_ONCE_INIT;
static void bench_list(void *alloc, void *list, void *mine, void *error) {      // BH_LISTS=1: both ways must give a list that reads the same
    static int on = -1, times, wrong, left;
    if (on < 0) on = plat_is_bench() && getenv("BH_LISTS") != NULL;
    if (!on) return;
    void *(*read)(void *, void *, unsigned long, long *, void *) = (void *(*)(void *, void *, unsigned long, long *, void *))so_symbol_any("CFPropertyListCreateWithData");
    uint8_t (*equal)(void *, void *) = (uint8_t (*)(void *, void *))so_symbol_any("CFEqual");
    void *theirs = g_list_data(alloc, list, BINARY, 0, error);
    void *a = mine ? read(NULL, mine, 0, NULL, NULL) : NULL, *b = theirs ? read(NULL, theirs, 0, NULL, NULL) : NULL;
    times++; left += !mine; wrong += mine && (!a || !b || !equal(a, b));
    printf("BH_LISTS: %d lists, %d wrong, %d left to the original\n", times, wrong, left);
}
static void *list_data(void *alloc, void *list, long format, uint32_t options, void *error) {                // CFPropertyListCreateData
    if (format != XML && format != BINARY) return g_list_data(alloc, list, format, options, error);
    pthread_once(&g_lists, plist_setup);
    void *made = plist_data(alloc, list);
    bench_list(alloc, list, made, error);
    return made ? made : g_list_data(alloc, list, BINARY, options, error);
}
static void *(*g_read)(void *, void *, unsigned long, long *, void **);
static void *read_list(void *alloc, void *data, unsigned long options, long *format, void **error) {                                                          // CFPropertyListCreateWithData
    pthread_once(&g_lists, plist_setup);
    void *made = plist_read(alloc, data, options);
    static int check = -1, times, wrong, left;
    if (check < 0) check = plat_is_bench() && getenv("BH_LISTS") != NULL;
    if (check) {
        uint8_t (*equal)(void *, void *) = (uint8_t (*)(void *, void *))so_symbol_any("CFEqual");
        void *theirs = g_read(alloc, data, options, NULL, NULL);
        times++; left += !made; wrong += made && (!theirs || !equal(made, theirs));
        printf("BH_LISTS: %d lists read, %d wrong, %d left to the original\n", times, wrong, left);
    }
    if (made && format) *format = XML;
    return made ? made : g_read(alloc, data, options, format, error);
}
static void shorter_lists(void) {
    uint32_t *at = so_symbol_any("CFPropertyListCreateData");
    if (!at || at[0] != 0xe92d4800u || at[1] != 0xe1a0b00du) { LOGW("save", "the lists stay XML"); return; }
    g_list_data = (void *(*)(void *, void *, long, uint32_t, void *))so_hook_arm_keep((uintptr_t)at, (void *)list_data);
    at = so_symbol_any("CFPropertyListCreateWithData");
    if (!at || at[0] != 0xe92d4830u || at[1] != 0xe28db008u) { LOGW("save", "lists are read as before"); return; }
    *(void **)&g_read = so_hook_arm_keep((uintptr_t)at, (void *)read_list);
}

void autosave_setup(uintptr_t app) {
    shorter_lists();
    static const uint32_t was = 0x03a0203du, movw = 0x0300203du, now = 0x03000000u | (NEVER >> 12) << 16 | 2u << 12 | (NEVER & 0xfff);
    uint32_t *at = (uint32_t *)(app + LIMIT_AT);
    g_view = so_symbol_any("OBJC_IVAR_$_EvolutionViewController.gameView");
    g_world = so_symbol_any("OBJC_IVAR_$_GameView.world");
    g_counter = so_symbol_any("OBJC_IVAR_$_World.saveCounter");
    g_loaded = so_symbol_any("OBJC_IVAR_$_World.loadComplete");
    if (!g_view || !g_world || !g_counter || !g_loaded || (*at != was && *at != movw)) { LOGW("save", "not the code expected (%08x); the game saves every second", *at); return; }
    plat_code_write(at, &now, 4);
    plat_flush_code(at, 4);
    g_ok = true;
}

// Pieces of the ground in which only light changed (what has just been explored, too) or snow fell wait in lists of their own, and a save takes
// one of each list: enough for a game that saves every second. Here saves are further apart, so before each one those pieces move to the
// list that is saved whole. Without that, closing the app forgot what had been explored in the last minutes.
#define AT_ONCE 24
typedef struct { int x, y; } Piece;
typedef struct { Piece *first, *end, *room; } Pieces;                    // std::vector<intpair>
static bool g_more_waits;                        // more than one save should take
static void with_light(void *world) {
    static const int *dynamic, *all, *list[3];
    static bool looked;
    if (!looked) {
        looked = true;
        dynamic = objc_field("World", "dynamicWorld"); all = objc_field("DynamicWorld", "worldChangedMacroPositions");
        list[0] = objc_field("DynamicWorld", "worldChangedDontSendMacroPositions"); list[1] = objc_field("DynamicWorld", "worldChangedSendUnreliablyMacroPositions"); list[2] = objc_field("DynamicWorld", "snowChangedMacroPositions");
        if (!dynamic || !all || !list[0] || !list[1] || !list[2]) { LOGW("save", "the lists of changed pieces are not where they should be"); dynamic = NULL; }
    }
    char *d = dynamic ? *(char **)(void *)((char *)world + *dynamic) : NULL;
    g_more_waits = false;
    if (!d) return;
    const Pieces *changed = (const Pieces *)(const void *)(d + *all);
    void (*add)(void *, void *, Piece, int) = (void (*)(void *, void *, Piece, int))so_symbol_any("objc_msgSend");
    static void *sel;
    if (!sel) sel = ((void *(*)(const char *))so_symbol_any("sel_registerName"))("lightChangedAtMacroPos:sendReliably:");
    for (int k = 0; k < 3; k++) {
        Pieces *from = (Pieces *)(void *)(d + *list[k]);
        int most = k == 2 ? 4 : AT_ONCE, n = 0;                             // snow falls everywhere at once and is not worth a longer save
        Piece take[AT_ONCE];
        while (n < most && from->first + n < from->end && changed->end - changed->first + n < AT_ONCE + k) { take[n] = from->first[n]; n++; }
        if (n) { memmove(from->first, from->first + n, (size_t)((char *)from->end - (char *)(from->first + n))); from->end -= n; }
        for (int i = 0; i < n; i++) add(d, sel, take[i], 1);                // takes care of pieces that are in the list already
        g_more_waits = g_more_waits || (k < 2 && from->first < from->end);
    }
}

// ---- ahead of a save -----------------------------------------------------------------------------------------------
// The game keeps a transaction of its database open all the time and ends it with a save: what was put into it before that is on the card with
// that save, or not at all. So the pieces a save consists of go into it beforehand, a few milliseconds with every picture, by the game's own
// functions. When one of them changes after that, the game marks it again, as it does between two saves; and the save itself, which still
// writes everything that is marked before it ends the transaction, takes it once more. The end stays what it was: one step, and the last one.
#define LISTS 65                                 // of things, one for each kind; then the squares
#define PEOPLE 24                                // the Blockheads are saved together, by the save itself
#define PIECES_US 3000                           // of a picture
#define FIELDS(F) F(World, databaseEnvironment) F(World, dynamicWorld) F(World, macroTiles) F(World, client) F(World, server) F(DatabaseEnvironment, bulkTransaction) \
    F(DynamicWorld, dynamicWorldChangedMacroPositions) F(DynamicWorld, worldChangedMacroPositions)
FIELDS(DECLARE_FIELD)
static int g_marked[LISTS + 1], g_list;          // how many pieces of each kind there were when this began: each is written once
static unsigned g_calls, g_pieces;
static bool pieces_ahead(void *world) {          // called with every picture until it says true
    static void *(*tile_at)(int, int, void *, void *), *(*push)(void), (*pop)(void *);
    static int missing = -1;
    if (missing < 0) {
        missing = 0;
        FIELDS(FIND_FIELD)
        *(void **)&tile_at = so_symbol_any("_Z23macroTileAtMacroPostioniiP9MacroTileP5World");
        *(void **)&push = so_symbol_any("objc_autoreleasePoolPush"); *(void **)&pop = so_symbol_any("objc_autoreleasePoolPop");
        if (!tile_at || !push || !pop) missing++;
        if (missing) LOGW("save", "pieces are not written ahead");
    }
    static int never = -1;                       // the bench: BH_NOAHEAD=1, as it was
    if (never < 0) never = plat_is_bench() && getenv("BH_NOAHEAD") != NULL;
    if (never || missing || AT(void *, world, World_client) || AT(void *, world, World_server)) return true;
    void *d = AT(void *, world, World_dynamicWorld), *database = AT(void *, world, World_databaseEnvironment);
    if (!d || !database) return true;
    if (!AT(void *, database, DatabaseEnvironment_bulkTransaction)) return ++g_calls > 60;                  // begins with the next picture. Without it every piece would be a save of its own
    Pieces *things = &AT(Pieces, d, DynamicWorld_dynamicWorldChangedMacroPositions), *squares = &AT(Pieces, d, DynamicWorld_worldChangedMacroPositions);
    if (g_list < 0) {
        g_list = 0; g_pieces = 0;
        for (int k = 0; k <= LISTS; k++) { const Pieces *l = k < LISTS ? things + k : squares; g_marked[k] = k == PEOPLE ? 0 : (int)(l->end - l->first); }
    }
    const uint64_t until = plat_us() + PIECES_US;
    void *pool = push();
    do {
        while (g_list <= LISTS && !g_marked[g_list]) g_list++;
        if (g_list > LISTS) break;
        Pieces *l = g_list < LISTS ? things + g_list : squares;
        if (l->first >= l->end) { g_marked[g_list] = 0; continue; }
        g_marked[g_list]--;
        const Piece p = l->first[0];             // no longer marked before it is written, so that a mark made meanwhile stays
        memmove(l->first, l->first + 1, (size_t)((char *)l->end - (char *)(l->first + 1)));
        l->end--;
        void *tile = tile_at(p.x, p.y, AT(void *, world, World_macroTiles), world);
        // Not loaded at this moment: the mark goes back to the end of the list, for the save itself, which does what the game always did with it.
        if (!tile || (g_list < LISTS ? !((const char *)tile)[2] : !((void *const *)tile)[1])) { *l->end++ = p; continue; }
        if (g_list < LISTS) SEND(d, "saveDynamicObjectsForMacroTile:objectType:xPos:yPos:", tile, g_list, p.x, p.y);
        else SEND(world, "savePhysicalBlockForMacroTile:sendReliably:dontSend:onlySaveIfClientsNeedIt:", tile, 1, 0, 0);
        g_pieces++;
    } while (plat_us() < until);
    pop(pool);
    g_calls++;
    return g_list > LISTS || g_calls > 300;
}

static bool g_hurry;
void autosave_hurry(void) { __atomic_store_n(&g_hurry, true, __ATOMIC_RELEASE); }
void autosave_tick(void *controller) {
    static void *seen;
    static uint32_t saved, settled;              // when it was last asked to save; the input that save came after
    if (!g_ok || !controller) return;
    if (late_broken()) {                         // what is on the card is the last complete save; asking for more only gives errors
        static bool told;
        if (!told) ui_notice("Saving does not work", "The memory card did not take the last save. Is it full? Make some room on it and start the game again. What you do from here on is not kept.");
        told = true;
        return;
    }
    void *view = *(void **)((char *)controller + *g_view), *world = view ? *(void **)((char *)view + *g_world) : NULL;
    uint32_t t = (uint32_t)plat_ms(), input = __atomic_load_n(&g_input_ms, __ATOMIC_RELAXED);
    g_playing = world && world == seen && *((char *)world + *g_loaded);
    if (world != seen) { still_nothing(); ground_forget(); pack_forget(); g_asked = g_more_waits = false; g_step = NOT_YET; seen = world; saved = t; settled = input; return; }
    if (!world || !*((char *)world + *g_loaded)) { saved = t; return; }
    int *counter = (int *)(void *)((char *)world + *g_counter);
    if (*counter > NEVER) return;                // asked already; the world takes it with its next step, after a pause for example
    if (g_asked) { g_asked = false; pack_forget(); }
    if (__atomic_exchange_n(&g_hurry, false, __ATOMIC_ACQ_REL)) {              // at once: one longer picture, instead of a few milliseconds in many
        if (t - saved < 500) return;
        with_light(world);
        pack_forget();
        LOGI("save", "the PS button: the world is saved at once (%u ms since the last time)", t - saved);
        g_step = NOT_YET; g_asked = true; *counter = NEVER + 1; saved = t; settled = input;
        return;
    }
    const uint32_t idle = since(input, t);
    bool playing = idle < RESTING_MS;
    if (t - saved < (playing ? g_autosave_ms : RESTING_MS) && !(input != settled && idle > SETTLED_MS && t - saved > 6000) && !(g_more_waits && t - saved > 12000) && !g_hud_save) return;
    g_hud_save = false;
    if (g_step == NOT_YET) { with_light(world); g_step = PACK; }
    if (g_step == PACK) {                        // the changed squares are packed by another processor, while the game goes on
        if (!pack_ahead(world)) return;
        g_step = PIECES; g_list = -1; g_calls = 0;
    }
    if (g_step == PIECES) {                      // everything that is marked goes into the open transaction
        if (!pieces_ahead(world)) return;
        pack_forget();
        g_step = AGAIN;
    }
    if (!pack_ahead(world)) return;              // and the squares that have changed since are packed once more
    LOGD("save", "the world is saved (%u ms since the last time); %u pieces were written ahead, in %u pictures", t - saved, g_pieces, g_calls);
    g_step = NOT_YET;
    g_asked = true;
    *counter = NEVER + 1;
    saved = t;
    settled = input;
}
