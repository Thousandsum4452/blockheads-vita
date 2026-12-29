// See page.h.
#include "page.h"
#include "focus.h"
#include "round.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define FIELDS(F) F(BlockheadUI, nameEditButton) F(BlockheadUI, getWorkbenchButton) F(BlockheadUI, titleTextView) F(BlockheadUI, cache) F(BlockheadUI, windowInfo) F(GameUIView, displayed) \
    F(UIManager, blockheadUI) F(WorldUI, timeCrystalButton) F(WorldUI, timeCrystalImage) F(WorldUI, timeCrystalText) F(MJView, frame) F(MJView, hidden) F(MJTextView, string) \
    F(MJImageView, texture) F(MJImageView, minTexX) F(MJImageView, maxTexX) F(MJImageView, minTexY) F(MJImageView, maxTexY) F(MJImageView, customTexCoords)
FIELDS(DECLARE_FIELD)
static bool g_ok, g_hidden;                      // hidden: the one at the top of the screen, by us
static void *g_page, *g_wui, *g_button;          // the BlockheadUI our button belongs to
static char g_amount[24];
static bool g_pressed;                           // for the next tick
static int g_again;                              // ticks until the view is put right

static void at_the_top(void *wui, bool there) {
    void *const all[3] = { AT(void *, wui, WorldUI_timeCrystalButton), AT(void *, wui, WorldUI_timeCrystalImage), AT(void *, wui, WorldUI_timeCrystalText) };
    for (int i = 0; i < 3; i++) if (all[i]) SEND(all[i], "setHidden:", !there);
    g_hidden = !there;
}
static float width_of(void *text) {              // of a line of the game's, in its points
    float size[2] = { 0, 0 };
    if (text) ((void (*)(float *, void *, void *))g_send_square)(size, text, SEL("actualDimensions"));
    return size[0];
}
static void number(void) {                       // beside the crystal; with a long name there is no room for it there
    const Rect f = AT(Rect, g_button, MJView_frame);
    void *t = objc_text(g_amount);
    Rect *const frame = &AT(Rect, g_button, MJView_frame);                   // the game makes the text as wide as the button and drops what does not fit: 202 was "20" (0.10.3)
    *frame = (Rect){ f.x - 100, f.y, f.w + 200, f.h };
    SEND(g_button, "setTitle:", t);
    *frame = f;
    SEND(t, "release");
    float size[2] = { 0, 0 };
    ((void (*)(float *, void *, void *))g_send_square)(size, g_button, SEL("titleViewActualDimensions"));
    const Rect middle = AT(Rect, AT(void *, g_page, BlockheadUI_getWorkbenchButton), MJView_frame);
    const float beside = f.x + f.w + 4 + size[0], name = middle.x + middle.w / 2 - width_of(AT(void *, g_page, BlockheadUI_titleTextView)) / 2;
    const bool room = beside + 4 < name;
    SEND(g_button, "setTitleOffset:", bits(room ? f.w / 2 + 4 + size[0] / 2 : 0), bits(room ? 0 : -f.h * 0.3f));
}
static void make(void) {
    void *pen = AT(void *, g_page, BlockheadUI_nameEditButton), *wide = AT(void *, g_page, BlockheadUI_getWorkbenchButton), *cache = AT(void *, g_page, BlockheadUI_cache), *image = AT(void *, g_wui, WorldUI_timeCrystalImage);
    if (!pen || !wide || !image) return;
    const Rect p = AT(Rect, pen, MJView_frame), w = AT(Rect, wide, MJView_frame);
    const float x = 2 * (w.x + w.w / 2) - p.x - p.w;                        // as far from the left as the pencil is from the right
    void *b = SEND(objc_class("MJButton"), "alloc"), *none = objc_text("");
    g_button = b ? SEND(b, "initWithFrame:cache:windowInfo:title:", bits(x), bits(p.y), bits(p.w), bits(p.h), cache, AT(void *, g_page, BlockheadUI_windowInfo), none) : NULL;
    SEND(none, "release");
    if (!g_button) return;
    round_paint(g_button, cache, ROUND_BLUE);
    SEND(g_button, "setTarget:action:", g_page, g_sel("bhCrystals:"));        // only a name for the log: the finger is caught below
    if (AT(char, image, MJImageView_customTexCoords)) SEND(g_button, "setGlyphTexture:minTexX:maxTexX:minTexY:maxTexY:", AT(void *, image, MJImageView_texture), bits(AT(float, image, MJImageView_minTexX)), bits(AT(float, image, MJImageView_maxTexX)), bits(AT(float, image, MJImageView_minTexY)), bits(AT(float, image, MJImageView_maxTexY)));
    else SEND(g_button, "setGlyphTexture:", AT(void *, image, MJImageView_texture));
    const Rect i = AT(Rect, image, MJView_frame);                           // as tall as it is wide there, too
    const float tall = p.h * 0.78f, across = i.h > 1 ? tall * i.w / i.h : tall;
    const Rect g = { x + (p.w - across) / 2, p.y + (p.h - tall) / 2, across, tall };
    SEND(g_button, "setGlyphFrame:", bits(g.x), bits(g.y), bits(g.w), bits(g.h));
    LOGD("page", "crystals at %.0f,%.0f %.0fx%.0f, picture %.0f,%.0f %.0fx%.0f", (double)x, (double)p.y, (double)p.w, (double)p.h, (double)g.x, (double)g.y, (double)g.w, (double)g.h);
    g_amount[0] = 0;
}
void page_tick(const Scene *s) {
    if (!g_ok || !s->wui) return;
    void *page = AT(void *, s->ui, UIManager_blockheadUI);
    const bool open = page && AT(char, page, GameUIView_displayed);
    if (g_wui != s->wui) { g_wui = s->wui; g_hidden = false; }
    if (g_again > 0 && !--g_again) focus_window_again(s);
    if (g_pressed) {                             // as the button at the top of the screen does; this page goes first
        g_pressed = false;
        if (open) { focus_hide(s); at_the_top(s->wui, true); SEND(s->world, "timeCrystalButtonTapped"); }
        return;
    }
    if (page != g_page) { if (g_button) SEND(g_button, "release"); g_button = NULL; g_page = page; }
    if (open && !g_button) make();
    if (open != g_hidden && (g_button || !open)) at_the_top(s->wui, !open);
    if (!open || !g_button) return;
    char now[24], name[40];
    static char had[40];
    text_of(AT(void *, AT(void *, s->wui, WorldUI_timeCrystalText), MJTextView_string), now, sizeof now);
    text_of(AT(void *, AT(void *, page, BlockheadUI_titleTextView), MJTextView_string), name, sizeof name);
    if (strcmp(now, g_amount) || strcmp(name, had)) { snprintf(g_amount, sizeof g_amount, "%s", now); snprintf(had, sizeof had, "%s", name); number(); }
}
bool page_top(float *x, float *y) {              // the middle of the page's upper edge on the screen, in this picture; false: it is not open, or on its way
    static float last;
    if (!g_page || !AT(char, g_page, GameUIView_displayed)) { last = -1; return false; }
    const Spot *pen = spot_of(AT(void *, g_page, BlockheadUI_nameEditButton)), *wide = spot_of(AT(void *, g_page, BlockheadUI_getWorkbenchButton));
    if (!pen || !wide) { last = -1; return false; }
    *x = wide->x + wide->w / 2; *y = pen->y;
    const bool still = fabsf(*y - last) < 0.6f;
    last = *y;
    return still;
}
void page_forget(void) { if (g_button) SEND(g_button, "release"); g_button = g_page = g_wui = NULL; g_hidden = g_pressed = false; g_again = 0; }

// ---- drawn after the pencil, and with fingers of its own ---------------------------------------------------------------------------
static void (*g_before)(void *, const float *, float);
static void after(void *button, const float m[16], float dt) {
    if (g_before) g_before(button, m, dt);
    if (g_button && g_page && button == AT(void *, g_page, BlockheadUI_nameEditButton)) spots_render_button(g_button, m, dt);
}
static void (*g_tapped)(void *, void *);
static void tapped(void *world, void *cmd) { g_tapped(world, cmd); g_again = 2; }                    // -[World timeCrystalButtonTapped]: the portal's window opens, and its top was above the screen
typedef char (*Touch)(void *, void *, uint32_t, uint32_t, int);            // x and y as bits: points, y up
static Touch g_touch[3];
static bool g_down;
static bool on_it(void *self, uint32_t x, uint32_t y) {
    const Spot *t = g_button && self == g_page ? spot_of(g_button) : NULL;
    static const float *scale;
    if (!scale) scale = so_symbol_any("PIXEL_SCALE");
    float px, py;
    memcpy(&px, &x, 4); memcpy(&py, &y, 4);
    if (!t || !scale) return false;
    px *= *scale; py = 544 - py * *scale;
    return px >= t->x - 4 && px < t->x + t->w + 4 && py >= t->y - 4 && py < t->y + t->h + 4;
}
static char start(void *self, void *cmd, uint32_t x, uint32_t y, int taps) {
    if (!on_it(self, x, y)) return g_touch[0](self, cmd, x, y, taps);
    g_down = true;
    SEND(g_button, "setSelected:", 1);
    return 1;
}
static char move(void *self, void *cmd, uint32_t x, uint32_t y, int more) {
    if (g_down && self == g_page) { SEND(g_button, "setSelected:", on_it(self, x, y)); return 1; }
    return g_touch[1](self, cmd, x, y, more);
}
static char end(void *self, void *cmd, uint32_t x, uint32_t y, int more) {
    if (!g_down || self != g_page) return g_touch[2](self, cmd, x, y, more);
    g_down = false;
    SEND(g_button, "setSelected:", 0);
    if (on_it(self, x, y)) { game_sound("click.wav", 1); g_pressed = true; }
    return 1;
}
bool page_setup(uintptr_t app) {
    static const uint32_t at[3] = { 0x6fd69c, 0x6fda2c, 0x6fdca8 };
    static void *const with[3] = { (void *)start, (void *)move, (void *)end };
    int missing = 0;
    FIELDS(FIND_FIELD)
    for (int i = 0; i < 3; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("page", "not the code expected; the crystals stay at the top of the screen"); return false; }
    for (int i = 0; i < 3; i++) if (!(*(void **)&g_touch[i] = so_hook_arm_keep(app + at[i], with[i]))) return false;
    if (*(const uint32_t *)(app + 0x5b5b54) >> 16 == 0xe92d) *(void **)&g_tapped = so_hook_arm_keep(app + 0x5b5b54, (void *)tapped);
    g_before = g_spots_button;
    g_spots_button = after;
    return g_ok = true;
}
