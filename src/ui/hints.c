// See hints.h.
#include "hints.h"
#include "hint_back.h"
#include "ui.h"
#include "../game/controls.h"
#include "../platform/platform.h"
#include <math.h>
#include <string.h>

#define BAR_W 884                                // left of the inventory
#define BAR_H BACK_H
#define SIGN 22                                  // the pictures of the buttons are 28; a little smaller looks better
#define SEE 0.72f                                // how much is left of what is see-through (Options, Transparency)
#define SEE_LESS 0.45f
#define AUTO_MS 4000
#define LABEL_W 520
#define LABEL_H 32
typedef struct { int n; struct { int button; char text[40]; } h[10]; char label[96]; bool menu; } Said;
static Said g_said, g_shown;
static uint32_t g_bar[BAR_W * BAR_H], g_label[LABEL_W * LABEL_H];
static bool g_bar_new, g_label_new;
#define RING 44
static uint32_t g_ring[RING * RING];
static struct { int button; float part; } g_hold = { -1, 0 };
static float g_sign_at[PAD_BUTTONS];             // the middle of each button's sign in the bar; 0: it is not there

static int g_last;
int hints_last(void) { return g_last; }
void hints_begin(void) { g_last = g_said.n; memset(&g_said, 0, sizeof g_said); g_hold.button = -1; }
void hints_menu(void) { g_said.menu = true; }
bool hints_for_menu(void) { return g_said.menu; }
void hint_ring(int button, float part) { g_hold.button = button; g_hold.part = part; }
void hint(int button, const char *text) {
    for (int i = 0; i < g_said.n; i++) if (g_said.h[i].button == button) return;                                  // the first word counts
    if (g_said.n >= 10) return;
    g_said.h[g_said.n].button = button;
    if (text) strncpy(g_said.h[g_said.n].text, text, sizeof g_said.h[0].text - 1);
    g_said.n++;
}
void hint_label(const char *text) { memset(g_said.label, 0, sizeof g_said.label); if (text) strncpy(g_said.label, text, sizeof g_said.label - 1); }

static uint32_t seen(uint32_t argb) { return g_layout.see == SEE_BACK ? (argb & 0xffffffu) | (uint32_t)((float)(argb >> 24) * SEE + 0.5f) << 24 : argb; }
static void back(float x, float w) {             // behind one button and its words
    for (int j = 0; j < BACK_H; j++) {
        for (int i = 0; i < BACK_CAP; i++) { ui_box(x + (float)i, (float)j, 1, 1, seen(g_back_left[j][i])); ui_box(x + w - BACK_CAP + (float)i, (float)j, 1, 1, seen(g_back_right[j][i])); }
        ui_box(x + BACK_CAP, (float)j, w - 2 * BACK_CAP, 1, seen(g_back_mid[j]));
    }
}
static void paint_bar(void) {
    const float icon = SIGN, size = 15, top = (BAR_H - icon) / 2;
    float x = 8;
    memset(g_bar, 0, sizeof g_bar);
    memset(g_sign_at, 0, sizeof g_sign_at);
    ui_paint_on(g_bar, BAR_W, BAR_H);
    for (int i = 0; i < g_said.n;) {
        int k = i;
        float w = 0;
        for (; k < g_said.n; k++) { w += ui_button_width(g_said.h[k].button, icon) + 4; if (g_said.h[k].text[0]) break; }
        const char *t = k < g_said.n ? g_said.h[k].text : "";
        float tw = ui_text_width(t, size);
        if (x + w + tw + 13 > BAR_W) break;
        back(roundf(x - 8), roundf(w + tw + 17));
        for (; i <= k && i < g_said.n; i++) { if (g_said.h[i].button < PAD_BUTTONS) g_sign_at[g_said.h[i].button] = x + ui_button_width(g_said.h[i].button, icon) / 2; ui_button(g_said.h[i].button, x, top, icon); x += ui_button_width(g_said.h[i].button, icon) + 4; }
        ui_text(x + 1, 0, tw + 8, BAR_H, t, size, 0, 0xffffffffu);
        x += tw + 20;
    }
    ui_paint_on(NULL, 0, 0);
}
static void paint_label(void) {
    float w = ui_text_width(g_said.label, 21) + 28;
    memset(g_label, 0, sizeof g_label);
    if (w > LABEL_W) w = LABEL_W;
    ui_paint_on(g_label, LABEL_W, LABEL_H);
    ui_box((LABEL_W - w) / 2, 0, w, LABEL_H, 0xb40a1230u);
    ui_text(0, 0, LABEL_W, LABEL_H, g_said.label, 21, 1, 0xffffffffu);
    ui_paint_on(NULL, 0, 0);
}
static void draw_ring(bool wanted) {
    float x = wanted && g_said.n ? g_sign_at[g_hold.button] : 0, w;
    memset(g_ring, 0, sizeof g_ring);
    ui_paint_on(g_ring, RING, RING);
    w = ui_button_width(g_hold.button, SIGN);
    ui_ring(RING / 2, RING / 2, 22, 22, 1, 0xf00a1230u);
    ui_ring(RING / 2, RING / 2, 21, 5, 1, 0xff33406au);
    ui_ring(RING / 2, RING / 2, 21, 5, g_hold.part, 0xffffe070u);
    ui_button(g_hold.button, (RING - w) / 2, (RING - SIGN) / 2.0f, SIGN);
    ui_paint_on(NULL, 0, 0);
    overlay_picture(OVERLAY_RING, g_ring, RING, RING, x > 0 ? 4 + x - RING / 2 : 8, 544 - RING, 1, true);
}
void hints_draw(bool wanted) {
    static int see = -1;
    const bool other = see != g_layout.see;      // he chose something else in the options
    see = g_layout.see;
    if (g_said.n && (other || g_said.n != g_shown.n || memcmp(g_said.h, g_shown.h, sizeof g_said.h))) { paint_bar(); g_bar_new = true; memcpy(g_shown.h, g_said.h, sizeof g_said.h); g_shown.n = g_said.n; }
    if (g_said.label[0] && strcmp(g_said.label, g_shown.label)) { paint_label(); g_label_new = true; memcpy(g_shown.label, g_said.label, sizeof g_said.label); }
    static uint64_t since;                       // "auto": it is away when nothing changed for a while
    float still = 1;
    if (g_bar_new || !since || g_hold.button >= 0) since = plat_ms();
    if (g_layout.hints == HINTS_AUTO) still = fmaxf(0, fminf(1, 1 - ((float)(plat_ms() - since) - AUTO_MS) / 500));
    if (wanted && g_said.n && still > 0) { overlay_picture(OVERLAY_HINTS, g_bar, BAR_W, BAR_H, 4, 544 - BAR_H - 3, (see == SEE_ALL ? SEE : see == SEE_MUCH ? SEE_LESS : 1) * still, g_bar_new); g_bar_new = false; }
    if (g_said.label[0]) { overlay_picture(OVERLAY_NAME, g_label, LABEL_W, LABEL_H, (960 - LABEL_W) / 2, 544 - BAR_H - LABEL_H - 8, 1, g_label_new); g_label_new = false; }
    if (g_hold.button >= 0 && g_hold.button < PAD_BUTTONS) draw_ring(wanted);
}
