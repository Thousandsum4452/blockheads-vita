// See kept.h. The game's drawing thread only.
#include "kept.h"
#include "objc.h"
#include "spots.h"
#include "../core/log.h"
#include "../gfx/queue.h"
#include "../gfx/still.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <stdio.h>
#include <stdlib.h>

bool g_kept_off;
#define MOST 96                                  // an inventory that is open has more than 40
#define OLD 4                                    // pictures; then it is drawn by the game when its turn comes
#define TOO_OLD 8                                // and now even when it is not its turn
static const int g_room[2] = { 40 * 1024, 8 * 1024 };                     // bytes on a tape: a portrait has 20 KB, a slot 4
#define BYTES 512                                // of the object: a BlockheadButton has 328, an InventoryButton 404

typedef struct { float m[16] __attribute__((aligned(8))); } Matrix;
typedef struct { float x, y; } Offset;
typedef struct { Matrix m; Offset off; float scale; } Args;
typedef struct {
    void *o;                                     // NULL: free
    uint32_t seen, drawn;                        // pictures: when it was last in one, when the game last drew it
    float dt;                                    // time that went by since then
    bool restless;                               // drawing it changed it: it is moving
    bool open;                                   // it draws others in it (a basket that is open): those are kept, each by itself
    Args a;
    GqTape *tape;
    OverlayState before, after;
    StillState still_before, still_after;
    uint8_t is[BYTES];
} Kept;
static Kept g_kept[MOST];
static uint32_t g_now = 100;
static int g_turns, g_buttons, g_buttons_now;    // how many may still be drawn because of their age in this picture; how many there were in the last one
static int g_size[2], g_time_at;                 // bytes of each kind of button; where it keeps the time of its last picture, which is always another one
static int g_flash_at[2], g_last_at;             // two numbers in them go down for ever and only mean something above zero: how bright it flashes, and pictures still to come
static KeptUse g_use;
static int g_compare = -1;                       // the bench

static void (*g_head)(void *, void *, float, Matrix) __attribute__((pcs("aapcs")));
static void (*g_slot)(void *, void *, float, Matrix, Offset, float) __attribute__((pcs("aapcs")));

static void draw(int kind, void *self, void *cmd, float dt, const Args *a) { if (kind) g_slot(self, cmd, dt, a->m, a->off, a->scale); else g_head(self, cmd, dt, a->m); }
static void copy_of(int kind, const void *o, uint8_t *to) {
    memcpy(to, o, (size_t)g_size[kind]);
    memset(to + g_time_at, 0, 8);
    int32_t *flash = (int32_t *)(void *)(to + g_flash_at[kind]), *last = (int32_t *)(void *)(to + g_last_at);          // the first is a float: below zero when its bits are
    if (*flash < 0) *flash = 0;
    if (kind && *last < 0) *last = 0;
}
static Kept *kept_of(void *o) {
    Kept *free_one = NULL;
    for (int i = 0; i < MOST; i++) {
        Kept *k = &g_kept[i];
        if (k->o == o) return k;
        if (!free_one && (!k->o || g_now - k->seen > 1)) free_one = k;
    }
    if (free_one) { gq_tape_drop(free_one->tape); *free_one = (Kept){ .o = o }; }
    return free_one;
}

// The bench, BH_KEPT=2: when a button is drawn anew although it did not change, what would have been repeated is compared with it, each on an empty screen.
void bench_same_picture(int which) __attribute__((weak));
static void bench_step(GqWord which) { bench_same_picture((int)which); }
static unsigned g_largest[2];
extern const char *bench_same_name __attribute__((weak));
static void name_it(GqWord n) { bench_same_name = (const char *)(uintptr_t)n; }
static void compare(int kind, const Kept *k, GqTape *old) {
    OverlayState o;
    const StillState s = still_state();
    if (!bench_same_picture) return;
    overlay_state(&o);
    gq_post((void *)name_it, 1, (const GqWord[]){ (GqWord)(uintptr_t)(kind ? "a slot" : "a portrait") });
    for (int i = 0; i < 2; i++) {
        gq_post((void *)bench_step, 1, (const GqWord[]){ 0 });
        overlay_state_is(&k->before); still_state_is(k->still_before); overlay_state_tell();
        gq_tape_play(i ? k->tape : old, TAPE_ALL);
        gq_post((void *)bench_step, 1, (const GqWord[]){ (GqWord)i + 1 });
    }
    overlay_state_is(&k->before); still_state_is(k->still_before); overlay_state_tell();
    overlay_state_is(&o); still_state_is(s);
}
static bool known(void) {                        // the classes can only be asked when the game runs
    static int ok = -1;
    if (ok >= 0) return ok;
    uint32_t (*size)(void *) = NULL;
    *(void **)&size = so_symbol_any("class_getInstanceSize");
    void *c[2] = { objc_class("BlockheadButton"), objc_class("InventoryButton") };
    g_time_at = objc_offset("MJButton", "lastRenderTime");
    g_flash_at[0] = objc_offset("BlockheadButton", "flashAlpha"); g_flash_at[1] = objc_offset("InventoryButton", "flashAlpha"); g_last_at = objc_offset("InventoryButton", "renderOneLastFrameCount");
    ok = g_flash_at[0] && g_flash_at[1] && g_last_at && size && c[0] && c[1] && g_time_at > 0 && !(g_time_at & 7);
    for (int i = 0; i < 2 && ok; i++) { g_size[i] = (int)size(c[i]); ok = g_size[i] > g_time_at + 8 && g_size[i] <= BYTES; }
    if (ok) LOGI("kept", "the buttons around the world are kept (%d and %d bytes)", g_size[0], g_size[1]); else LOGW("kept", "not the buttons expected (%d and %d bytes, time at %d); they are drawn as before", g_size[0], g_size[1], g_time_at);
    return ok;
}

static void render(int kind, void *self, void *cmd, float dt, const Args *a) {
    static Kept *g_inside;                       // the one that is being drawn
    Kept *k = NULL;
    if (g_inside) { gq_tape_away(); g_inside->open = true; }                 // one in another
    if (g_kept_off || !gq_on() || gq_tape_runs() || !spots_around_world() || !known() || !(k = kept_of(self))) { draw(kind, self, cmd, dt, a); return; }
    g_buttons_now++;
    const bool there = k->seen == g_now - 1;
    k->seen = g_now;
    k->dt = there ? k->dt + dt : dt;
    OverlayState now;
    const StillState still = still_state();
    uint8_t was[BYTES];
    copy_of(kind, self, was);
    overlay_state(&now);
    if (k->open) {
        Kept *outer = g_inside;
        k->open = false;                         // unless there are others in it once more
        g_inside = k;
        draw(kind, self, cmd, dt, a);
        g_inside = outer;
        gq_tape_drop(k->tape);
        k->tape = NULL; k->dt = 0; k->restless = false;
        g_use.drawn++;
        return;
    }
    if (there && k->tape && !k->restless && !memcmp(was, k->is, (size_t)g_size[kind]) && !memcmp(a, &k->a, sizeof *a) && !memcmp(&now, &k->before, sizeof now) && !memcmp(&still, &k->still_before, sizeof still) && gq_tape_good(k->tape)) {
        const uint32_t age = g_now - k->drawn;
        const bool turn = age >= OLD && g_turns > 0;
        if (!turn && age < TOO_OLD) {
            spots_note(self, a->m.m);
            gq_tape_play(k->tape, TAPE_ALL);
            overlay_state_is(&k->after);
            still_state_is(k->still_after);
            still_forget();
            g_use.repeated++;
            return;
        }
        if (turn) g_turns--;
    }
    GqTape *old = k->tape;
    if (old && (g_compare < 2 || !there || memcmp(a, &k->a, sizeof *a) || memcmp(was, k->is, (size_t)g_size[kind]) || !gq_tape_good(old))) { gq_tape_drop(old); old = NULL; }
    k->tape = NULL;
    k->a = *a; k->before = now; k->still_before = still; k->drawn = g_now;
    still_forget();                              // so that the tape has everything it needs
    const bool tape = gq_tape_begin(g_room[kind]);
    Kept *outer = g_inside;
    g_inside = k;
    const int spot = g_compare > 0 ? spots_count() : 0;
    draw(kind, self, cmd, k->dt, a);
    if (g_compare > 0) spots_check(self, a->m.m, spot);
    g_inside = outer;
    k->dt = 0;
    if (tape && !k->open && (k->tape = gq_tape_end(true))) {
        if (g_compare > 1 && old) compare(kind, k, old);
        gq_tape_play(k->tape, TAPE_ALL);
        if (gq_tape_size(k->tape) > g_largest[kind]) g_largest[kind] = gq_tape_size(k->tape);
    }
    gq_tape_drop(old);
    overlay_state(&k->after);
    k->still_after = still_state();
    copy_of(kind, self, k->is);
    k->restless = memcmp(was, k->is, (size_t)g_size[kind]) != 0;
    g_use.drawn++;
    if (g_compare > 0) {                         // the bench, BH_KEPT=1: why was it drawn?
        static int said;
        if (k->restless && said++ < 40) for (int i = 0; i < g_size[kind]; i += 4) if (memcmp(was + i, k->is + i, 4)) printf("KEPT: %s changes itself at %d: %08x -> %08x\n", class_of(self), i, *(uint32_t *)(void *)(was + i), *(uint32_t *)(void *)(k->is + i));
        if (said < 40 && !k->tape && !k->open) { said++; printf("KEPT: %s does not fit on a tape\n", class_of(self)); }
    }
}
static __attribute__((pcs("aapcs"))) void head(void *self, void *cmd, float dt, Matrix m) {                          // -[BlockheadButton renderFrame:projectionMatrix:]
    Args a;
    memset(&a, 0, sizeof a);
    a.m = m;
    render(0, self, cmd, dt, &a);
}
static __attribute__((pcs("aapcs"))) void slot(void *self, void *cmd, float dt, Matrix m, Offset off, float scale) {  // -[InventoryButton renderFrame:projectionMatrix:translationOffset:scale:]
    Args a;
    memset(&a, 0, sizeof a);
    a.m = m; a.off = off; a.scale = scale;
    render(1, self, cmd, dt, &a);
}
void kept_picture(void) {
    g_now++;
    g_buttons = g_buttons_now;
    g_buttons_now = 0;
    g_turns = (g_buttons + OLD - 1) / OLD;
}
void kept_tell(void);
void kept_tell(void) { if (g_compare > 0) printf("KEPT: the longest tapes: %u bytes for a portrait, %u for a slot\n", g_largest[0], g_largest[1]); }
KeptUse kept_use(void) { KeptUse u = g_use; g_use = (KeptUse){ 0 }; return u; }

void kept_setup(uintptr_t app) {
    if (plat_is_bench()) { if (getenv("BH_HUD_EACH")) g_kept_off = true; g_compare = getenv("BH_KEPT") ? atoi(getenv("BH_KEPT")) : 0; }
    if (g_kept_off) { LOGI("kept", "the buttons around the world are drawn anew each time, by settings.txt"); return; }
    if (*(const uint32_t *)(app + 0x6588e0) >> 16 != 0xe92d || *(const uint32_t *)(app + 0x6a7e30) >> 16 != 0xe92d) { LOGW("kept", "not the code expected; the buttons are drawn as before"); return; }
    *(void **)&g_head = so_hook_arm_keep(app + 0x6588e0, (void *)head);
    *(void **)&g_slot = so_hook_arm_keep(app + 0x6a7e30, (void *)slot);
}
