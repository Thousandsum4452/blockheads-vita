// See camera.h.
#include "camera.h"
#include "focus.h"
#include "game.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include <math.h>

#define FIELDS(F) F(World, accurateTranslation) F(World, roundedTranslation) F(World, pinchScale) F(World, followingBlockhead) F(World, translationGoal) F(World, translatingToGoal) F(World, windowInfo) F(World, uiManager) F(DynamicObject, world) F(GameView, scrolling) F(GameView, pinching)
FIELDS(DECLARE_FIELD)
static bool g_ok;

// ---- whole pixels --------------------------------------------------------------------------------------------------------
// The game keeps two places for its view: the accurate one, and one rounded to a fortieth of a block, which it draws with. That is
// one point of an iPhone's screen, always a whole number of its pixels. Here a block is 64 pixels, so the same step is 1.6 pixels:
// lines of one pixel fell between two of them and came and went while the view moved. So the place is rounded again, to real pixels.
#define BLOCK 64.0                               // pixels of a block at zoom 1, on the screen of 960x544
static int g_w = 960, g_h = 544;
void camera_picture(int w, int h) { __atomic_store_n(&g_w, w, __ATOMIC_RELAXED); __atomic_store_n(&g_h, h, __ATOMIC_RELAXED); }
void camera_picture_size(int *w, int *h) { *w = __atomic_load_n(&g_w, __ATOMIC_RELAXED); *h = __atomic_load_n(&g_h, __ATOMIC_RELAXED); }

static float whole(float at, double pixels) { return (float)(floor((double)at * pixels + 0.5) / pixels); }
static void (*g_set)(void *, void *, uint32_t, uint32_t);
static void set_translation(void *world, void *cmd, uint32_t x, uint32_t y) {                // -[World setTranslation:]
    g_set(world, cmd, x, y);
    double zoom = AT(double, world, World_pinchScale);
    if (!(zoom > 0.1 && zoom < 100)) return;
    const float *at = &AT(float, world, World_accurateTranslation);
    float *drawn = &AT(float, world, World_roundedTranslation);
    drawn[0] = whole(at[0], BLOCK * __atomic_load_n(&g_w, __ATOMIC_RELAXED) / 960 / zoom);
    drawn[1] = whole(at[1], BLOCK * __atomic_load_n(&g_h, __ATOMIC_RELAXED) / 544 / zoom);
}

// ---- the camera stays ---------------------------------------------------------------------------------------------------
// The game takes the view back to him for many things he is told to do: go to bed, craft, get on something. Whoever gives him a list of jobs in a
// far place has to find that place again each time. With the switch CAMERA STAYS the view waits where the player left it. A window that opens is
// still shown, wherever it is, or nobody could use it; when it closes, the view goes back to where it was.
static bool g_free, g_ours;                      // the player has looked away, and nobody asked for him since; a call of our own
static float g_free_at[2];
static struct { bool waits, shown; float x, y; } g_window;                 // a window wants the view: the next tick knows whether it is one that has to be seen
static void *g_whom;                             // the Blockhead of the last tick
static bool stays(void) { return g_layout.stay && g_free && !g_ours; }
static void hold_view(void *world) {             // after the game chose another goal: not now
    const float *goal = &AT(float, world, World_translationGoal);
    if (AT(char, world, World_translatingToGoal)) { g_window.waits = true; g_window.x = goal[0]; g_window.y = goal[1]; }
    AT(char, world, World_translatingToGoal) = 0;
    AT(char, world, World_followingBlockhead) = 0;
}
static void (*g_set_follow)(void *, void *, int);
static void set_follow(void *world, void *cmd, int yes) {                  // -[World setFollowingBlockhead:]
    if ((char)yes && stays()) {
        void *head = SEND(SEND(world, "dynamicWorld"), "activeBlockhead");
        if (head == g_whom) { LOGD("camera", "the view stays"); return; }
        g_free = false;                          // he chose another one
    }
    g_set_follow(world, cmd, yes);
}

// ---- windows ---------------------------------------------------------------------------------------------------------------
// A window such as a workbench's stands in the world, above its bench, and the game moves the view until it is on the screen. On a wide
// screen it wants half a block of room above and below. A workbench's window has 320 of our 340 points: with that room it does not fit, and
// the view went to where the bottom was right and the top, with the things to choose from, was cut off. Tall windows are put in the middle now.
static void (*g_show_window)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t);
static float float_from(uint32_t v) { union { uint32_t u; float f; } x = { v }; return x.f; }
static void show_it(void *world, void *cmd, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    g_show_window(world, cmd, x, y, w, h);
    const float *window = AT(const float *, world, World_windowInfo), zoom = (float)AT(double, world, World_pinchScale), tall = float_from(h);
    float *goal = &AT(float, world, World_translationGoal);
    LOGD("camera", "a window of %.0f x %.0f in the middle of %.2f,%.2f, zoom %.2f; the game goes to %.2f,%.2f", (double)float_from(w), (double)tall, (double)float_from(x), (double)float_from(y), (double)zoom, (double)goal[0], (double)goal[1]);
    if (!window || !(zoom > 0.1f) || YES(AT(void *, world, World_uiManager), "mapDisplayed")) return;
    const bool fits = tall <= 310 && tall + 40 / zoom < window[1];         // as high as the screen or not: then the game's own height is right
    if (!AT(char, world, World_translatingToGoal)) { goal[0] = AT(float, world, World_accurateTranslation); goal[1] = (&AT(float, world, World_accurateTranslation))[1]; }
    if (!fits) goal[1] = float_from(y) + (tall > 310 ? 0.72f : tall < 280 ? 1.2f : 0) * zoom;                 // a workbench's window and that of an ownership sign are drawn that much higher than their "middle"
    // And clear of what is at the sides of the screen: pause and crystals on the one, the items on the other.
    const float aside = (float_from(x) - goal[0]) * 40 / zoom, most = window[0] / 2 - float_from(w) / 2 - 84;               // points; 40 to a block
    const bool beside = most > 0 && fabsf(aside) > most && fabsf(aside) < window[0];
    if (beside) goal[0] = float_from(x) - (aside > 0 ? most : -most) * zoom / 40;
    if (fits && !beside) return;
    AT(char, world, World_translatingToGoal) = 1;
    AT(char, world, World_followingBlockhead) = 0;
}

static void show_window(void *world, void *cmd, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {                                   // -[World zoomUIToOnscreen:dimensions:]
    show_it(world, cmd, x, y, w, h);
    if (stays()) hold_view(world);
}

// A tap in a window makes the game move the view to the window's middle: a tall one was cut off again, by the finger that wanted to use it.
static void (*g_zoom_to)(void *, void *, uint32_t, uint32_t);
static void zoom_to(void *world, void *cmd, uint32_t x, uint32_t y) {      // -[World zoomToPoint:]
    uint32_t size[2];
    const float at[2] = { float_from(x), float_from(y) };
    g_zoom_to(world, cmd, x, y);
    if (focus_window_size(AT(void *, world, World_uiManager), (float)AT(double, world, World_pinchScale), at, size)) show_it(world, cmd, x, y, size[0], size[1]);
    if (stays()) hold_view(world);
}

// The page about him stands at a fixed place on the screen while the view follows him: 30 / zoom - 16 points above the middle. With the camera
// close its name and the pencil beside it were above the screen. So there it is drawn as if the camera were not that close, and the view goes
// as much further up, so that it still points at him.
#define PAGE_ZOOM 0.85f
static void (*g_page_middle)(float *, void *, void *, uint32_t), (*g_page)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t);
static void page_middle(float *at, void *self, void *cmd, uint32_t zoom) {                    // -[BlockheadUI center:], only asked for the view
    g_page_middle(at, self, cmd, zoom);
    if (float_from(zoom) < PAGE_ZOOM) at[1] += 30 * (1 - float_from(zoom) / PAGE_ZOOM) / 40;
}
static void page(void *self, void *cmd, uint32_t dt, uint32_t x, uint32_t y, uint32_t zoom) {                                      // -[BlockheadUI render:translation:pinchScale:]
    static const int *of;
    if (!of) of = objc_field("BlockheadUI", "world");
    if (of && float_from(zoom) < PAGE_ZOOM && AT(char, AT(void *, self, of), World_followingBlockhead)) zoom = bits(PAGE_ZOOM);
    g_page(self, cmd, dt, x, y, zoom);
}
// Where the view goes when it follows him. A small window over his head (asleep, crafting, full baskets) went off the screen at the top with the
// camera close; now the view goes up as far as that takes, and he stays in the picture.
// And they stay below what the tutorial says at the top of the screen, one line or two.
static bool hint_on_top(void) {
    static void *manager;
    static const int *text;
    if (!text) { text = objc_field("TipManager", "tutorialTipText"); manager = text ? SEND(objc_class("TipManager"), "instance") : NULL; }
    return manager && AT(void *, manager, text) != NULL;
}
static void (*g_follow)(float *, void *, void *);
static void follow(float *at, void *head, void *cmd) {                    // -[Blockhead cameraPos]
    g_follow(at, head, cmd);
    void *world = AT(void *, head, DynamicObject_world);
    const float *window = world ? AT(const float *, world, World_windowInfo) : NULL, zoom = world ? (float)AT(double, world, World_pinchScale) : 0;
    float top;
    if (!window || !(zoom > 0.1f && zoom < 6) || !focus_window_top(AT(void *, world, World_uiManager), zoom, at[0], &top)) return;
    const float half = window[1] / 2, up = top - (at[1] + (half - (hint_on_top() ? 42 : 8)) * zoom / 40), most = (half - 60) * zoom / 40;         // points; 40 to a block
    if (up > 0) at[1] += fminf(up, most);
}

// ---- the stick --------------------------------------------------------------------------------------------------------------
#define BLOCKS_A_SECOND 13.0f                    // the stick all the way, speed in the middle, zoom 1: a screen is 15 blocks wide
#define BACK_AFTER_S 0.25f
static Dir g_speed;                              // blocks a second, now; it picks up and slows down within a tenth of a second
static bool g_away;
static float g_rest;                             // seconds since the stick was let go
static float g_left_at[2];                       // where the view was at the last tick

float camera_speed(void) { return powf(10, ((float)g_layout.speed - SPEED_MIDDLE) / 10); }              // 1 to 10: 0.4 to 3.2
static bool film(void) { return g_layout.film != 0; }                       // slow and even, a soft start and end, and it stays where it is
bool camera_moving(void) { return g_speed.x || g_speed.y; }
bool camera_away(void) { return g_away; }
Square camera_middle(void *world) { const float *at = &AT(float, world, World_accurateTranslation); return (Square){ (int)floorf(at[0]), (int)floorf(at[1]) }; }
void camera_follow(void *world) {                // because the player asked for him
    g_free = false;
    g_window.waits = g_window.shown = false;
    SEND(world, "setFollowingBlockhead:", 1);
}
void camera_stay_tick(const Scene *s) {          // every tick with a world, before anything else
    if (!g_ok || !g_set_follow || !s->world || !s->ui) { g_free = false; g_whom = NULL; return; }
    const float *at = &AT(float, s->world, World_accurateTranslation);
    if (!g_layout.stay || (g_whom && s->head != g_whom)) { g_free = g_window.waits = g_window.shown = false; }
    g_whom = s->head;
    if (!g_layout.stay) return;
    const bool full = focus_window(s) == WINDOW_FULL;
    if (g_window.waits) {
        g_window.waits = false;
        if (full) {
            if (!g_window.shown) { g_free_at[0] = at[0]; g_free_at[1] = at[1]; }
            g_window.shown = true;
            float *goal = &AT(float, s->world, World_translationGoal);
            goal[0] = g_window.x; goal[1] = g_window.y;
            AT(char, s->world, World_translatingToGoal) = 1;
        } else LOGD("camera", "the view stays: only something to look at at %.1f,%.1f", (double)g_window.x, (double)g_window.y);
    }
    if (g_window.shown && !full) {               // closed: back to where he was looking
        g_window.shown = false;
        if (g_free) {
            float *goal = &AT(float, s->world, World_translationGoal);
            goal[0] = g_free_at[0]; goal[1] = g_free_at[1];
            AT(char, s->world, World_translatingToGoal) = 1; AT(char, s->world, World_followingBlockhead) = 0;
        }
    }
    if (camera_moving() || AT(char, s->view, GameView_scrolling)) { if (!g_free) LOGD("camera", "from here on the view stays"); g_free = true; }
    if (AT(char, s->world, World_followingBlockhead)) g_free = false;      // the game's own reasons that do not ask
}
void camera_home(const Scene *s) {
    g_free = g_window.waits = g_window.shown = false;
    g_away = false;
    g_speed = (Dir){ 0, 0 };
    SEND(s->world, "setFollowingBlockhead:", 1);
}
// While a finger drags the view, it does not follow anybody and nobody walks. A finger that is taken away by something else (a
// window that opens, the Vita that falls asleep) never tells the game that it is gone, and all of that stays so until the next touch.
void camera_check(void *view, float dt) {
    static float alone;
    if (!g_ok || !view || game_fingers() || !(AT(char, view, GameView_scrolling) || AT(char, view, GameView_pinching))) { alone = 0; return; }
    if ((alone += dt) < 0.5f) return;
    alone = 0;
    AT(char, view, GameView_scrolling) = AT(char, view, GameView_pinching) = 0;
    LOGI("camera", "nobody held the view any more: let go");
}
void camera_forget(void) { g_free = false; g_away = false; g_speed = (Dir){ 0, 0 }; }
void camera_after_window(const Scene *s) {
    const float *at = &AT(float, s->world, World_accurateTranslation);
    if (g_layout.stay && g_free) return;         // camera_stay_tick() takes it back
    if (!g_ok || !g_away || fabsf(at[0] - g_left_at[0]) + fabsf(at[1] - g_left_at[1]) > 0.5f) camera_home(s);               // the window has moved it
}
void camera_tick(const Scene *s, Dir push, bool walking) {
    if (!g_ok) return;
    float how = fminf(1, sqrtf(push.x * push.x + push.y * push.y)), zoom = (float)AT(double, s->world, World_pinchScale);
    // A little pushes gently, all the way is fast. Zoomed out it goes further, so that it looks equally fast.
    float most = BLOCKS_A_SECOND * camera_speed() * fmaxf(zoom, 0.5f) * how, follow = fminf(1, s->dt * 14);
    if (film()) { most = how > 0.25f ? BLOCKS_A_SECOND * 0.2f * camera_speed() * fmaxf(zoom, 0.5f) / how : 0; follow = fminf(1, s->dt * 2.2f); }                  // always the same speed, however far the stick is pushed
    g_speed.x += (push.x * most - g_speed.x) * follow;
    g_speed.y += (push.y * most - g_speed.y) * follow;
    if (!how && fabsf(g_speed.x) + fabsf(g_speed.y) < (film() ? 0.03f : 0.15f) * zoom) g_speed = (Dir){ 0, 0 };
    if (how) g_rest = 0; else g_rest += s->dt;
    if (camera_moving()) {
        if (!g_away) LOGD("camera", "looking around");
        g_away = true;
        SEND(s->world, "stopFollowingOrTranslatingToGoal");
        SEND(s->world, "startPinchOrPan");       // from here ...
        SEND(s->world, "updateTranslationDueToPinchOrPan:", bits(g_speed.x * s->dt), bits(g_speed.y * s->dt));             // ... so far; the game keeps it inside the world
    } else if (g_away && film()) SEND(s->world, "stopFollowingOrTranslatingToGoal");
    else if (g_away && AT(char, s->world, World_followingBlockhead)) g_away = false;                                    // he walks, or it is another one
    else if (g_away && s->head && (walking || (g_layout.back == BACK_ONCE && !g_layout.stay && g_rest > BACK_AFTER_S))) camera_home(s);
    const float *at = &AT(float, s->world, World_accurateTranslation);
    g_left_at[0] = at[0]; g_left_at[1] = at[1];
}

bool camera_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    static const struct { uint32_t at, first; } know[9] = { { 0x5531d0, 0xe92d4c70u }, { 0x552e28, 0xe92d4800u }, { 0x552ec0, 0xe92d4c70u }, { 0x5bde3c, 0xe92d4800u }, { 0x5aa5c8, 0xe92d4df0u }, { 0xc7b5fc, 0xe92d4800u }, { 0x6fdf24, 0xe92d4c10u }, { 0x6f9308, 0xe92d4df0u }, { 0x5c5ce0, 0xe92d48f0u } };
    for (int i = 0; i < 9; i++) if (*(const uint32_t *)(app + know[i].at) != know[i].first) { missing++; LOGW("camera", "not the code expected at %#x", know[i].at); }
    if (missing) return false;
    g_set = (void (*)(void *, void *, uint32_t, uint32_t))so_hook_arm_keep(app + know[0].at, (void *)set_translation);
    *(void **)&g_show_window = so_hook_arm_keep(app + know[4].at, (void *)show_window);
    *(void **)&g_follow = so_hook_arm_keep(app + know[5].at, (void *)follow);
    *(void **)&g_page_middle = so_hook_arm_keep(app + know[6].at, (void *)page_middle);
    *(void **)&g_page = so_hook_arm_keep(app + know[7].at, (void *)page);
    *(void **)&g_zoom_to = so_hook_arm_keep(app + know[8].at, (void *)zoom_to);
    if (*(const uint32_t *)(app + 0x5da250) >> 16 == 0xe24d || *(const uint32_t *)(app + 0x5da250) >> 16 == 0xe92d) *(void **)&g_set_follow = so_hook_arm_keep(app + 0x5da250, (void *)set_follow); else LOGW("camera", "the view cannot stay");
    return g_ok = g_set != NULL;
}
