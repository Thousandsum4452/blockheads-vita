// See controls.h. The game's objects are read fresh at every tick: a world can go away at any time.
#include "away.h"
#include "controls.h"
#include "autosave.h"
#include "bag.h"
#include "quick.h"
#include "camera.h"
#include "creative.h"
#include "focus.h"
#include "graphics.h"
#include "game.h"
#include "map_save.h"
#include "hud.h"
#include "look.h"
#include "sky.h"
#include "shop.h"
#include "page.h"
#include "touch_buttons.h"
#include "warm.h"
#include "world_menu.h"
#include "scene.h"
#include "spots.h"
#include "patches.h"
#include "../audio/java_audio.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/backups_screen.h"
#include "../ui/controls_screen.h"
#include "../ui/hints.h"
#include "../ui/menus.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// ---- talking to the game -------------------------------------------------------------------------------------------------
static void *(*g_tile_at)(int, int, void *, void *);
static int (*g_solid)(const void *);
static const float *g_pixel_scale;

#define FIELDS(F) F(EvolutionViewController, gameView) F(GameView, world) F(GameView, pinchScale) F(World, dpadDirectControlDisabled) F(DPad, world) F(World, uiManager) F(World, pauseIdleTimer) F(World, dynamicWorld) F(World, macroTiles) \
    F(World, worldWidthMacro) F(World, tapProjectionMatrix) F(World, tapModelviewMatrix) F(World, tapViewport) \
    F(UIManager, worldUI) F(UIManager, dpad) F(UIManager, pauseUI) F(UIManager, cameraUI) F(UIManager, jetPackUI) F(WorldUI, jetPackButton) F(WorldUI, chestUI) F(GameUIView, displayed) F(WorldUI, blockheadButtons) F(WorldUI, blockheadMapButtons) F(MJView, frame) F(WorldUI, selectedBlockheadIndex) \
    F(DPad, displayed) F(DPad, windowInfo) F(DPad, rightSide) F(DPad, touchIndex) F(DPad, leftPressed) F(DPad, rightPressed) F(DPad, upPressed) F(DPad, downPressed) F(DPad, currentlyInUse) F(DPad, motionFractions) \
    F(PauseUI, achievementsButton) F(World, tutorial) F(Tutorial, state) F(Tutorial, timer) F(DynamicObject, floatPos)
FIELDS(DECLARE_FIELD)

static Square g_head_at;                         // where the Blockhead was at the last tick
static bool g_ok;
bool controls_ready(void) { return g_ok; }
static bool g_in_world;
static void *g_world;
void *controls_world(void) { return g_world; }
bool controls_in_world(void) { return __atomic_load_n(&g_in_world, __ATOMIC_RELAXED); }

// ---- input ------------------------------------------------------------------------------------------------------------------
static PadState g_pad;                           // written by the input loop; a torn read between two sticks does no harm
static uint32_t g_down;                          // pressed since the last tick, so that a very short press is not missed
void controls_pad(const PadState *p) {
    uint32_t was = __atomic_load_n(&g_pad.held, __ATOMIC_RELAXED);
    g_pad.lx = p->lx; g_pad.ly = p->ly; g_pad.rx = p->rx; g_pad.ry = p->ry;
    __atomic_fetch_or(&g_down, p->held & ~was, __ATOMIC_RELEASE);
    __atomic_store_n(&g_pad.held, p->held, __ATOMIC_RELEASE);
    if (p->held || p->lx || p->ly || p->rx || p->ry) autosave_input();
}
static Dir direction(const PadState *p, Move what) {                      // everything that is set to "what", added up
    Dir d = { 0, 0 };
    const Dir from[DIR_COUNT] = { { p->lx, p->ly }, { p->rx, p->ry }, { (float)(p->held >> PAD_RIGHT & 1) - (float)(p->held >> PAD_LEFT & 1), (float)(p->held >> PAD_UP & 1) - (float)(p->held >> PAD_DOWN & 1) } };
    for (int i = 0; i < DIR_COUNT; i++) if (g_layout.dir[i] == what) { d.x += from[i].x; d.y += from[i].y; }
    d.x = fmaxf(-1, fminf(1, d.x)); d.y = fmaxf(-1, fminf(1, d.y));
    return d;
}

bool pad_steps(Steps *st, const Scene *s, int *dx, int *dy) {
    uint32_t arrows = s->pad.held | s->down;                               // a very short press counts as well
    int x = (int)(arrows >> PAD_RIGHT & 1) - (int)(arrows >> PAD_LEFT & 1), y = (int)(arrows >> PAD_DOWN & 1) - (int)(arrows >> PAD_UP & 1);
    if (!x && !y) {                              // the stick, one way at a time
        float ax = fabsf(s->pad.lx), ay = fabsf(s->pad.ly), from = st->x || st->y ? 0.4f : 0.55f;
        if (ax > from && ax >= ay) x = s->pad.lx > 0 ? 1 : -1; else if (ay > from) y = s->pad.ly > 0 ? -1 : 1;
    }
    *dx = x; *dy = y;
    if (!x && !y) { st->x = st->y = 0; return false; }
    if (x != st->x || y != st->y) { st->x = x; st->y = y; st->wait = 0.34f; return true; }
    if ((st->wait -= s->dt) > 0) return false;
    st->wait = 0.11f;
    return true;
}
static void *sound_named(const char *name) {
    static void *(*get)(const char *), *manager;
    if (!get) *(void **)&get = so_symbol_any("objc_getClass");
    if (!manager) manager = get ? get("MJSoundManager") : NULL;
    void *all = manager ? SEND(manager, "instance") : NULL, *text = all ? objc_text(name) : NULL, *multi = text ? SEND(all, "multiSoundNamed:", text) : NULL;
    if (text) SEND(text, "release");
    return multi;
}
bool game_sound_ready(const char *name) { return sound_named(name) != NULL; }
void game_sound(const char *name, float pitch) {
    void *multi = sound_named(name), *sound = multi ? SEND(multi, "sound") : NULL;
    if (sound) SEND(sound, "setPitch:", bits(pitch));
    if (multi) SEND(multi, "play");
}
float pulse(void) { return 0.5f + 0.5f * sinf((float)(plat_us() % 1100000) / 1100000.0f * 6.2831853f); }

static int world_width(void *world) { return AT(int, world, World_worldWidthMacro) * 32; }

// ---- walking: the game's own on-screen arrows are pressed -------------------------------------------------------------------
#define OUR_FINGER 77                            // the "finger" on them; real ones are 0 to 7
static bool g_walking, g_touch_used = true;      // g_touch_used: the last thing used was the screen

static void arrows_set(void *dpad, bool in_use, float x, float y) {
    AT(int, dpad, DPad_touchIndex) = in_use ? OUR_FINGER : -1;
    AT(char, dpad, DPad_leftPressed) = in_use && x < 0; AT(char, dpad, DPad_rightPressed) = in_use && x > 0;
    AT(char, dpad, DPad_downPressed) = in_use && y < 0; AT(char, dpad, DPad_upPressed) = in_use && y > 0;
    AT(float, dpad, DPad_motionFractions) = x * 1.3f;                     // the arrows give -1.3 to 1.3
    (&AT(float, dpad, DPad_motionFractions))[1] = y * 1.3f;
    AT(char, dpad, DPad_currentlyInUse) = in_use;
}
// Which way the stick means. Near an axis only that axis counts, so that climbing a ladder is not disturbed by a thumb that is a
// little to one side; and once under way a direction holds until the stick has clearly left it.
static Dir intended(Dir d) {
    static bool h, v;
    float ax = fabsf(d.x), ay = fabsf(d.y);
    h = ax > (h ? 0.22f : 0.35f);
    v = ay > (v ? 0.32f : 0.45f);
    if (h && v) { if (ax > ay * 1.8f) v = false; else if (ay > ax * 1.8f) h = false; }
    return (Dir){ h ? d.x : 0, v ? d.y : 0 };
}
// The game wants an exact answer from a thumb on a cliff: pushed sideways he just hangs there, pushed up he stops below the edge.
// When he has not moved for a moment, sideways therefore also lets him down, and up also takes him over the edge.
static bool solid(void *world, int x, int y) { void *t = g_tile_at(x, y, AT(void *, world, World_macroTiles), world); return t && (char)g_solid(t); }
// Ladders: on one the arrows climb. But beside one, up and down do nothing. So pushed up or down there he takes the step to the
// side first; the arrows are let go as soon as he moves, or he would already be on his next step, off the other side. On a ladder a thumb that is a little to one side does not push him off again.
static bool ladder(void *world, int x, int y) {
    enum { CONTENTS = 11, LADDER = 0x42 };
    int w = world_width(world);
    void *all = AT(void *, world, World_dynamicWorld);
    if (!all || w <= 0 || y < 0 || y > 1023 || !SEND(all, "ladderAtPos:", (Square){ x = ((x % w) + w) % w, y })) return false;
    uint8_t *t = g_tile_at(x, y, AT(void *, world, World_macroTiles), world);
    if (t && !t[CONTENTS]) t[CONTENTS] = LADDER;                           // the big test world of 0.3.0 had ladders without it: nobody could climb them
    return true;
}
static bool to_ladder(void *world, void *head, Dir *d, Square at, float dt) {
    static float from, left;                     // where he was when the step was asked for; seconds left for it
    static Square on;
    float x = AT(float, head, DynamicObject_floatPos);
    if (!d->y) { left = 0; return false; }
    int below = at.y - 1;
    bool up = d->y > 0, here = ladder(world, at.x, at.y), over = ladder(world, at.x, at.y + 1);
    if (here || (!up && ladder(world, at.x, below))) {
        if (fabsf(d->x) < fabsf(d->y) * 1.2f) d->x = 0;
        return !up || over;                      // at its top: over the edge with the other help
    }
    for (int to = 1; to >= -1; to -= 2) {
        if (d->x * (float)to < 0 || solid(world, at.x + to, at.y)) continue;
        if (!ladder(world, at.x + to, at.y) && (up || !ladder(world, at.x + to, below))) continue;
        if (left > 0 && on.x == at.x && on.y == at.y) {
            left -= dt;
            *d = (Dir){ fabsf(x - from) > 0.02f ? 0 : (float)to, 0 };
        } else { from = x; on = at; left = 0.8f; *d = (Dir){ (float)to, 0 }; }
        return true;
    }
    return false;
}
static Dir helped(void *world, Dir d, Square at, float dt) {
    static Square was;
    static float still;
    static int way;
    static bool helping;
    int now = (d.x > 0 ? 1 : d.x < 0 ? 2 : 0) | (d.y > 0 ? 4 : d.y < 0 ? 8 : 0);
    if (now != way) { way = now; still = 0; helping = false; }
    if (at.x != was.x || at.y != was.y) { was = at; still = 0; } else still += dt;
    if (!now || (still < 0.3f && !helping)) return d;
    helping = false;
    if (d.x && !d.y && !solid(world, at.x, at.y - 1)) { helping = true; return (Dir){ d.x, -1 }; }
    if (d.y > 0 && !d.x) for (int s = -1; s <= 1; s += 2)
        if (solid(world, at.x + s, at.y) && !solid(world, at.x + s, at.y + 1) && !solid(world, at.x + s, at.y + 2)) { helping = true; return (Dir){ (float)s, 1 }; }
    return d;
}
static bool project(void *world, float x, float y, float out[2]);
static float from_middle(void *world) {          // where he is on the screen: 0 in the middle, 1 near the edge, at most 9
    float p[2], best = 9;
    for (int k = -1, w = world_width(world); k <= 1; k++) if (project(world, (float)(g_head_at.x + k * w) + 0.5f, (float)g_head_at.y + 0.5f, p)) best = fminf(best, fmaxf(fabsf(p[0]) / 0.75f, fabsf(p[1]) / 0.9f));
    return best;
}
static struct { void *world; char off; } g_lent;  // while he walks: what the game's own switch for the arrows really says
static void give_back(void *world) { if (world && g_lent.world == world) AT(char, world, World_dpadDirectControlDisabled) = g_lent.off; g_lent.world = NULL; }
static bool arrows_off(void *world) { return world && (g_lent.world == world ? g_lent.off : AT(char, world, World_dpadDirectControlDisabled)); }
static void walk(void *world, void *ui, void *head, Dir d, bool able, float dt) {
    void *dpad = AT(void *, ui, UIManager_dpad);
    if (!dpad) { g_walking = false; return; }
    d = intended(able ? d : (Dir){ 0, 0 });
    int finger = AT(int, dpad, DPad_touchIndex);
    const float *arrows = &AT(float, dpad, DPad_motionFractions);
    // A finger on the arrows: the game moves the view as far as he goes, so one who was out of the picture would stay out of it.
    if (finger != OUR_FINGER && AT(char, dpad, DPad_currentlyInUse) && (arrows[0] || arrows[1]) && from_middle(world) > 1 && !YES(world, "followingBlockhead")) camera_follow(world);
    if (!d.x && !d.y) {
        if (g_walking && finger == OUR_FINGER) arrows_set(dpad, false, 0, 0);
        g_walking = false;
        give_back(world);
        return;
    }
    if (finger != OUR_FINGER && AT(char, dpad, DPad_currentlyInUse)) return;                  // a real finger has them
    if (!g_walking) {
        g_touch_used = false;
        if (!YES(world, "dpadControl")) { LOGI("controls", "the game's ride control is the arrows now: this port has no tilting"); SEND(world, "setDpadControl:", 1); }
        // Walking goes by way of the arrows, also when he switched them off (Options, Control options, "Blockhead D-pad"). So that switch is only lent, and
        // never saved: until 0.10.3 it was put back on for good here, and the arrows were on the screen again as soon as he had walked with a stick.
        if (g_lent.world != world) { g_lent.world = world; g_lent.off = AT(char, world, World_dpadDirectControlDisabled); }
        AT(char, world, World_dpadDirectControlDisabled) = 0;
        if (YES(head, "hasActions")) SEND(head, "stopAllActions");        // what was asked for before is given up: the player takes over
        // The view follows. Without this the game only moves the view as far as he moves, and he ends up at its edge.
        if (!YES(world, "followingBlockhead")) camera_follow(world);
    }
    g_walking = true;
    if (!to_ladder(world, head, &d, g_head_at, dt)) d = helped(world, d, g_head_at, dt);
    arrows_set(dpad, d.x || d.y, d.x, d.y);
}

// ---- the marker ----------------------------------------------------------------------------------------------------------------
static struct { bool on; Square at; enum { MARK_WALK, MARK_WORK, MARK_NO } what; int kind, check; float corner[4][2]; float tx, ty; bool visible; } g_mark;
static bool g_items_right = true;                // the side the inventory is on
static float g_settle;                           // seconds the view gets to come back to him, before the marker is brought to where the view is

static bool project_deep(void *world, float x, float y, float z, float out[2]) {                // world to screen, -1..1; as the game drew it last. z: 0 the front of the blocks, -1 their back
    const float *mv = &AT(float, world, World_tapModelviewMatrix), *pr = &AT(float, world, World_tapProjectionMatrix);
    float e[4], c[4];
    for (int i = 0; i < 4; i++) e[i] = mv[i] * x + mv[4 + i] * y + mv[8 + i] * z + mv[12 + i];
    for (int i = 0; i < 4; i++) c[i] = pr[i] * e[0] + pr[4 + i] * e[1] + pr[8 + i] * e[2] + pr[12 + i] * e[3];
    if (!(c[3] > 0.0001f)) return false;
    out[0] = c[0] / c[3]; out[1] = c[1] / c[3];
    return true;
}
static bool project(void *world, float x, float y, float out[2]) { return project_deep(world, x, y, 0, out); }
// Where the marked square is on the screen. The world is a ring: the turn nearest to the middle counts.
static bool place(void *world) {
    float best = 1e9f, x = 0, p[2];
    int w = world_width(world);
    g_mark.visible = false;
    for (int k = -1; k <= 1; k++) if (project(world, (float)(g_mark.at.x + k * w) + 0.5f, (float)g_mark.at.y + 0.5f, p) && fabsf(p[0]) < best) { best = fabsf(p[0]); x = (float)(g_mark.at.x + k * w); }
    if (best > 1e8f) return false;
    static const float corner[4][2] = { {0, 0}, {1, 0}, {1, 1}, {0, 1} };
    for (int i = 0; i < 4; i++) if (!project(world, x + corner[i][0], (float)g_mark.at.y + corner[i][1], g_mark.corner[i])) return false;
    project(world, x + 0.5f, (float)g_mark.at.y + 0.5f, p);
    const int *view = &AT(int, world, World_tapViewport);
    g_mark.tx = ((float)view[0] + (p[0] + 1) / 2 * (float)view[2]) / *g_pixel_scale;
    g_mark.ty = ((float)view[1] + (p[1] + 1) / 2 * (float)view[3]) / *g_pixel_scale;
    float left = g_items_right ? -0.99f : -0.80f, right = g_items_right ? 0.80f : 0.99f;       // not under the inventory
    return g_mark.visible = p[0] > left && p[0] < right && fabsf(p[1]) < 0.98f;
}
static Square clean(void *world, Square s) {
    int w = world_width(world);
    if (w > 0) s.x = ((s.x % w) + w) % w;
    s.y = s.y < 0 ? 0 : s.y > 1019 ? 1019 : s.y;
    return s;
}
static bool move_mark(void *world, int dx, int dy) {                      // stays on the screen
    Square was = g_mark.at;
    bool seen = place(world);
    g_mark.at = clean(world, (Square){ was.x + dx, was.y + dy });
    if (!place(world) && seen) { g_mark.at = was; place(world); return false; }
    g_mark.check = 0;
    return true;
}
// The view has moved on without it: to the nearest square that is no further from the middle than that (1: the edge of the screen).
static void mark_into_view(void *world, float far_x, float far_y) {
    for (int i = 0; i < 80; i++) {
        float p[2] = { 0, 0 }, best = 1e9f;
        int w = world_width(world);
        for (int k = -1; k <= 1; k++) { float q[2]; if (project(world, (float)(g_mark.at.x + k * w) + 0.5f, (float)g_mark.at.y + 0.5f, q) && fabsf(q[0]) < best) { best = fabsf(q[0]); p[0] = q[0]; p[1] = q[1]; } }
        if (best > 1e8f) return;
        const float mid = g_items_right ? -0.09f : 0.09f, dx = p[0] - mid, dy = p[1];
        Square to = g_mark.at;
        if (fabsf(dx) > far_x) to.x += dx > 0 ? -1 : 1;
        if (fabsf(dy) > far_y) to.y += dy > 0 ? -1 : 1;
        if (fabsf(dx) > 4 || fabsf(dy) > 4) to = camera_middle(world);     // far behind
        if (to.x == g_mark.at.x && to.y == g_mark.at.y) break;
        g_mark.at = clean(world, to);
        g_mark.check = 0;
    }
    place(world);
}
static void mark_home(void *world) {             // beside the Blockhead, where the view is
    g_mark.on = true;
    g_mark.check = 0;
    g_mark.at = clean(world, (Square){ g_head_at.x + 1, g_head_at.y });
    if (camera_away() && !place(world)) g_mark.at = clean(world, camera_middle(world));          // the player looks somewhere else: there
}
// Paint also goes on the sides of a block, where one can see them: with a finger on that side. For the marker that is the empty square beside
// the block: the floor under it first, then the walls beside it and what is above, whichever still takes this paint. tap: where that finger goes.
static int side_to_paint(void *world, void *head, float tap[2]) {
    enum { PAINT = 103, STRIPPER = 104 };
    void *held = SEND(head, "currentItem");
    const int type = held ? INT(held, "itemType") : 0, w = world_width(world), *view = &AT(int, world, World_tapViewport);
    if ((type != PAINT && type != STRIPPER) || w <= 0 || solid(world, g_mark.at.x, g_mark.at.y)) return 0;
    static const struct { int dx, dy, face; float x, y; } sides[4] = { { 0, -1, 3, 0.5f, 0 }, { -1, 0, 2, 0, 0.5f }, { 1, 0, 1, 1, 0.5f }, { 0, 1, 4, 0.5f, 1 } };             // the game's numbers for the faces
    float best = 1e9f, left = 0, p[2], q[2];
    for (int k = -1; k <= 1; k++) if (project(world, (float)(g_mark.at.x + k * w) + 0.5f, (float)g_mark.at.y + 0.5f, p) && fabsf(p[0]) < best) { best = fabsf(p[0]); left = (float)(g_mark.at.x + k * w); }
    for (int i = 0; i < 4; i++) {
        const Square of = clean(world, (Square){ g_mark.at.x + sides[i].dx, g_mark.at.y + sides[i].dy });
        const float x = left + sides[i].x, y = (float)g_mark.at.y + sides[i].y;
        char full = 0;
        if (!solid(world, of.x, of.y) || !project(world, x, y, p) || !project_deep(world, x, y, -0.5f, q)) continue;
        if ((q[0] - p[0]) * (float)-sides[i].dx * 480 + (q[1] - p[1]) * (float)-sides[i].dy * 272 < 2) continue;                // it looks the other way
        void *tile = g_tile_at(of.x, of.y, AT(void *, world, World_macroTiles), world);
        const int kind = tile ? (int)(intptr_t)SEND(head, "currentInteractionTypeForTile:atPos:pickupRejectedDueToInventoryFull:includeActions:faceIndex:allowProtectedActions:", tile, of, &full, 1, sides[i].face, 1) : 0;
        if (!kind) continue;
        tap[0] = ((float)view[0] + (q[0] + 1) / 2 * (float)view[2]) / *g_pixel_scale;
        tap[1] = ((float)view[1] + (q[1] + 1) / 2 * (float)view[3]) / *g_pixel_scale;
        return kind;
    }
    return 0;
}
// What a tap there would do: work for the held item, or only a walk to that place.
static void look_at_square(void *world, void *head) {
    if (g_mark.check-- > 0) return;
    g_mark.check = 10;
    void *tile = g_tile_at(g_mark.at.x, g_mark.at.y, AT(void *, world, World_macroTiles), world);
    char full = 0;
    if (!head) { g_mark.what = MARK_WORK; g_mark.kind = 0; return; }
    int kind = tile ? (int)(intptr_t)SEND(head, "currentInteractionTypeForTile:atPos:pickupRejectedDueToInventoryFull:includeActions:faceIndex:allowProtectedActions:",
                                                  tile, g_mark.at, &full, 1, -1, 1) : 0;
    float side[2];
    if (!kind && !full) kind = side_to_paint(world, head, side);
    static int said = -1;
    if (kind != said) { said = kind; LOGD("controls", "square %d,%d: interaction %d%s", g_mark.at.x, g_mark.at.y, kind, full ? ", inventory full" : ""); }
    g_mark.kind = kind;
    g_mark.what = full ? MARK_NO : kind ? MARK_WORK : MARK_WALK;
}
static void use_square(void *world, void *ui, void *head) {
    void *dpad = AT(void *, ui, UIManager_dpad);
    if (!g_mark.visible) return;
    float side[2] = { g_mark.tx, g_mark.ty };
    if (head) side_to_paint(world, head, side);
    uint32_t x = bits(side[0]), y = bits(side[1]);
    if (YES(ui, "touchIsInUI:", x, y) && !(dpad && YES(dpad, "touchIsInUI:", x, y))) { LOGD("controls", "square under a button: not used"); return; }
    LOGD("controls", "use square %d,%d", g_mark.at.x, g_mark.at.y);
    g_settle = 2.5f;                             // a window that opens now moves the view
    SEND(world, "tap:", x, y);
    g_mark.check = 0;
}

// One step at once, then after a moment a steady run; faster the further the stick is pushed. speed: a stick's, 1 for the D-pad.
static int g_steps_made;
static void mark_by(void *world, Dir d, float speed, float dt) {
    static float wait;
    static int sx, sy;
    int nx = d.x > 0.4f ? 1 : d.x < -0.4f ? -1 : 0, ny = d.y > 0.4f ? 1 : d.y < -0.4f ? -1 : 0;
    g_steps_made = 0;
    if (!nx && !ny) { sx = sy = 0; return; }
    if (!g_mark.on || (!g_mark.visible && g_settle <= 0 && !place(world))) { mark_home(world); g_touch_used = false; sx = nx; sy = ny; wait = 0.3f; return; }
    g_touch_used = false;
    if (nx != sx || ny != sy) { bool more = (nx && !sx && ny == sy) || (ny && !sy && nx == sx); wait = more && (sx || sy) ? wait : 0.26f; sx = nx; sy = ny; g_steps_made += move_mark(world, nx, ny); return; }
    if ((wait -= dt) > 0) return;
    wait = (0.075f + 0.09f * (1 - fmaxf(fabsf(d.x), fabsf(d.y)))) / speed;
    if (move_mark(world, nx, ny) || (nx && ny && (move_mark(world, nx, 0) || move_mark(world, 0, ny)))) g_steps_made++;
}

// ---- zoom ----------------------------------------------------------------------------------------------------------------------
// The game rests at 0.5, 1 (as delivered), 1.5, 2, 3 and 8 (the map). This goes 1, 2, map, and back.
static float g_zoom_to;
static void zoom_next(void *view) {
    double z = AT(double, view, GameView_pinchScale);
    g_zoom_to = z < 0.9 ? 1 : z < 1.9 ? 2 : z < 6 ? 8 : 1;
    LOGD("controls", "zoom from %.2f to %.2f", z, (double)g_zoom_to);
}
static void zoom_photo(void *view) {             // while a photo is made: not as far as the map
    double z = AT(double, view, GameView_pinchScale);
    g_zoom_to = z < 0.75 ? 1 : z < 1.25 ? 1.5f : z < 1.75 ? 2 : z < 2.5 ? 3 : 0.5f;
}
static void zoom_on(void *view, float dt) {      // glides there in about a third of a second
    double *z = &AT(double, view, GameView_pinchScale);
    if (g_zoom_to <= 0) return;
    *z *= pow((double)g_zoom_to / *z, (double)fminf(1, dt * 12));
    if (fabs(*z - (double)g_zoom_to) < 0.02 * (double)g_zoom_to) { *z = (double)g_zoom_to; g_zoom_to = 0; }
    SEND(view, "pinchScaleChanged");
}

static bool g_new_world;                         // it has just been opened
static bool g_was_away, g_was_map;               // the last tick was in a window or the inventory, or on the map
// ---- one tick ---------------------------------------------------------------------------------------------------------------------
static void chosen(Scene *s) {                   // another item in the hand: the game shows its own "eat" or "wear" for it
    SEND(s->ui, "toolWasTapped:", 0);
    game_sound("littlePop.wav", 1);
}
static bool both_item_buttons(const Scene *s) {  // the ones for "next" and "previous" together
    uint32_t next = 0, prev = 0;
    for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_ITEM_NEXT) next |= 1u << i; else if (g_layout.button[i] == ACT_ITEM_PREV) prev |= 1u << i;
    uint32_t on = s->pad.held | s->down;
    return (on & next) && (on & prev);
}
int controls_heads(const Scene *s) {               // there are more buttons than Blockheads; the rest is not shown
    int b = count_of(AT(void *, s->wui, WorldUI_blockheadButtons)), n = count_of(SEND(SEND(s->world, "dynamicWorld"), "blockheads"));
    return b < n ? b : n;
}
bool controls_other_head(const Scene *s, int step) {                      // the marker comes along: see world_tick()
    int n = controls_heads(s);
    if (n < 2) return false;
    LOGD("controls", "Blockhead %d of %d, going by %d", AT(int, s->wui, WorldUI_selectedBlockheadIndex), n, step);
    SEND(s->wui, "selectBlockheadButtonAtIndex:", ((AT(int, s->wui, WorldUI_selectedBlockheadIndex) + step) % n + n) % n);
    game_sound("littlePop.wav", 1);
    return true;
}
void controls_head_page(const Scene *s) {        // as a tap on his picture: his page opens, or closes
    void *b = item_at(AT(void *, s->wui, WorldUI_blockheadButtons), AT(int, s->wui, WorldUI_selectedBlockheadIndex));
    if (b) SEND(s->wui, "blockheadButton:", b);
}
static bool has_slots(const Scene *s) { return YES(s->wui, "uiShouldBeDisplayedForCurrentBlockhead"); }                  // not while he comes back from the dead or is on a trade mission: then he can be told nothing either
// The jet pack he wears has a button of its own beside the hand, for its fuel and for flying freely. "Use" does that when what he holds has no use.
static bool jet_pack(const Scene *s, bool only_look) {
    if (!spot_of(AT(void *, s->wui, WorldUI_jetPackButton))) return false;
    void *window = AT(void *, s->ui, UIManager_jetPackUI);
    if (only_look) return true;
    if (window && AT(char, window, GameUIView_displayed)) focus_hide(s); else SEND(s->ui, "showJetPackUIForActiveBlockhead");
    return true;
}
static bool act(Action a, Scene *s) {            // in a world, nothing in the way
    if (s->head && (a == ACT_ITEM_PREV || a == ACT_ITEM_NEXT || a == ACT_ITEM_OPEN || a == ACT_ITEM_USE) && !has_slots(s)) return true;
    switch (a) {
    case ACT_USE: if (g_mark.on) { if (g_mark.visible) focus_clear(s); use_square(s->world, s->ui, s->head); } else mark_home(s->world); break;
    case ACT_CANCEL: if (focus_close_window(s, false)) { g_was_away = true; break; } if (YES(s->head, "hasActions")) SEND(s->head, "stopAllActions"); else if (camera_away()) camera_home(s); else g_mark.on = false; break;
    case ACT_ITEM_PREV: case ACT_ITEM_NEXT:
        if (both_item_buttons(s)) { bag_empty_hand(s); chosen(s); }
        else if (bag_next(s, a == ACT_ITEM_NEXT ? 1 : -1)) chosen(s);
        break;
    case ACT_ITEM_OPEN: if (creative_world()) creative_show(s, false); else bag_open(s); break;
    case ACT_ITEM_USE:
        if (!YES(s->ui, "useButtonVisibleAndEnabled")) SEND(s->ui, "toolWasTapped:", 0);                     // after a photo, for example, it is gone until the item is tapped again
        if (YES(s->ui, "useButtonVisibleAndEnabled")) SEND(s->ui, "useButtonTapped"); else jet_pack(s, false);
        break;
    case ACT_PAUSE: SEND(s->world, "pauseButtonTapped"); break;
    case ACT_ZOOM: zoom_next(s->view); break;
    case ACT_HOME: camera_home(s); mark_home(s->world); break;
    case ACT_NEXT_HEAD: controls_other_head(s, 1); break;
    case ACT_HEAD_PAGE: controls_head_page(s); break;
    default: return false;
    }
    return true;
}

// ---- holding a button ------------------------------------------------------------------------------------------------------------
// The inventory's button, held: his page. A button for items, held: another Blockhead. A ring around its sign fills up meanwhile.
// An item changes as soon as its button goes down and is put back when it turns out to be held; the inventory waits for the release.
#define HOLD_S 0.6f
#define RING_S 0.15f                             // a short press shows no ring
enum { HOLD_NONE, HOLD_PAGE, HOLD_NEXT, HOLD_PREV };
static struct { int button, what; float t; unsigned tick; } g_hold = { -1, 0, 0, 0 };
static unsigned g_tick;
static int hold_of(const Scene *s, Action a) {
    if (!s->head) return HOLD_NONE;
    if (a == ACT_ITEM_OPEN) return g_layout.page == PAGE_HOLD ? HOLD_PAGE : HOLD_NONE;
    if ((a != ACT_ITEM_NEXT && a != ACT_ITEM_PREV) || (g_layout.heads != HEADS_HOLD && g_layout.heads != HEADS_BOTH) || controls_heads(s) < 2) return HOLD_NONE;
    return a == ACT_ITEM_NEXT ? HOLD_NEXT : HOLD_PREV;
}
static bool hold_tick(Scene *s) {                // true: it has done something
    int i = g_hold.button, what = g_hold.what;
    if (i < 0) return false;
    if (g_hold.tick != g_tick - 1 || (what != HOLD_PAGE && both_item_buttons(s))) { g_hold.button = -1; return false; }                 // a window was in between
    g_hold.tick = g_tick;
    if (!(s->pad.held >> i & 1)) {               // let go
        g_hold.button = -1;
        return what == HOLD_PAGE && act(ACT_ITEM_OPEN, s);
    }
    g_hold.t += s->dt;
    if (g_hold.t < HOLD_S) { if (g_hold.t > RING_S) hint_ring(i, (g_hold.t - RING_S) / (HOLD_S - RING_S)); return false; }
    g_hold.button = -1;
    if (what == HOLD_PAGE) { controls_head_page(s); return true; }
    bag_undo_next(s);
    return controls_other_head(s, what == HOLD_NEXT ? 1 : -1);
}
static bool press_button(int i, Scene *s) {
    Action a = g_layout.button[i];
    int what = hold_of(s, a);
    if (what) { g_hold.button = i; g_hold.what = what; g_hold.t = 0; g_hold.tick = g_tick; }
    return what == HOLD_PAGE || act(a, s);
}
static const char *use_words(void *ui) {        // what the game calls it: "EAT", "PUT ON" ...
    static char t[28];
    text_of(SEND(ui, "useButtonTitle"), t, sizeof t);
    for (int i = 1; t[i]; i++) if (t[i] >= 'A' && t[i] <= 'Z') t[i] = (char)(t[i] + 32);
    return t[0] ? t : "Use";
}
// The game takes its "EAT" away with the little window about his needs, but the button still does it. So what it said stays for as long as he holds the same.
static const char *use_hint(const Scene *s) {
    static int type;
    static char said[28];
    void *held = SEND(s->head, "currentItem");
    const int now = held ? INT(held, "itemType") : 0;
    if (YES(s->ui, "useButtonVisibleAndEnabled")) { type = now; snprintf(said, sizeof said, "%s", use_words(s->ui)); return said; }
    if (now != type) { type = now; said[0] = 0; }
    return now && said[0] ? said : NULL;
}
static void world_hints(const Scene *s) {
    enum { KINDS = 25 };                         // the game's numbers for what can be done with a square
    static const char *const kinds[KINDS] = { [1] = "Dig", [2] = "Place", [3] = "Place", [5] = "Open", [6] = "Plant", [15] = "Paint", [23] = "Pick", [24] = "Dig the wall" };
    static const char *const words[ACT_COUNT] = { [ACT_ITEM_OPEN] = "Inventory", [ACT_NEXT_HEAD] = "Next Blockhead", [ACT_HEAD_PAGE] = "Player menu" };
    bool busy = YES(s->head, "hasActions");
    if (!s->head) { for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_USE) hint(i, "Use the portal"); return; }
    const bool slots = has_slots(s), riding = SEND(s->head, "rideObject") != NULL, fishing = SEND(s->head, "fishingRod") && g_mark.on;
    for (int i = 0; i < PAD_BUTTONS; i++) {
        Action a = g_layout.button[i];
        const char *t = a == ACT_ITEM_OPEN && !slots ? hold_of(s, a) ? "Hold: player menu" : NULL : a == ACT_ITEM_OPEN && creative_world() ? (hold_of(s, a) ? "All items (hold: player menu)" : "All items") : a == ACT_ITEM_OPEN && hold_of(s, a) ? "Inventory (hold: player menu)" : words[a];
        if (a == ACT_USE) t = !slots ? NULL : fishing ? "Stop fishing" : !g_mark.on ? "Marker" : g_mark.what == MARK_NO ? "Inventory full" : g_mark.what == MARK_WALK ? riding ? "Get off" : "Walk there" : g_mark.kind < KINDS && kinds[g_mark.kind] ? kinds[g_mark.kind] : "Use";
        else if (a == ACT_CANCEL) t = focus_close_window(s, true) ? "Close" : busy ? "Stop" : camera_away() ? "Back to him" : g_mark.on ? "Marker off" : NULL;
        else if (a == ACT_ITEM_USE) t = !slots ? NULL : use_hint(s) ? use_hint(s) : jet_pack(s, true) ? "Jet pack" : NULL;
        if (t) hint(i, t);
    }
    int prev = -1, next = -1;
    for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_ITEM_PREV) prev = i; else if (g_layout.button[i] == ACT_ITEM_NEXT) next = i;
    if (prev >= 0 && next >= 0) { const bool others = hold_of(s, ACT_ITEM_NEXT); if (slots || others) { hint(prev, NULL); hint(next, !slots ? "Hold: others" : others ? "Items (hold: others)" : "Items"); } }
}

void controls_touched(void) { g_touch_used = true; g_mark.on = false; }


// On the map: a portal or a Blockhead near the middle can be pressed, as with a finger; anywhere else the view goes down to that place.
static bool g_map, g_stay;                       // it is what the player looks at; on the way down to a place on it, where the view stays, as after looking around
typedef struct { enum { DOWN_HERE, A_PORTAL, A_HEAD } what; float x, y, w, h; } OnMap;                                             // screen pixels
static void *number(int i) {
    static void *cls;
    if (!cls) cls = ((void *(*)(const char *))so_symbol_any("objc_getClass"))("NSNumber");
    return SEND(cls, "numberWithInt:", i);
}
static OnMap on_map(const Scene *s) {
    OnMap best = { DOWN_HERE, 0, 0, 0, 0 };
    float least = 60;
    int n;
    const Spot *all = spots(&n);
    for (int i = 0; i < n; i++) {
        const float far = hypotf(all[i].cx - 480, all[i].cy - 272);
        if (far < least && !strcmp(all[i].action, "portalButton:")) { least = far; best = (OnMap){ A_PORTAL, all[i].x, all[i].y, all[i].w, all[i].h }; }
    }
    void *heads = AT(void *, s->wui, WorldUI_blockheadMapButtons);         // over their names; they are not drawn themselves. Points from the middle of the screen, y up
    for (int i = 0, c = controls_heads(s); heads && i < c; i++) {
        void *b = i == AT(int, s->wui, WorldUI_selectedBlockheadIndex) ? NULL : SEND(heads, "objectForKey:", number(i));
        if (!b) continue;
        const Rect f = AT(Rect, b, MJView_frame);
        const float k = *g_pixel_scale, x = 480 + (f.x + f.w / 2) * k, y = 272 - (f.y + f.h / 2) * k, far = hypotf(x - 480, y - 272);
        if (far < least) { least = far; best = (OnMap){ A_HEAD, x - f.w / 2 * k, y - f.h / 2 * k, f.w * k, f.h * k }; }
    }
    return best;
}
static void map_press(Scene *s) {
    const OnMap at = on_map(s);
    if (at.what != DOWN_HERE) { SEND(s->world, "tap:", bits((at.x + at.w / 2) / *g_pixel_scale), bits((544 - at.y - at.h / 2) / *g_pixel_scale)); game_sound("littlePop.wav", 1); return; }
    zoom_next(s->view);
    g_stay = true;
}
static OnMap g_map_at;
static void map_draw(void) {
    if (!g_map || g_touch_used) return;
    static const float middle[4][2] = { { -14.0f / 480, -14.0f / 272 }, { 14.0f / 480, -14.0f / 272 }, { 14.0f / 480, 14.0f / 272 }, { -14.0f / 480, 14.0f / 272 } };
    const OnMap at = g_map_at;
    if (at.what != DOWN_HERE) overlay_glow(at.x + 2, at.y + 2, at.w - 4, at.h - 4, 0xffffe070u, 0.65f + 0.35f * pulse()); else overlay_marker(middle, 0);
}
static void map_tick(Scene *s) {                 // both sticks and the D-pad move it, each as it moves in the world
    const uint32_t h = s->pad.held;
    const Dir look = direction(&s->pad, MOVE_CAMERA);
    Dir d = { s->pad.lx + (float)(h >> PAD_RIGHT & 1) - (float)(h >> PAD_LEFT & 1) + look.x, s->pad.ly + (float)(h >> PAD_UP & 1) - (float)(h >> PAD_DOWN & 1) + look.y };
    camera_tick(s, (Dir){ fmaxf(-1, fminf(1, d.x)), fmaxf(-1, fminf(1, d.y)) }, false);
    hint(UI_LSTICK, "Move the map");
    const OnMap at = g_map_at = on_map(s);
    g_map = true;
    for (int i = 0; i < PAD_BUTTONS; i++) {
        Action a = g_layout.button[i];
        if (a == ACT_USE) hint(i, at.what == DOWN_HERE ? "Go down here" : at.what == A_PORTAL ? "This portal" : "This Blockhead");
        if (a == ACT_CANCEL || a == ACT_ZOOM) hint(i, a == ACT_ZOOM ? "Zoom in" : "Back");
        if (!PRESSED(s, i)) continue;
        if (a == ACT_USE) { map_press(s); return; }
        if (a == ACT_CANCEL || a == ACT_ZOOM) zoom_next(s->view);
        else if (a == ACT_PAUSE) SEND(s->world, "pauseButtonTapped");
    }
}
// The tutorial's "tap above the ground to move" only notices a walk that was tapped. Walking with the stick counts as well: this
// is what the game does when it sees one.
static void marker_lost(void *world, float dt) {
    // It cannot be seen. While the view is still on its way (to another Blockhead, or back from a window) nothing is done; then it
    // comes to him, or, when the view was dragged away from him, to the nearest square that can be seen.
    static float was[2], rest;
    const float *mv = &AT(float, world, World_tapModelviewMatrix);
    bool moves = fabsf(mv[12] - was[0]) + fabsf(mv[13] - was[1]) > 0.002f;
    was[0] = mv[12]; was[1] = mv[13];
    rest = moves ? 0 : rest + dt;
    if (rest < 0.25f) return;
    rest = 0;
    if (from_middle(world) < 1) mark_home(world); else mark_into_view(world, 0.88f, 0.95f);
}
static void tutorial_walk(void *world) {
    void *t = AT(void *, world, World_tutorial);
    if (!t || AT(int, t, Tutorial_state) != 4) return;
    AT(int, t, Tutorial_state) = 5;
    AT(float, t, Tutorial_timer) = 0;
    LOGD("controls", "tutorial: he has walked");
}
static void world_tick(Scene *s) {               // the player is in a world and nothing lies over it
    zoom_on(s->view, s->dt);
    if (YES(s->world, "mapVisible")) {
        walk(s->world, s->ui, s->head, (Dir){ 0, 0 }, false, s->dt);
        g_mark.on = g_mark.visible = false;
        map_tick(s);
        g_was_away = true; g_was_map = !g_stay;
        return;
    }
    g_stay = false;
    if (g_was_away) { g_was_away = false; g_settle = 2.5f; if (g_was_map) camera_home(s); else camera_after_window(s); g_was_map = false; }              // a window or the map has moved the view
    if (g_settle > 0) g_settle -= s->dt;
    g_items_right = YES(s->ui, "inventoryIsOnRightOfScreen");
    Square at = { 0, 0 };
    g_send_square(&at, s->world, SEL("activeBlockheadPos"));
    if (g_new_world && g_layout.arrows != ARROWS_HIDDEN && g_lent.world != s->world && AT(char, s->world, World_dpadDirectControlDisabled)) { g_layout.arrows = ARROWS_HIDDEN; layout_save(); }                 // he had them off in the game's own options, which are gone
    if (g_new_world && s->head) {                // the game opens it with the view where it was left, which can be far from him
        g_new_world = false;
        if (!YES(s->world, "followingBlockhead")) camera_home(s);
    }
    static void *head_was;
    int far = abs(at.x - g_head_at.x);
    if (far > world_width(s->world) / 2) far = world_width(s->world) - far;                  // the world is a ring
    if (s->head != head_was || far > 4 || abs(at.y - g_head_at.y) > 6) {  // another Blockhead, or he went through a portal
        LOGD("controls", "%s", s->head != head_was ? "another Blockhead" : "he is somewhere else");
        head_was = s->head;
        g_head_at = at;
        g_walking = false;                       // what the stick says is told to this one from the start
        g_settle = 2.5f;
        if (g_mark.on && s->head) mark_home(s->world);
    }
    walk(s->world, s->ui, s->head, direction(&s->pad, MOVE_WALK), s->head != NULL, s->dt);
    if (!s->head && !g_mark.on && !g_touch_used) { g_mark.on = true; g_mark.check = 0; g_mark.at = clean(s->world, at); }                        // a new world: the first Blockhead comes out of the portal there
    if (g_mark.on && g_walking && (at.x != g_head_at.x || at.y != g_head_at.y))               // the marker comes along
        g_mark.at = clean(s->world, (Square){ g_mark.at.x + at.x - g_head_at.x, g_mark.at.y + at.y - g_head_at.y });
    if (plat_is_bench() && (at.x != g_head_at.x || at.y != g_head_at.y)) LOGD("controls", "he is at %d,%d", at.x, at.y);
    if (g_walking && at.x != g_head_at.x) tutorial_walk(s->world);
    g_head_at = at;
    camera_tick(s, direction(&s->pad, MOVE_CAMERA), g_walking);
    PadState sticks = s->pad;
    sticks.held = 0;
    Dir by_stick = direction(&sticks, MOVE_MARK);
    mark_by(s->world, direction(&s->pad, MOVE_MARK), by_stick.x || by_stick.y ? camera_speed() : 1, s->dt);
    if (g_mark.on) {
        if (!place(s->world)) { if (!camera_moving() && g_settle <= 0) marker_lost(s->world, s->dt); }
        if (camera_moving()) mark_into_view(s->world, 0.72f, 0.82f);        // it comes along, clear of the buttons at the sides
        look_at_square(s->world, s->head);
    }
    world_hints(s);
    if (hold_tick(s)) return;
    for (int i = 0; i < PAD_BUTTONS; i++) if (PRESSED(s, i) && press_button(i, s)) return;                                    // one thing a tick
    if (g_steps_made && g_mark.on && !g_walking)                 // held while the marker moves: every square on the way
        for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_USE && (s->pad.held >> i & 1)) { use_square(s->world, s->ui, s->head); break; }
}

void bench_controls(const Scene *s) __attribute__((weak));
                 // the bench looks on

static bool g_out;                               // this tick came as far as the world
static int g_covered;                            // ticks until the view is put right again
static Scene g_scene;
static void tick(void *controller) {
    static uint64_t last;
    uint64_t now = plat_us();
    Scene s = { .pad = g_pad, .down = __atomic_exchange_n(&g_down, 0, __ATOMIC_ACQ_REL), .dt = last ? fminf((float)(now - last) / 1e6f, 0.1f) : 0 };
    last = now;
    g_tick++;
    g_map = false;
    focus_watch();
    hints_begin();
    if (!g_ok || !controller) return;
    if (s.down || fabsf(s.pad.lx) + fabsf(s.pad.ly) + fabsf(s.pad.rx) + fabsf(s.pad.ry) > 0.3f) g_touch_used = false;
    s.view = AT(void *, controller, EvolutionViewController_gameView);
    s.world = s.view ? AT(void *, s.view, GameView_world) : NULL;
    backups_tick(!s.world);

    s.ui = s.world && YES(s.world, "loadComplete") && !YES(s.world, "isSimulating") ? AT(void *, s.world, World_uiManager) : NULL;
    s.wui = s.ui ? AT(void *, s.ui, UIManager_worldUI) : NULL;
    s.head = s.wui ? SEND(SEND(s.world, "dynamicWorld"), "activeBlockhead") : NULL;
    __atomic_store_n(&g_in_world, s.ui != NULL, __ATOMIC_RELAXED);
    g_world = s.ui ? s.world : NULL;
    camera_stay_tick(&s);
    hud_buttons(&s);
    g_scene = s;
    sky_tick(&s);
    look_tick(&s);
    menus_tick(&s);
    warm_tick(&s);
    world_menu_tick(&s);
    if (controls_screen_open()) { touch_buttons_tick(NULL, false); controls_screen_buttons(s.down, s.pad.held, s.dt); g_mark.visible = false; return; }
    static bool begun;
    if (!begun) { begun = true; map_save_setup(); }                        // these ask the game for its classes
    map_save_tick(s.ui ? s.world : NULL, s.ui && YES(s.world, "mapVisible"));
    if (bench_controls) bench_controls(&s);
    // After a minute without a touch the game pauses itself. It counts touches only, and walking; here every button counts, and he chooses how long.
    if (s.ui && (autosave_idle_ms() < (g_layout.rest == REST_FIVE ? 240000u : 1000u) || g_layout.rest == REST_NEVER || creative_open())) AT(float, s.world, World_pauseIdleTimer) = 0;
    camera_check(s.view, s.dt);
    creative_tick(&s);
    touch_buttons_tick(&s, s.wui && s.head && g_touch_used && !bag_on() && !ui_visible() && !YES(s.ui, "gameBlockingUIDisplayed"));
    if (!s.ui) { give_back(s.world); g_new_world = true; camera_forget(); g_zoom_to = 0; g_walking = false; g_mark.on = g_mark.visible = false; }
    // With the camera in his hand the view can be moved and zoomed before the photo is taken: by the sticks, and with the button for zoom.
    if (s.wui && !ui_visible() && AT(void *, s.ui, UIManager_cameraUI)) {
        PadState sticks = s.pad;
        sticks.held = 0;
        const Dir a = direction(&sticks, MOVE_WALK), b = direction(&sticks, MOVE_CAMERA), c = direction(&sticks, MOVE_MARK);
        camera_tick(&s, (Dir){ fmaxf(-1, fminf(1, a.x + b.x + c.x)), fmaxf(-1, fminf(1, a.y + b.y + c.y)) }, false);
        for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_ZOOM && PRESSED(&s, i)) { g_zoom_to = 0; zoom_photo(s.view); s.down &= ~(1u << i); }
        zoom_on(s.view, s.dt);
        s.pad.lx = s.pad.ly = s.pad.rx = s.pad.ry = 0;
        g_was_away = g_was_map = true;           // back to him afterwards
        hint(UI_RSTICK, "Move");
        for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == ACT_ZOOM) hint(i, "Zoom");
    }
    if (!s.wui || ui_visible() || YES(s.ui, "gameBlockingUIDisplayed")) {                     // menus and pop-ups
        creative_hide(&s);
        if (bag_on()) bag_close(s.wui ? &s : NULL);
        if (s.ui) walk(s.world, s.ui, s.head, (Dir){ 0, 0 }, false, s.dt);
        g_mark.visible = false;
        focus_tick(&s);
        g_covered = 12;
        return;
    }
    if (g_covered > 0 && !--g_covered) focus_window_again(&s);             // a menu lay over an open window; the game takes a moment to go on
    page_tick(&s);
    quick_gold(&s);
    void *chest = AT(void *, s.wui, WorldUI_chestUI);
    const bool in_chest = chest && AT(char, chest, GameUIView_displayed);
    // He was sent to a chest or a bench, and what he has opened there meanwhile lies under what is open here: that is what he was sent for.
    if (in_chest) creative_hide(&s);
    else if ((creative_open() || bag_on()) && focus_window(&s) == WINDOW_FULL) { creative_hide(&s); bag_close(&s); }
    // A tap on the hand opens all slots, and in a creative world the chest with everything beside them, as the button for it does.
    static bool had_hand;
    const bool hand = bag_hand_open(&s), free_hand = hand && s.head && !in_chest && !creative_open() && !bag_on() && focus_window(&s) != WINDOW_FULL;
    if (free_hand && !had_hand && g_touch_used && creative_world()) creative_show(&s, true);
    had_hand = hand;
    if (creative_open()) {
        if (!s.head || !has_slots(&s)) creative_hide(&s);
        if (creative_open()) creative_touch_tick(&s);
        if (creative_open()) creative_buttons(&s);
        if (creative_open()) creative_hints(); else if (bag_on()) bag_close(&s);
        walk(s.world, s.ui, s.head, (Dir){ 0, 0 }, false, s.dt);
        g_mark.visible = false;
        g_was_away = true;
        return;                                  // what closed it was not for the world
    }
    if (!bag_on() && s.head && in_chest && !g_touch_used) bag_open(&s);
    if (free_hand && !g_touch_used) {            // opened by a finger, and now a button: it is for the inventory, not for him. The first one only shows the picker, or closes it
        bag_open(&s);
        if (bag_on()) s.down &= ~(1u << PAD_CROSS | 1u << PAD_SQUARE | 1u << PAD_TRIANGLE | 1u << PAD_SELECT);
    }
    if (bag_on() && g_touch_used && s.head && (hand || in_chest)) bag_leave(); else if (bag_on() && (g_touch_used || !s.head)) bag_close(&s);
    if (bag_on() && bag_tick(&s)) {              // he goes on with what he is doing meanwhile
        walk(s.world, s.ui, s.head, (Dir){ 0, 0 }, false, s.dt);
        g_mark.visible = false;
        g_was_away = true;
        bag_hints();
        return;
    }
    FocusWindow window = focus_window(&s);
    if (window == WINDOW_FULL && g_touch_used) { // his finger does it, but the view stays where the window is whole (until 0.7.0 it went back to him under the finger)
        walk(s.world, s.ui, s.head, (Dir){ 0, 0 }, false, s.dt);
        g_mark.visible = false;
        g_was_away = true;
        focus_lost();
        return;
    }
    if (g_touch_used) window = WINDOW_NONE;
    if (window == WINDOW_FULL) {
        walk(s.world, s.ui, s.head, (Dir){ 0, 0 }, false, s.dt);
        g_mark.visible = false;
        g_was_away = true;
        focus_tick(&s);
        return;
    }
    if (window == WINDOW_LIGHT) focus_light(&s); else focus_lost();
    world_tick(&s);
    g_out = window == WINDOW_NONE && !hand && !in_chest && !YES(s.world, "mapVisible");
    if (g_mark.on) hud_marker(g_mark.at.x, g_mark.at.y, s.pad.held >> PAD_CROSS & 1);
    if (YES(s.ui, "gameBlockingUIDisplayed")) hints_begin();                // a menu that just opened: what was said is about the world
}

void controls_tick(void *controller) {
    if (!spots_true()) return;                   // what is pressed waits for the next picture
    g_out = false;
    memset(&g_scene, 0, sizeof g_scene);
    tick(controller);
    if (g_ok && controller) hud_tick(&g_scene, g_out);
}

void controls_draw(void) {
    if (plat_is_bench() && getenv("BH_SPOTS")) { static int n; if (++n % atoi(getenv("BH_SPOTS")) == 0) spots_log(); }
    spots_picture_done();
    if (!g_ok || controls_screen_open() || ui_visible()) return;
    if (g_mark.on && g_mark.visible && !hud_marker_hidden()) overlay_marker(g_mark.corner, (int)g_mark.what);
    map_draw();
    bag_draw();
}
void controls_draw_over(void) {
    if (!g_ok || controls_screen_open()) return;
    hud_draw();
    if (g_touch_used) { hints_begin(); if (hud_words()) { hint_label(hud_words()); hints_draw(false); } return; }
    const bool there = focus_draw();
    if (hud_words()) hint_label(hud_words()); else if (hud_hidden()) hint_label(NULL);
    hints_draw(there && g_layout.hints != HINTS_OFF && !hud_hidden());
}

// ---- what changes in the game ----------------------------------------------------------------------------------------------------------
static void *(*g_pause_init)(void *, void *, void *, void *, void *);
static void *pause_init(void *self, void *cmd, void *world, void *window, void *cache) {      // -[PauseUI initWithWorld:windowInfo:cache:]
    static void *title;
    self = g_pause_init(self, cmd, world, window, cache);
    if (!title) title = objc_text("CONTROLS");
    if (self && title) SEND(AT(void *, self, PauseUI_achievementsButton), "setTitle:", title);
    touch_buttons_pause(self);
    return self;
}
static void controls_button(void *self, void *cmd, void *button) { (void)self; (void)cmd; (void)button; menus_controls(); }
static void (*g_arrows_render)(void *, void *, uint32_t);
static void arrows_render(void *self, void *cmd, uint32_t scale) {        // -[DPad render:]
    if (g_layout.arrows == ARROWS_HIDDEN || hud_hidden() || (g_layout.arrows == ARROWS_AUTO && !g_touch_used) || arrows_off(AT(void *, self, DPad_world))) { AT(char, self, DPad_displayed) = 0; return; }
    g_arrows_render(self, cmd, scale);
}

// A finger counts as "on the arrows" in a square on its corner around them that reaches 60 pixels further than the arrows do: a tap on a portal
// or a tree just above them did nothing at all. Now it ends a little outside of what is seen.
#define ARROWS_REACH 88.0f                       // points from the middle, x and y together; the game: 113. The tips are at 76
static bool (*g_on_arrows)(void *, void *, uint32_t, uint32_t);
static bool on_arrows(void *self, void *cmd, uint32_t ux, uint32_t uy) {   // -[DPad touchIsInViewAtAll:]
    if (!g_on_arrows(self, cmd, ux, uy)) return false;
    const char *w = AT(const char *, self, DPad_windowInfo);
    float x, y, at[6];                           // of the window: left, bottom, its two edges in x, -, the lower one in y
    memcpy(&x, &ux, 4); memcpy(&y, &uy, 4); memcpy(at, w + 8, sizeof at);
    x -= AT(char, self, DPad_rightSide) ? 2 * at[0] - at[3] - 120 : at[2] + 120;
    y -= at[5] + 120;
    return fabsf(x) + fabsf(y) < ARROWS_REACH;
}

void controls_setup(uintptr_t app) {
    layout_load();
    audio_loudness(g_layout.loud);
    int missing = 0;
    FIELDS(FIND_FIELD)
    g_tile_at = (void *(*)(int, int, void *, void *))so_symbol_any("_Z19tileAtWorldPositioniiP9MacroTileP5World");
    g_solid = (int (*)(const void *))so_symbol_any("_Z11tileIsSolidP4Tile");
    g_pixel_scale = so_symbol_any("PIXEL_SCALE");
    static const struct { uint32_t at, first; } know[3] = { { 0x9e58f4, 0xe92d4df0u }, { 0x70377c, 0xe92d4df0u }, { 0x9e9c08, 0xe92d4c10u } };
    for (int i = 0; i < 3; i++) if (*(const uint32_t *)(app + know[i].at) != know[i].first) { missing++; LOGW("controls", "not the code expected at %#x", know[i].at); }
    if (missing || !objc_setup() || !g_tile_at || !g_solid || !g_pixel_scale) { LOGW("controls", "buttons are off; touch still works"); return; }
    g_pause_init = (void *(*)(void *, void *, void *, void *, void *))so_hook_arm_keep(app + know[0].at, (void *)pause_init);
    g_arrows_render = (void (*)(void *, void *, uint32_t))so_hook_arm_keep(app + know[1].at, (void *)arrows_render);
    so_hook_arm(app + know[2].at, (void *)controls_button);
    if (*(const uint32_t *)(app + 0x70567c) == 0xe92d4c10u) *(void **)&g_on_arrows = so_hook_arm_keep(app + 0x70567c, (void *)on_arrows); else LOGW("controls", "the arrows keep their large touch area");
    g_ok = g_pause_init && g_arrows_render && spots_setup(app);
    if (!camera_setup(app)) LOGW("camera", "no camera on the sticks");
    graphics_use();
    if (g_ok) { bag_setup(app); focus_setup(); shop_setup(app); touch_buttons_setup(app); creative_setup(app); world_menu_setup(app); page_setup(app); away_setup(); sky_setup(app); hud_setup(app); menus_setup(app); game_aim(g_layout.fps == FPS_30 ? 30 : 60); }
    LOGI("controls", "sticks and buttons are %s", g_ok ? "ready" : "off");
}
