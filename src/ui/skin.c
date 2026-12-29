// See skin.h.
#include "skin.h"
#include "ui.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include "../game/fast_png.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t *px; int w, h; } Pic;                           // premultiplied
typedef struct { short x, y, w, h; } Place;       // on the sheet
enum { P_BUTTON, P_SWITCH = 2 * SKIN_COLORS, P_ALL = P_SWITCH + 4 };                          // of each the plain one and the one a finger is on
static inline float least(float a, float b) { return a < b ? a : b; }      // the C library's are calls, and there is one for every point of the font
static inline float most(float a, float b) { return a > b ? a : b; }
static const char *const g_names[P_ALL] = { "InventoryButtonBackground-android.png", "InventoryButtonBackgroundSelected-android.png", "InventoryButtonBackgroundGreen-android.png", "InventoryButtonBackgroundSelectedGreen-android.png",
    "InventoryButtonBackgroundRed-android.png", "InventoryButtonBackgroundSelectedRed-android.png", "toggleButtonOff.png", "toggleButtonOffSelected.png", "toggleButtonOn.png", "toggleButtonOnSelected.png" };
static Place g_pic[P_ALL];
#define LETTERS 128
#define TALL 84                                  // of a line of letters in the font's own size
static struct { int16_t x, y, w, h, dx, dy, wide; } g_letter[LETTERS];
static int8_t g_kern[LETTERS][LETTERS];          // what is between two letters, more or less than usual
static uint8_t *g_font;                          // the font's picture, two bytes for each point: how white, how solid
static int g_font_w, g_font_h;
static float g_unit;                             // from the font's own size to that of the game's menus
static bool g_there;

static bool load(Pic *p, const char *name) {
    char path[200];
    snprintf(path, sizeof path, GAME_PICTURES "%s", name);
    p->px = (uint32_t *)(void *)fast_png_read(path, &p->w, &p->h);
    if (!p->px) LOGW("skin", "%s cannot be used", name);
    return p->px != NULL;
}
static void gone(Pic *p) { free(p->px); p->px = NULL; }
static float wide_of(const char *s) {            // in the font's own size
    int w = 0;
    for (const uint8_t *p = (const uint8_t *)s, *was = NULL; *p; was = p++) {
        if (*p >= LETTERS) continue;
        w += g_letter[*p].wide;
        if (was && *was < LETTERS) w += g_kern[*was][*p];
    }
    return (float)w;
}
static bool load_font(void) {
    int fd = vfs_open(GAME_PICTURES "Fonts/Blockheads_64.fnt");
    VfsStat st;
    char *t = NULL;
    bool ok = fd >= 0 && vfs_fstat(fd, &st) && st.size < 1u << 20 && (t = malloc(st.size + 1)) && vfs_read(fd, t, st.size) == (int)st.size;
    if (fd >= 0) vfs_close(fd);
    memset(g_kern, 0, sizeof g_kern);
    memset(g_letter, 0, sizeof g_letter);
    if (ok) t[st.size] = 0;
    for (char *line = ok ? t : NULL, *next; line; line = next) {
        int id, x, y, w, h, dx, dy, wide, a, b, by;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (sscanf(line, "char id=%d x=%d y=%d width=%d height=%d xoffset=%d yoffset=%d xadvance=%d", &id, &x, &y, &w, &h, &dx, &dy, &wide) == 8 && id > 0 && id < LETTERS) {
            g_letter[id].x = (int16_t)x; g_letter[id].y = (int16_t)y; g_letter[id].w = (int16_t)w; g_letter[id].h = (int16_t)h;
            g_letter[id].dx = (int16_t)dx; g_letter[id].dy = (int16_t)dy; g_letter[id].wide = (int16_t)wide;
        } else if (sscanf(line, "kerning first=%d second=%d amount=%d", &a, &b, &by) == 3 && a > 0 && a < LETTERS && b > 0 && b < LETTERS) {
            g_kern[a][b] = (int8_t)by;
        }
    }
    free(t);
    Pic p = { 0 };
    ok = ok && g_letter['A'].w && load(&p, "Fonts/Blockheads_64.png") && (g_font = malloc((size_t)p.w * (size_t)p.h * 2)) != NULL;
    if (ok) {
        g_font_w = p.w; g_font_h = p.h;
        for (int i = 0; i < p.w * p.h; i++) { g_font[i * 2] = (uint8_t)p.px[i]; g_font[i * 2 + 1] = (uint8_t)(p.px[i] >> 24); }
        for (int i = 0; i < LETTERS; i++) if (g_letter[i].x < 0 || g_letter[i].y < 0 || g_letter[i].x + g_letter[i].w > p.w || g_letter[i].y + g_letter[i].h > p.h) g_letter[i].w = 0;
        g_unit = 275 / wide_of("RESTORE DOUBLE-TIME");                     // so wide are these words in the game's own menu
    }
    gone(&p);
    return ok;
}

// ---- the sheet --------------------------------------------------------------------------------------------------------------------
// Everything a menu is made of is on one picture in video memory: the game's buttons, and each letter, corner and sign from the first time it is
// needed. A menu is then a list of places on it, and the graphics chip puts them on the screen, as it does for the game's own menus. (Until 0.11.1
// the processor painted the whole screen anew at every press: 0.2 to 0.45 s.)
#define ACROSS SKIN_SHEET_W
#define DOWN SKIN_SHEET_H
typedef struct { uint32_t key; Place at; short dx, dy; } Piece;            // dx, dy: where it lies, from the point it is asked for
enum { LETTER = 1u << 28, CORNER = 2u << 28, SIGN = 3u << 28, ARROW = 4u << 28 };
#define PIECES 2048                              // a power of two
static Piece g_piece[PIECES];
static int g_pieces, g_x, g_y, g_row;            // where the next one goes
static bool g_full;
static const Place g_white = { 1020, 508, 2, 2 };                          // a few white points in the corner
static bool room(int w, int h, Place *to) {
    if (g_x + w + 2 > ACROSS) { g_x = 0; g_y += g_row; g_row = 0; }
    if (g_y + h + 2 > DOWN - 6) { g_full = true; return false; }
    *to = (Place){ (short)(g_x + 1), (short)(g_y + 1), (short)w, (short)h };
    g_x += w + 2;
    if (h + 2 > g_row) g_row = h + 2;
    return true;
}
static void forget_pieces(void) { memset(g_piece, 0, sizeof g_piece); g_pieces = 0; g_full = false; }
static bool new_sheet(void) {                    // with the game's pictures on it
    uint32_t *all = calloc(ACROSS * DOWN, 4);
    bool ok = all != NULL;
    g_x = g_y = g_row = 0;
    forget_pieces();
    for (int i = 0; ok && i < P_ALL; i++) {
        Pic p = { 0 };
        ok = load(&p, g_names[i]) && room(p.w, p.h, &g_pic[i]);
        for (int y = 0; ok && y < p.h; y++) memcpy(all + (g_pic[i].y + y) * ACROSS + g_pic[i].x, p.px + y * p.w, (size_t)p.w * 4);
        gone(&p);
    }
    for (int y = DOWN - 6; ok && y < DOWN; y++) for (int x = ACROSS - 6; x < ACROSS; x++) all[y * ACROSS + x] = 0xffffffffu;
    if (ok) overlay_sheet(all);
    free(all);
    return ok;
}
static void start_over(void) {                   // the sheet is full: only what is needed now comes back
    LOGD("skin", "the sheet is full with %d pieces", g_pieces);
    forget_pieces();
    new_sheet();
}
static Piece *piece(uint32_t key, bool *fresh) {
    uint32_t i = (key * 2654435761u) >> 21;
    while (g_piece[i].key && g_piece[i].key != key) i = (i + 1) % PIECES;
    *fresh = !g_piece[i].key;
    if (*fresh) { if (g_pieces > PIECES * 3 / 4) { g_full = true; return NULL; } g_piece[i] = (Piece){ .key = key }; g_pieces++; }
    return &g_piece[i];
}
static bool put(Piece *p, const uint32_t *px, int w, int h, int dx, int dy) {
    if (w < 1 || h < 1) return true;             // a space
    if (!room(w, h, &p->at)) { p->at = (Place){ 0 }; return false; }
    p->dx = (short)dx; p->dy = (short)dy;
    overlay_sheet_part(p->at.x, p->at.y, w, h, px);
    return true;
}
void skin_close(void) { }                        // it stays: small, and the next menu is there at once
bool skin_open(void) {
    static bool failed;
    if (g_there || failed) return g_there;
    const uint64_t t = plat_us();
    g_there = load_font() && new_sheet();
    if (!g_there) { failed = true; free(g_font); g_font = NULL; }
    else LOGI("skin", "the game's buttons and letters are ready, in %u ms", (unsigned)((plat_us() - t) / 1000));
    return g_there;
}

// ---- what is on the screen ----------------------------------------------------------------------------------------------------------
#define QUADS 2600
static SkinQuad g_quad[QUADS];
static int g_n;
static float g_scale = 1, g_mid_x, g_mid_y;      // of what is painted at the moment: a button that was just pressed is a little smaller
static float g_cover[4];                         // the inside of a large window, where nothing shines through; no width: there is none
bool skin_cover(float to[4]) { memcpy(to, g_cover, sizeof g_cover); return g_n > 0 && g_cover[2] > 0; }
void skin_begin(void) { g_cover[2] = 0; g_n = 0; g_full = false; g_scale = 1; }
bool skin_end(void) {                            // false: it has to be painted once more
    if (!g_full) return true;
    start_over();
    return false;
}
void skin_show(void) { if (g_n) overlay_skin(g_quad, g_n); }
int skin_count(void) { return g_n; }
void skin_squeeze(float x, float y, float w, float h, float scale) { g_scale = scale; g_mid_x = x + w / 2; g_mid_y = y + h / 2; }
static uint32_t premul(uint32_t argb) {          // to what the chip wants: red first, and already less by how clear it is
    const uint32_t a = argb >> 24, r = (argb >> 16 & 255) * a / 255, g = (argb >> 8 & 255) * a / 255, b = (argb & 255) * a / 255;
    return a << 24 | b << 16 | g << 8 | r;
}
static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t top, uint32_t bottom) {
    if (g_n >= QUADS || x1 <= x0 || y1 <= y0) return;
    if (g_scale < 1) { x0 = g_mid_x + (x0 - g_mid_x) * g_scale; x1 = g_mid_x + (x1 - g_mid_x) * g_scale; y0 = g_mid_y + (y0 - g_mid_y) * g_scale; y1 = g_mid_y + (y1 - g_mid_y) * g_scale; }
    g_quad[g_n++] = (SkinQuad){ x0, y0, x1, y1, u0 / ACROSS, v0 / DOWN, u1 / ACROSS, v1 / DOWN, top, bottom };
}
static void plain(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom) { quad(x0, y0, x1, y1, g_white.x, g_white.y, g_white.x, g_white.y, top, bottom); }
void skin_box(float x, float y, float w, float h, uint32_t argb) { const uint32_t c = premul(argb); plain(x, y, x + w, y + h, c, c); }
static void whole(const Piece *p, float x, float y, uint32_t c) {
    if (p->at.w) quad(x + p->dx, y + p->dy, x + p->dx + p->at.w, y + p->dy + p->at.h, p->at.x, p->at.y, p->at.x + p->at.w, p->at.y + p->at.h, c, c);
}
#define WHITE 0xffffffffu
#define DARK 0xffabababu                         // two thirds, as the game makes a button that cannot be pressed

// A picture whose middle is stretched, from column "from" to column "to" of what it would be.
static void stretched(const Place *p, float x, float y, float w, float h, float from, float to, uint32_t c) {
    const float f = h / p->h, cap = 14 * f, mid = p->x + p->w / 2.0f;
    const float x0 = roundf(x), y0 = roundf(y), wide = roundf(w), y1 = y0 + roundf(h), v0 = p->y, v1 = p->y + p->h;
    const float a[4] = { 0, cap, wide - cap, wide };
    for (int i = 0; i < 3; i++) {
        const float l = most(a[i], from), r = least(a[i + 1], to);
        if (r <= l) continue;
        const float u0 = i == 0 ? p->x + l / f : i == 1 ? mid : p->x + p->w - (wide - l) / f, u1 = i == 0 ? p->x + r / f : i == 1 ? mid : p->x + p->w - (wide - r) / f;
        quad(x0 + l, y0, x0 + r, y1, u0, v0, u1, v1, c, c);
    }
}
void skin_button(float x, float y, float w, float h, SkinColor color, bool dark, bool finger) { if (g_there) stretched(&g_pic[P_BUTTON + color * 2 + finger], x, y, w, h, 0, w, dark ? DARK : WHITE); }
void skin_segment(float x, float y, float w, float h, int n, int on) {
    if (!g_there || n < 1) return;
    const float a = roundf(w * (float)on / (float)n), b = roundf(w * (float)(on + 1) / (float)n);
    stretched(&g_pic[P_BUTTON + SKIN_BLUE * 2], x, y, w, h, 0, a, WHITE);
    stretched(&g_pic[P_BUTTON + SKIN_GREEN * 2], x, y, w, h, a, b, WHITE);
    stretched(&g_pic[P_BUTTON + SKIN_BLUE * 2], x, y, w, h, b, w, WHITE);
}
void skin_switch(float x, float y, float h, bool on, bool finger) {
    if (!g_there) return;
    const Place *p = &g_pic[P_SWITCH + on * 2 + finger];
    const float x0 = roundf(x), y0 = roundf(y), n = roundf(h);
    quad(x0, y0, x0 + 2 * n, y0 + n, p->x, p->y, p->x + p->w, p->y + p->h, WHITE, WHITE);
}
void skin_switch_word(float x, float y, float h, bool on) { skin_text(x + (on ? h * 0.5f : h * 1.5f), y + h / 2 - 1, on ? "ON" : "OFF", h > 58 ? SKIN_SIZE : h * 0.42f, 1, SKIN_WHITE); }
void skin_arrow(float x, float y, int r, int way) {                        // a small triangle, white with a dark edge
    bool fresh;
    Piece *p = piece(ARROW | (uint32_t)r << 1 | (way > 0), &fresh);
    if (!p) return;
    if (fresh) {
        uint32_t px[32 * 40] = { 0 };
        const int w = r + 6, h = 2 * r + 5;      // from -2 on, and from -r - 2 on
        if (w > 32 || h > 40) return;
        for (int j = -r - 2; j <= r + 2; j++) for (int i = -2; i <= r + 3; i++) {
            const float in = (float)i - fabsf((float)j);                   // from the point backwards
            const int at = (j + r + 2) * w + (way > 0 ? r - i + 3 : i + 2);
            if (in >= 0 && i <= r) px[at] = WHITE; else if (in >= -2 && (float)i <= (float)r + 1.5f) px[at] = 0xff0e0604u;
        }
        put(p, px, w, h, way > 0 ? -3 : -2, -r - 2);
    }
    whole(p, roundf(x), roundf(y), WHITE);
}
float skin_sign(int button, float x, float y, float size) {                // of the Vita's buttons, painted once for each size
    bool fresh;
    const int s = (int)roundf(size), w = (int)ceilf(ui_button_width(button, (float)s));
    Piece *p = piece(SIGN | (uint32_t)button << 8 | (uint32_t)s, &fresh);
    if (!p) return (float)w;
    if (fresh) {
        uint32_t *px = calloc((size_t)(w + 4) * (size_t)(s + 4), 4);
        if (px) { ui_paint_on(px, w + 4, s + 4); ui_button(button, 2, 2, (float)s); ui_paint_on(NULL, 0, 0); put(p, px, w + 4, s + 4, -2, -2); }
        free(px);
    }
    whole(p, roundf(x), roundf(y), WHITE);
    return (float)w;
}

// ---- windows: a white edge, dark blue inside that gets lighter downwards ----------------------------------------------------------
static const Piece *corner(int r) {              // the top left one of a round box, white
    bool fresh;
    Piece *p = piece(CORNER | (uint32_t)r, &fresh);
    if (p && fresh) {
        uint32_t px[16 * 16];
        const int n = r + 1;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            const float dx = (float)r - (float)x - 0.5f, dy = (float)r - (float)y - 0.5f, d = sqrtf(most(dx, 0) * most(dx, 0) + most(dy, 0) * most(dy, 0)) + least(most(dx, dy), 0) - (float)r;
            px[y * n + x] = (uint32_t)(most(0, least(1, 0.5f - d)) * 255 + 0.5f) * 0x01010101u;
        }
        put(p, px, n, n, 0, 0);
    }
    return p;
}
// One band of a round box, from y0 to y1; c0 and c1: its colours there. A band at the top or the bottom has the corners in it.
static void band(float x, float w, float y0, float y1, const Piece *k, int end, uint32_t c0, uint32_t c1) {
    if (!end || !k || !k->at.w) { plain(x, y0, x + w, y1, c0, c1); return; }
    const float n = k->at.w, u0 = k->at.x, u1 = u0 + n, v0 = end < 0 ? k->at.y : k->at.y + n, v1 = end < 0 ? k->at.y + n : k->at.y;
    quad(x, y0, x + n, y1, u0, v0, u1, v1, c0, c1);
    quad(x + w - n, y0, x + w, y1, u1, v0, u0, v1, c0, c1);
    plain(x + n, y0, x + w - n, y1, c0, c1);
}
static uint32_t shade(float k) { return 0xff000000u | (uint32_t)(43 + 36 * k) << 16 | (uint32_t)(16 + 13 * k) << 8 | (uint32_t)(6 + 6 * k); }
static void round_box(float x, float y, float w, float h, float edge, int r, bool title) {
    x = roundf(x); y = roundf(y); w = roundf(w); h = roundf(h);
    const Piece *out = corner(r), *in = corner(r - (int)edge);
    const float n = (float)r + 1, m = (float)r - edge + 1, l = x + edge, t = y + edge, b = y + h - edge, wide = w - 2 * edge;
    band(x, w, y, y + n, out, -1, WHITE, WHITE);                           // the edge: all of it at the top and the bottom, two lines between
    plain(x, y + n, l + 1, y + h - n, WHITE, WHITE); plain(x + w - edge - 1, y + n, x + w, y + h - n, WHITE, WHITE);
    band(x, w, y + h - n, y + h, out, 1, WHITE, WHITE);
#define AT(Y) shade(((Y) - y) / h)
    if (title) {
        const uint32_t head = 0xff4f1d0cu, line = 0xffa58c83u;
        band(l, wide, t, t + m, in, -1, head, head);
        plain(l, t + m, l + wide, y + 45, head, head);
        plain(l, y + 45, l + wide, y + 48, line, line);
        plain(l, y + 48, l + wide, b - m, AT(y + 48), AT(b - m));
    } else {
        band(l, wide, t, t + m, in, -1, AT(t), AT(t + m));
        plain(l, t + m, l + wide, b - m, AT(t + m), AT(b - m));
    }
    band(l, wide, b - m, b, in, 1, AT(b - m), AT(b));
}
void skin_window(float x, float y, float w, float h, const char *title) {
    if (!g_there) return;
    round_box(x, y, w, h, title || h >= 100 ? 3 : 2, title ? 8 : 7, title != NULL);
    if (title && w * h > 200000 && x >= 0 && y >= 0 && x + w <= 960 && y + h <= 544) { g_cover[0] = roundf(x) + 9; g_cover[1] = roundf(y) + 9; g_cover[2] = roundf(w) - 18; g_cover[3] = roundf(h) - 18; }
    if (title) skin_fit(x + w / 2, y + 24, title, SKIN_SIZE, 1, SKIN_WHITE, w - 30);
}

// ---- letters ------------------------------------------------------------------------------------------------------------------------
float skin_width(const char *s, float size) { return g_there ? wide_of(s) * g_unit * size / SKIN_SIZE : 0; }
// Each letter is made once for a size, and for three places between two points of the screen: smaller than in the font, each point the middle
// of all points of the font that lie under it.
#define PARTS 3
static const Piece *letter(int c, int size4, int part) {
    bool fresh;
    Piece *p = piece(LETTER | (uint32_t)c << 12 | (uint32_t)size4 << 2 | (uint32_t)part, &fresh);
    if (!p || !fresh || !g_letter[c].w) return p;
    static uint32_t px[80 * 80];
    static float acc[2 * 80];
    const float k = g_unit * (float)size4 / 4 / SKIN_SIZE, across = 1 / k, down = (float)TALL / roundf(TALL * k), left = (float)g_letter[c].dx * k + (float)part / PARTS, top = (float)(g_letter[c].dy > 0 ? g_letter[c].dy : 0);
    const int x0 = (int)floorf(left), y0 = (int)(top / down), w = (int)ceilf(left + (float)g_letter[c].w * k) - x0, h = (int)ceilf((top + (float)g_letter[c].h) / down) - y0;
    if (w < 1 || h < 1 || w > 80 || h > 80) return p;
    const uint8_t *from = g_font + (g_letter[c].y * g_font_w + g_letter[c].x) * 2;
    static struct { short from, n; float k[14]; } col[80];     // how much of each column of the font lies under a column of the screen
    if (across > 11) return p;
    for (int i = 0; i < w; i++) {
        const float l = ((float)(x0 + i) - left) * across, r = l + across;
        int sx = l > 0 ? (int)l : 0, n = 0;
        col[i].from = (short)sx;
        for (; sx < g_letter[c].w && (float)sx < r; sx++) col[i].k[n++] = least(r, (float)sx + 1) - most(l, (float)sx);
        col[i].n = (short)n;
    }
    for (int j = 0; j < h; j++) {
        const float a = (float)(y0 + j) * down - top, b = a + down;
        memset(acc, 0, (size_t)w * 2 * sizeof *acc);
        for (int sy = a > 0 ? (int)a : 0; sy < g_letter[c].h && (float)sy < b; sy++) {
            const float ky = least(b, (float)sy + 1) - most(a, (float)sy);
            const uint8_t *row = from + sy * g_font_w * 2;
            for (int i = 0; i < w; i++) {
                const uint8_t *at = row + col[i].from * 2;
                float white = 0, solid = 0;
                for (int n = 0; n < col[i].n; n++) { white += col[i].k[n] * at[n * 2]; solid += col[i].k[n] * at[n * 2 + 1]; }
                acc[i * 2] += white * ky; acc[i * 2 + 1] += solid * ky;
            }
        }
        for (int i = 0; i < w; i++) {
            const uint32_t v = (uint32_t)(acc[i * 2] / (across * down) + 0.5f), o = (uint32_t)(acc[i * 2 + 1] / (across * down) + 0.5f), solid = o > 255 ? 255 : o, white = v > solid ? solid : v;
            px[j * w + i] = solid << 24 | white * 0x010101u;
        }
    }
    put(p, px, w, h, x0, y0);
    return p;
}
static void words(float x, float y, const char *s, int n, float size, int align, uint32_t color) {
    char t[160];
    if (!g_there || n < 1) return;
    if (n > (int)sizeof t - 1) n = sizeof t - 1;
    memcpy(t, s, (size_t)n);
    t[n] = 0;
    int size4 = (int)(size * 4 + 0.01f);
    if (size4 > 255) size4 = 255;
    const float k = g_unit * (float)size4 / 4 / SKIN_SIZE, w = wide_of(t) * k, from = roundf(align == 1 ? x - w / 2 : align == 2 ? x - w : x), top = roundf(y - 32 * k);
    const uint32_t c = premul(0xff000000u | color);
    int at = 0;
    for (const uint8_t *p = (const uint8_t *)t, *was = NULL; *p; was = p++) {
        if (*p >= LETTERS) continue;
        if (was && *was < LETTERS) at += g_kern[*was][*p];
        const int third = (int)lroundf((from + (float)at * k) * PARTS), part = third % PARTS;
        const Piece *l = third >= 0 ? letter(*p, size4, part) : NULL;
        if (l) whole(l, (float)(third / PARTS), top, c);
        at += g_letter[*p].wide;
    }
}
void skin_text(float x, float y, const char *s, float size, int align, uint32_t color) { words(x, y, s, (int)strlen(s), size, align, color); }
void skin_fit(float x, float y, const char *s, float size, int align, uint32_t color, float most) {
    const float w = skin_width(s, size);
    skin_text(x, y, s, w > most && w > 0 ? size * most / w : size, align, color);
}
int skin_lines(float x, float y, float w, const char *s, float size, float step, int align, uint32_t color, bool draw) {
    int n = 0;
    while (*s) {
        const char *end = s, *fits = NULL;
        while (*end && *end != '\n') {           // word after word
            const char *word = end;
            while (*word == ' ') word++;
            while (*word && *word != ' ' && *word != '\n') word++;
            char t[160];
            const size_t l = (size_t)(word - s);
            if (l >= sizeof t) break;
            memcpy(t, s, l);
            t[l] = 0;
            if (skin_width(t, size) > w && fits) break;
            end = fits = word;
        }
        if (draw) words(x, y + (float)n * step, s, (int)(end - s), size, align, color);
        n++;
        s = end;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return n;
}
