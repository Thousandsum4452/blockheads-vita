// See spots.h.
#include "spots.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>

#define MOST 300
#define SCREEN_W 960
#define SCREEN_H 544
static Spot g_list[2][MOST];
static int g_n[2], g_now;                        // g_now: the list being made
static bool g_in_world, g_mid;
static float g_world_m[16];                      // the matrix of the screen around the world
void (*g_spots_front)(const float *, float);

#define FIELDS(F) F(MJView, frame) F(MJView, hidden) F(MJView, alpha) F(MJView, ignoreEvents) F(MJControl, enabled) F(MJControl, target) F(MJControl, action) F(MJSegmentedControl, titles) F(MJSegmentedControl, selectedIndex)
FIELDS(DECLARE_FIELD)

typedef struct { float m[16] __attribute__((aligned(8))); } Matrix;       // GLKMatrix4, as the game passes it
typedef void (*Render)(void *, void *, float, Matrix) __attribute__((pcs("aapcs")));
static Render g_render[4];                       // the originals, by SpotKind

static void seen(void *view, SpotKind kind, const float *m) {
    Rect f = AT(Rect, view, MJView_frame);
    if (g_in_world && kind == SPOT_BUTTON) memcpy(g_world_m, m, sizeof g_world_m);
    if (g_n[g_now] >= MOST || AT(char, view, MJView_hidden) || AT(float, view, MJView_alpha) < 0.05f) return;
    float x0 = m[0] * f.x + m[4] * f.y + m[12], y0 = m[1] * f.x + m[5] * f.y + m[13], x1 = m[0] * (f.x + f.w) + m[4] * (f.y + f.h) + m[12], y1 = m[1] * (f.x + f.w) + m[5] * (f.y + f.h) + m[13];
    const int *v = overlay_view();               // a list is drawn through a window of its own
    float vx = (float)v[0], vy = (float)v[1], vw = (float)v[2], vh = (float)v[3];
    float left = vx + (fminf(x0, x1) + 1) / 2 * vw, right = vx + (fmaxf(x0, x1) + 1) / 2 * vw, top = SCREEN_H - vy - (fmaxf(y0, y1) + 1) / 2 * vh, bottom = SCREEN_H - vy - (fminf(y0, y1) + 1) / 2 * vh;
    if (!(right - left > 4) || !(bottom - top > 4)) return;
    float l = fmaxf(left, fmaxf(vx, 0)), r = fminf(right, fminf(vx + vw, SCREEN_W)), t = fmaxf(top, fmaxf(SCREEN_H - vy - vh, 0)), b = fminf(bottom, fminf(SCREEN_H - vy, SCREEN_H));
    Spot *s = &g_list[g_now][g_n[g_now]];
    void *owner = AT(void *, view, MJControl_target);
    const char *action = AT(const char *, view, MJControl_action);
    *s = (Spot){ .object = view, .owner = owner, .owner_class = owner ? class_of(owner) : "", .action = action ? action : "", .kind = kind, .x = left, .y = top, .w = right - left, .h = bottom - top, .vw = r - l, .vh = b - t, .cx = (l + r) / 2, .cy = (t + b) / 2, .enabled = AT(char, view, MJControl_enabled) && !AT(char, view, MJView_ignoreEvents), .world = g_in_world };
    s->shown = r > l && b > t ? (r - l) * (b - t) / (s->w * s->h) : 0;
    if (s->shown <= 0.02f) return;
    if (kind == SPOT_CHOICES) { s->choices = count_of(AT(void *, view, MJSegmentedControl_titles)); s->chosen = AT(int, view, MJSegmentedControl_selectedIndex); }
    g_n[g_now]++;
}
void (*g_spots_button)(void *, const float *, float);
void spots_render_button(void *button, const float m[16], float dt) {
    Matrix mm;
    memcpy(mm.m, m, sizeof mm.m);
    Render render;
    *(void **)&render = (void *)g_send;
    render(button, SEL("renderFrame:projectionMatrix:"), dt, mm);
}
#define RENDER(name, kind) static __attribute__((pcs("aapcs"))) void name(void *self, void *cmd, float dt, Matrix m) { seen(self, kind, m.m); g_render[kind](self, cmd, dt, m); }
static __attribute__((pcs("aapcs"))) void render_button(void *self, void *cmd, float dt, Matrix m) {
    seen(self, SPOT_BUTTON, m.m);
    g_render[SPOT_BUTTON](self, cmd, dt, m);
    if (g_spots_button && !g_in_world) g_spots_button(self, m.m, dt);
}
RENDER(render_slider, SPOT_SLIDER)
RENDER(render_choices, SPOT_CHOICES)
RENDER(render_color, SPOT_COLOR)

static void (*g_world_front)(void *, void *, uint32_t), (*g_world_mid)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t, int);
bool (*g_spots_hide)(void);
static void world_front(void *self, void *cmd, uint32_t dt) {             // -[WorldUI renderFrontItems:]
    float t;
    if (g_spots_hide && g_spots_hide()) return;
    memcpy(&t, &dt, 4);
    g_in_world = true;
    g_world_front(self, cmd, dt);
    g_in_world = false;                          // what is drawn there does not count as a button of the game
    if (g_spots_front) { float m[16]; memcpy(m, g_world_m, sizeof m); g_spots_front(m, t); }
}
static void world_mid(void *self, void *cmd, uint32_t dt, uint32_t x, uint32_t y, uint32_t pinch, int paused) {                 // -[WorldUI render:translation:pinchScale:paused:]
    if (g_spots_hide && g_spots_hide()) return;
    g_in_world = g_mid = true;
    g_world_mid(self, cmd, dt, x, y, pinch, paused);
    g_in_world = g_mid = false;
}

typedef struct { float x, y; } Offset;
typedef void (*RenderSlot)(void *, void *, float, Matrix, Offset, float) __attribute__((pcs("aapcs")));
void spots_render_slot(void *button, const float m[16], float dt, float dx, float dy) {       // -[InventoryButton renderFrame:projectionMatrix:translationOffset:scale:]
    Matrix mm;
    memcpy(mm.m, m, sizeof mm.m);
    for (int i = 0; i < 4; i++) mm.m[12 + i] += m[i] * dx + m[4 + i] * dy;                      // for blocks, which have a matrix of their own, there is the offset
    overlay_game_ui(true);
    RenderSlot render;
    *(void **)&render = (void *)g_send;
    render(button, SEL("renderFrame:projectionMatrix:translationOffset:scale:"), dt, mm, (Offset){ dx, dy }, 1);
    overlay_game_ui(false);
}

bool spots_around_world(void) { return g_mid; }
int spots_count(void) { return g_n[g_now]; }
void spots_check(void *button, const float m[16], int from) {
    static int said;
    const int n = g_n[g_now];
    int at = -1;
    for (int i = from; i < n; i++) if (g_list[g_now][i].object == button) at = i;
    seen(button, SPOT_BUTTON, m);
    const bool one = g_n[g_now] > n;
    if (one != (at >= 0) || (one && memcmp(&g_list[g_now][n], &g_list[g_now][at], sizeof(Spot)))) if (said++ < 20) printf("SPOTS: %s is noted at another place\n", class_of(button));
    g_n[g_now] = n;
}
void spots_note(void *button, const float m[16]) { seen(button, SPOT_BUTTON, m); }

static bool g_touched;
void spots_picture_done(void) { g_now ^= 1; g_n[g_now] = 0; g_touched = false; }
void spots_touched(void) { g_touched = true; }
bool spots_true(void) { return !g_touched; }
const Spot *spots(int *count) { *count = g_n[g_now ^ 1]; return g_list[g_now ^ 1]; }
const Spot *spot_of(void *object) {
    int n;
    const Spot *s = spots(&n);
    for (int i = n - 1; object && i >= 0; i--) if (s[i].object == object) return &s[i];
    return NULL;
}
void spots_log(void) {
    int n;
    const Spot *s = spots(&n);
    static const char *const kinds[] = { "button", "slider", "choices", "color" };
    LOGD("spots", "%d in the picture", n);
    for (int i = 0; i < n; i++) {
        char title[64] = "";
        void *o = s[i].object;
        if (s[i].kind == SPOT_BUTTON) { static const int *t; if (!t) t = objc_field("MJButton", "title"); if (t) text_of(AT(void *, o, t), title, sizeof title); }
        LOGD("spots", "%s %s at %.0f,%.0f %.0fx%.0f%s%s shown %.2f '%s' -> %s %s", kinds[s[i].kind], class_of(o), s[i].x, s[i].y, s[i].w, s[i].h, s[i].enabled ? "" : " off", s[i].world ? " world" : "", s[i].shown, title,
             s[i].owner_class, s[i].action);
    }
}

bool spots_setup(uintptr_t app) {
    static const struct { uint32_t at; void *ours, *old; } hook[] = {
        { 0xd12700, (void *)render_button, &g_render[SPOT_BUTTON] }, { 0x9aedd8, (void *)render_slider, &g_render[SPOT_SLIDER] }, { 0xa602bc, (void *)render_choices, &g_render[SPOT_CHOICES] },
        { 0xc99e2c, (void *)render_color, &g_render[SPOT_COLOR] }, { 0xceb5a0, (void *)world_front, &g_world_front }, { 0xce3e68, (void *)world_mid, &g_world_mid } };
    int missing = 0;
    FIELDS(FIND_FIELD)
    for (int i = 0; i < 6; i++) if ((*(const uint32_t *)(app + hook[i].at) & 0xffff0000u) != 0xe92d0000u) { missing++; LOGW("spots", "not the code expected at %#x", hook[i].at); }      // push { ... }
    if (missing) return false;
    for (int i = 0; i < 6; i++) if (!(*(void **)hook[i].old = so_hook_arm_keep(app + hook[i].at, hook[i].ours))) return false;
    return true;
}
