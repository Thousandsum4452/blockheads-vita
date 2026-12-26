// See round.h.
#include "round.h"
#include "spots.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>

#define FIELDS(F) F(WorldUI, cache) F(WorldUI, windowInfo)
FIELDS(DECLARE_FIELD)
static bool ready(void) {
    static int state;
    int missing = 0;
    if (!state) { FIELDS(FIND_FIELD) state = missing ? -1 : 1; }
    return state > 0;
}
static void *picture(void *cache, const char *name) { void *n = objc_text(name), *t = SEND(cache, "textureNamed:", n); SEND(n, "release"); return t; }
void round_paint(void *button, void *cache, RoundColor color) {
    static const char *const names[3][2] = { { "InventoryButtonBackground.png", "InventoryButtonBackgroundSelected.png" }, { "InventoryButtonBackgroundGreen.png", "InventoryButtonBackgroundSelectedGreen.png" },
        { "InventoryButtonBackgroundRed.png", "InventoryButtonBackgroundSelectedRed.png" } };
    void *plain = picture(cache, names[color][0]), *pressed = picture(cache, names[color][1]);
    if (!plain) return;
    SEND(button, "setBackgroundTexture:", plain);
    SEND(button, "setBackgroundSelectedTexture:", pressed ? pressed : plain);
}
void round_forget(RoundButton *b) { if (b->is) SEND(b->is, "release"); *b = (RoundButton){ 0 }; }
void round_draw(RoundButton *b, const Scene *s, const float m[16], float dt, float x, float y, float w, float h, const char *title, RoundColor color, bool lit) {
    if (!ready() || !s->wui || fabsf(m[0]) < 1e-6f || fabsf(m[5]) < 1e-6f) return;
    if (b->ui != s->wui) *b = (RoundButton){ .ui = s->wui };                // the one of a world that is gone is left alone
    const bool there = b->is && b->x == x && b->y == y && b->w == w && b->h == h && b->m[0] == m[0] && b->m[1] == m[5] && b->m[2] == m[12] && b->m[3] == m[13];
    void *cache = AT(void *, s->wui, WorldUI_cache);
    if (!there) {
        // whole points of the game, so that letters and corners stay sharp
        const uint32_t fx = bits((x / 480 - 1 - m[12]) / m[0]), fy = bits((1 - (y + h) / 272 - m[13]) / m[5]), fw = bits(w / 480 / m[0]), fh = bits(h / 272 / m[5]);
        if (!b->is) {
            void *t = objc_text(title), *is = SEND(objc_class("MJButton"), "alloc");
            b->is = is ? SEND(is, "initWithFrame:cache:windowInfo:title:", fx, fy, fw, fh, cache, AT(void *, s->wui, WorldUI_windowInfo), t) : NULL;
            SEND(t, "release");
            if (!b->is) return;
            snprintf(b->title, sizeof b->title, "%s", title);
            b->color = -1; b->lit = false;
            SEND(b->is, "setTapAnimationDisabled:", 1);
        } else SEND(b->is, "setFrame:", fx, fy, fw, fh);
        b->x = x; b->y = y; b->w = w; b->h = h; b->m[0] = m[0]; b->m[1] = m[5]; b->m[2] = m[12]; b->m[3] = m[13];
    }
    if (b->color != (int)color) { round_paint(b->is, cache, color); b->color = (int)color; }
    if (strcmp(b->title, title)) { void *t = objc_text(title); SEND(b->is, "setTitle:", t); SEND(t, "release"); snprintf(b->title, sizeof b->title, "%s", title); }
    if (b->lit != lit) { SEND(b->is, "setSelected:", lit); b->lit = lit; }
    overlay_game_ui(true);
    spots_render_button(b->is, m, dt);
    overlay_game_ui(false);
}
