// See ui.h. Views hold their frame in screen pixels, as Apportable gives them. Text is drawn with the game's own font.
#include "signs.h"
#include "ui.h"
#include "skin.h"
#include "sign_text.h"
#include "controls_screen.h"
#include "menu.h"
#include "../android/bionic.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/game.h"
#include "../game/photo.h"
#include "../platform/platform.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#define W 960
#define H 544
#define ARGS jobject self, const jvalue *a, struct JMethod *m

typedef struct { int refs, w, h; uint32_t *px; } Picture;                 // RGBA, premultiplied
typedef enum { V_VIEW, V_WINDOW, V_LABEL, V_BUTTON, V_IMAGE, V_SCROLL, V_FIELD } Kind;
typedef struct View {
    int refs;                                    // the Java object, and the parent
    Kind kind;
    float l, t, w, h, ox, oy;                    // frame; ox, oy: scrolled by
    bool hidden, clip, highlighted, disabled;
    bool many;                                   // V_FIELD: a text of several lines (a sign, or a long message)
    bool fixed;                                  // of those: only to be read, as the long messages of the tutorial are
    int object;                                  // the game's own object behind it
    float alpha;
    uint32_t bg, color;                          // ARGB as Android writes them
    char *text;
    float size;
    int align, lines;
    Picture *pic[2];                             // image or background; highlighted
    struct View *parent, **child;
    int n, cap;
} View;

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static View *g_window;
static bool g_dirty, g_visible;                  // the views of the game: painted by the processor into a picture as large as the screen
static bool g_new_skin, g_skin;                   // our menus and the look of the pop-ups (skin.c): something changed; they are on the screen

// ---- system alerts (UIAlertView): drawn by us entirely ---------------------------------------------------
typedef struct Alert { int refs, object, cancel; char *title, *message, *cancel_title; struct { char *t; int index; } b[4]; int nb; bool shown; View *field; struct Alert *next; } Alert;
static Alert *g_alert;                           // the one on screen; next: waiting ones

static jvalue V(int64_t v) { return (jvalue){ .j = v }; }
static char *copy_text(jobject s) { const char *t = jni_string_utf(s); return strdup(t ? t : ""); }

// ---- the tree ----------------------------------------------------------------------------------------------
static void pic_unref(Picture *p) { if (p && --p->refs == 0) { free(p->px); free(p); } }
static void view_unref(View *v) {
    if (!v || --v->refs > 0) return;
    for (int i = 0; i < v->n; i++) { v->child[i]->parent = NULL; view_unref(v->child[i]); }
    if (g_window == v) g_window = NULL;
    pic_unref(v->pic[0]);
    pic_unref(v->pic[1]);
    free(v->child);
    free(v->text);
    free(v);
}
static void on_free_view(void *p) { pthread_mutex_lock(&g_m); view_unref(p); pthread_mutex_unlock(&g_m); }
static void on_free_pic(void *p) { pthread_mutex_lock(&g_m); pic_unref(p); pthread_mutex_unlock(&g_m); }
static View *view_of(jobject o) { return o && o->payload_free == on_free_view ? o->payload : NULL; }
static Picture *pic_of(jobject o) { return o && o->payload_free == on_free_pic ? o->payload : NULL; }

static float field_of(jobject o, const char *n) { jvalue v = { .j = 0 }; return o && jni_get_field(o, n, &v) ? v.f : 0; }
static void frame_from(View *v, jobject rect) {
    v->l = field_of(rect, "left"); v->t = field_of(rect, "top");
    v->w = field_of(rect, "right") - v->l; v->h = field_of(rect, "bottom") - v->t;
}
static jvalue v_create(ARGS) {                   // (context, object[, frame])
    static const struct { const char *cls; Kind k; } kinds[] = { { "Window", V_WINDOW }, { "Label", V_LABEL }, { "Button", V_BUTTON }, { "ImageView", V_IMAGE }, { "ScrollView", V_SCROLL }, { "TextField", V_FIELD }, { "TextView", V_FIELD } };
    const char *cls = m->cls->name, *shrt = strrchr(cls, '/') + 1;
    View *v = calloc(1, sizeof *v);
    if (!v) return V(0);
    v->refs = 1;
    v->alpha = 1;
    v->color = 0xff000000u;
    v->size = 28;
    v->lines = 1;
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++) if (!strcmp(kinds[i].cls, shrt)) v->kind = kinds[i].k;
    if (m->nargs > 2) frame_from(v, a[2].l);
    v->object = a[1].i;
    v->many = !strcmp(shrt, "TextView");
    jobject o = jni_new_object(cls);
    jni_obj_set_payload(o, v, on_free_view);
    if (v->kind == V_WINDOW) { v->w = W; v->h = H; g_window = v; }
    return (jvalue){ .l = o };
}
#define ON(v, code) do { View *v = view_of(self); if (v) { pthread_mutex_lock(&g_m); code; g_dirty = true; pthread_mutex_unlock(&g_m); } return V(0); } while (0)
static void detach(View *c) {
    View *p = c->parent;
    if (!p) return;
    for (int i = 0; i < p->n; i++) if (p->child[i] == c) { memmove(p->child + i, p->child + i + 1, (size_t)(--p->n - i) * sizeof *p->child); break; }
    c->parent = NULL;
    view_unref(c);
}
static void attach(View *p, View *c, int at) {
    if (!c || c == p) return;
    c->refs++;                                   // so that detach() cannot be its end
    detach(c);
    if (p->n == p->cap) {
        View **n = realloc(p->child, (size_t)(p->cap ? p->cap * 2 : 8) * sizeof *n);
        if (!n) { c->refs--; return; }
        p->child = n;
        p->cap = p->cap ? p->cap * 2 : 8;
    }
    if (at < 0 || at > p->n) at = p->n;
    memmove(p->child + at + 1, p->child + at, (size_t)(p->n - at) * sizeof *p->child);
    p->child[at] = c;
    p->n++;
    c->parent = p;
}
static Alert *alert_of(jobject o);
static jvalue v_add(ARGS) {
    Alert *x = alert_of(self);                   // a system pop-up that asks for a name: only its text is of use
    View *c = view_of(a[0].l);
    if (x && c && c->kind == V_FIELD) { pthread_mutex_lock(&g_m); c->refs++; view_unref(x->field); x->field = c; g_dirty = true; pthread_mutex_unlock(&g_m); }
    ON(v, attach(v, c, -1));
}
static jvalue v_insert(ARGS) { ON(v, attach(v, view_of(a[0].l), a[1].i)); }
static jvalue v_remove(ARGS) { ON(v, View *c = view_of(a[0].l); if (c && c->parent == v) detach(c)); }
static jvalue v_move(ARGS) { ON(v, if (a[0].i >= 0 && a[0].i < v->n) attach(v, v->child[a[0].i], a[1].i)); }
static jvalue v_frame(ARGS) { ON(v, frame_from(v, a[0].l)); }
static jvalue v_hidden(ARGS) { ON(v, v->hidden = a[0].z); }
static jvalue t_editable(ARGS) { ON(v, v->fixed = !a[0].z; if (v->fixed) v->align = 1); }                       // a long message. The game wants it in the middle, but the iOS layer does not pass that on
static jvalue v_alpha(ARGS) { ON(v, v->alpha = a[0].f); }
static jvalue v_bg(ARGS) { ON(v, v->bg = (uint32_t)a[0].i); }
static jvalue v_clip(ARGS) { ON(v, v->clip = a[0].z); }
static jvalue v_scroll(ARGS) { ON(v, v->ox = (float)a[0].i; v->oy = (float)a[1].i); }
static jvalue l_text(ARGS) { char *t = copy_text(a[0].l); View *v = view_of(self); if (!v) free(t); ON(w, free(w->text); w->text = t); }
static jvalue l_font(ARGS) { ON(v, v->size = a[1].f); }
static jvalue l_align(ARGS) { ON(v, v->align = a[0].i); }
static jvalue l_lines(ARGS) { ON(v, v->lines = a[0].i); }
static jvalue l_color(ARGS) { ON(v, v->color = (uint32_t)a[0].i); }
static jvalue l_get_text(ARGS) { View *v = view_of(self); return (jvalue){ .l = jni_new_string(v && v->text ? v->text : "") }; }
static jvalue b_highlight(ARGS) { ON(v, v->highlighted = a[0].z); }
static jvalue b_enabled(ARGS) { ON(v, v->disabled = !a[0].z); }
static void set_pic(View *v, int i, Picture *p) { if (p) p->refs++; pic_unref(v->pic[i]); v->pic[i] = p; }
static jvalue i_image(ARGS) { ON(v, set_pic(v, 0, pic_of(a[0].l))); }
static jvalue i_remove(ARGS) { ON(v, set_pic(v, 0, NULL)); }
static jvalue b_picture(ARGS) { ON(v, if (a[1].i == 0 || a[1].i == 1) set_pic(v, a[1].i, pic_of(a[0].l))); }
static jvalue nothing(ARGS) { return V(0); }

// android.graphics.Bitmap: the game makes one and copies its pixels in
static jvalue bm_create(ARGS) {
    if (a[0].i <= 0 || a[1].i <= 0 || a[0].i > 4096 || a[1].i > 4096) return V(0);
    Picture *p = calloc(1, sizeof *p);
    if (!p || !(p->px = calloc((size_t)a[0].i * (size_t)a[1].i, 4))) { free(p); return V(0); }
    p->refs = 1; p->w = a[0].i; p->h = a[1].i;
    jobject o = jni_new_object("android/graphics/Bitmap");
    jni_obj_set_payload(o, p, on_free_pic);
    return (jvalue){ .l = o };
}
static jvalue bm_copy(ARGS) {
    Picture *p = pic_of(self);
    jobject b = a[0].l;
    if (!p || !b || !b->payload || b->payload_free) return V(0);
    size_t n = (size_t)p->w * (size_t)p->h * 4;
    if (b->count > 0 && (size_t)b->count < n) n = (size_t)b->count;
    pthread_mutex_lock(&g_m);
    memcpy(p->px, b->payload, n);
    g_dirty = true;
    pthread_mutex_unlock(&g_m);
    return V(0);
}
static jvalue bm_w(ARGS) { Picture *p = pic_of(self); return V(p ? p->w : 0); }
static jvalue bm_h(ARGS) { Picture *p = pic_of(self); return V(p ? p->h : 0); }

// ---- painting ------------------------------------------------------------------------------------------------
static uint32_t *g_px;                           // the pop-ups' own picture, as large as the screen
static struct { uint32_t *px; int w, h; bool own; } g_to;                  // what is painted on
typedef struct { int x0, y0, x1, y1; } Clip;
static inline void over(uint32_t *d, uint32_t s) {                          // s: premultiplied RGBA (alpha on top)
    uint32_t ia = 255 - (s >> 24);
    if (!ia) { *d = s; return; }
    if (!s) return;
    uint32_t rb = (*d & 0xff00ffu) * ia + 0x800080u, ag = (*d >> 8 & 0xff00ffu) * ia + 0x800080u;
    rb = ((rb + (rb >> 8 & 0xff00ffu)) >> 8) & 0xff00ffu;
    ag = (ag + (ag >> 8 & 0xff00ffu)) & 0xff00ff00u;
    *d = s + (rb | ag);
}
static inline uint32_t scale_px(uint32_t s, uint32_t k) {                   // all four channels times k/255
    uint32_t rb = (s & 0xff00ffu) * k + 0x800080u, ag = (s >> 8 & 0xff00ffu) * k + 0x800080u;
    return (((rb + (rb >> 8 & 0xff00ffu)) >> 8) & 0xff00ffu) | ((ag + (ag >> 8 & 0xff00ffu)) & 0xff00ff00u);
}
static uint32_t premul(uint32_t argb) { uint32_t al = argb >> 24; return scale_px(0xff000000u | (argb & 0xff) << 16 | (argb & 0xff00) | (argb >> 16 & 0xff), al); }
static Clip meet(Clip c, float l, float t, float w, float h) {
    int x0 = (int)floorf(l), y0 = (int)floorf(t), x1 = (int)ceilf(l + w), y1 = (int)ceilf(t + h);
    return (Clip){ x0 > c.x0 ? x0 : c.x0, y0 > c.y0 ? y0 : c.y0, x1 < c.x1 ? x1 : c.x1, y1 < c.y1 ? y1 : c.y1 };
}
__attribute__((optimize("O3"))) static void fill(Clip c, float l, float t, float w, float h, uint32_t argb, uint32_t alpha) {
    uint32_t s = scale_px(premul(argb), alpha);
    c = meet(c, l, t, w, h);
    if (!(s >> 24) || c.x0 >= c.x1) return;
    const uint32_t ia = 255 - (s >> 24);
    for (int y = c.y0; y < c.y1; y++) {
        uint32_t *restrict d = &g_to.px[y * g_to.w];
        if (!ia) for (int x = c.x0; x < c.x1; x++) d[x] = s;
        else for (int x = c.x0; x < c.x1; x++) {                            // over(), without its questions: the compiler does four at a time
            uint32_t rb = (d[x] & 0xff00ffu) * ia + 0x800080u, ag = (d[x] >> 8 & 0xff00ffu) * ia + 0x800080u;
            rb = ((rb + (rb >> 8 & 0xff00ffu)) >> 8) & 0xff00ffu;
            ag = (ag + (ag >> 8 & 0xff00ffu)) & 0xff00ff00u;
            d[x] = s + (rb | ag);
        }
    }
    if (c.y0 < c.y1 && g_to.own) g_visible = true;
}
static void columns(Clip c, float l, float t, float w, float h, const Picture *p, int from, int n, uint32_t alpha) {                     // n columns of it, from that one on
    if (!p || w < 1 || h < 1) return;
    c = meet(c, l, t, w, h);
    if (c.x0 >= c.x1 || c.y0 >= c.y1) return;
    g_visible = true;
    int32_t dx = (int32_t)((float)n / w * 65536), dy = (int32_t)((float)p->h / h * 65536);
    for (int y = c.y0; y < c.y1; y++) {
        int sy = (int)(((int64_t)((float)(y - l * 0) - t) * dy) >> 16);
        const uint32_t *row = p->px + (sy < 0 ? 0 : sy >= p->h ? p->h - 1 : sy) * p->w;
        int64_t sx = (int64_t)((float)c.x0 - l) * dx;
        for (int x = c.x0; x < c.x1; x++, sx += dx) {
            int i = (int)(sx >> 16);
            uint32_t s = row[from + (i < 0 ? 0 : i >= n ? n - 1 : i)];
            over(&g_to.px[y * g_to.w + x], alpha == 255 ? s : scale_px(s, alpha));
        }
    }
}
static void picture(Clip c, float l, float t, float w, float h, const Picture *p, uint32_t alpha) { if (p) columns(c, l, t, w, h, p, 0, p->w, alpha); }
// A button that is wider than its picture: only the middle is stretched, so that its edges and corners stay as they are.
static void button(Clip c, float l, float t, float w, float h, const Picture *p, uint32_t alpha) {
    if (!p || p->h < 1) return;
    const int edge = p->h / 4;
    const float by = h / (float)p->h, side = floorf((float)edge * by + 0.5f);
    if (w < (float)p->w * by + 2 || p->w < edge * 3) { picture(c, l, t, w, h, p, alpha); return; }
    columns(c, l, t, side, h, p, 0, edge, alpha);
    columns(c, l + side, t, w - 2 * side, h, p, edge, p->w - 2 * edge, alpha);
    columns(c, l + w - side, t, side, h, p, p->w - edge, edge, alpha);
}

static FT_Library g_ft;
static FT_Face g_face;
static uint8_t *g_font_file;                     // FreeType reads from it as long as the face lives
static bool font_ready(void) {
    static bool tried;
    if (tried) return g_face != NULL;
    tried = true;
    int fd = vfs_open(BIONIC_APK_PATH "/BlockheadsFont-Regular.otf");
    VfsStat st;
    if (fd < 0 || !vfs_fstat(fd, &st) || !(g_font_file = malloc(st.size)) || vfs_read(fd, g_font_file, st.size) != (int)st.size || FT_Init_FreeType(&g_ft) ||
        FT_New_Memory_Face(g_ft, g_font_file, (FT_Long)st.size, 0, &g_face)) { LOGW("ui", "the game's font cannot be used; pop-ups have no text"); g_face = NULL; }
    if (fd >= 0) vfs_close(fd);
    return g_face != NULL;
}
static uint32_t next_char(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p++;
    int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (more) c &= 0x3fu >> more;
    while (more-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 0x3f);
    *s = (const char *)p;
    return c;
}
// Letters are drawn once for each size and kept: FreeType takes about a tenth of a millisecond for one on the Vita, and a page of text has 1500.
typedef struct { uint32_t ch; uint16_t size, w, h; int16_t left, top; float wide; uint8_t *bits; bool used, drawn; } Letter;
#define LETTERS 1024                             // a power of two
static Letter g_letter[LETTERS];
static int g_letters, g_size;
static void letter_size(float size) { g_size = (int)lroundf(size); }
static Letter *letter(uint32_t ch, bool drawn) {
    if (g_letters > LETTERS * 3 / 4) { for (int i = 0; i < LETTERS; i++) free(g_letter[i].bits); memset(g_letter, 0, sizeof g_letter); g_letters = 0; }
    uint32_t at = (ch * 31 + (uint32_t)g_size * 1031) & (LETTERS - 1);
    while (g_letter[at].used && (g_letter[at].ch != ch || g_letter[at].size != g_size)) at = (at + 1) & (LETTERS - 1);
    Letter *l = &g_letter[at];
    if (l->used && (l->drawn || !drawn)) return l;
    if (!l->used) { *l = (Letter){ .ch = ch, .size = (uint16_t)g_size, .used = true }; g_letters++; }
    l->drawn = drawn;
    FT_Set_Pixel_Sizes(g_face, 0, (FT_UInt)g_size);
    if (FT_Load_Char(g_face, ch, drawn ? FT_LOAD_RENDER : FT_LOAD_DEFAULT)) return l;
    const FT_GlyphSlot g = g_face->glyph;
    if (!drawn || !l->wide) l->wide = (float)g->advance.x / 64;
    if (!drawn || !g->bitmap.rows || !g->bitmap.width || !(l->bits = malloc((size_t)g->bitmap.rows * g->bitmap.width))) return l;
    l->w = (uint16_t)g->bitmap.width; l->h = (uint16_t)g->bitmap.rows; l->left = (int16_t)g->bitmap_left; l->top = (int16_t)g->bitmap_top;
    for (int y = 0; y < l->h; y++) memcpy(l->bits + y * l->w, g->bitmap.buffer + y * g->bitmap.pitch, l->w);
    return l;
}
static float glyph_width(uint32_t c) { return letter(c, false)->wide; }
static void glyph(Clip c, float x, float base, uint32_t ch, uint32_t color, uint32_t alpha) {
    const Letter *g = letter(ch, true);
    const int gx = (int)lroundf(x) + g->left, gy = (int)lroundf(base) - g->top;
    const int from = c.x0 > gx ? c.x0 - gx : 0, to = gx + g->w > c.x1 ? c.x1 - gx : g->w;
    for (int y = c.y0 > gy ? c.y0 - gy : 0; g->bits && y < g->h && gy + y < c.y1; y++) {
        uint32_t *d = &g_to.px[(gy + y) * g_to.w + gx];
        const uint8_t *k = g->bits + y * g->w;
        for (int i = from; i < to; i++) if (k[i]) over(&d[i], scale_px(scale_px(color, k[i]), alpha));
    }
    if (g_to.own) g_visible = true;
}
#define MAX_LINES 40
typedef struct { const char *from, *to; float w; } Line;
static int break_lines(const char *s, float width, int most, Line *out) {
    int n = 0;
    while (n < most) {
        const char *p = s, *space = NULL;
        float w = 0, wspace = 0;
        while (*p && *p != '\n') {
            const char *q = p;
            uint32_t c = next_char(&q);
            float g = glyph_width(c);
            if (c == ' ') { space = p; wspace = w; }
            if (w + g > width + 0.5f && p > s && most > 1) break;
            w += g;
            p = q;
        }
        if (!*p || *p == '\n') { out[n++] = (Line){ s, p, w }; if (!*p) break; s = p + 1; }
        else if (space && space > s) { out[n++] = (Line){ s, space, wspace }; s = space + 1; }
        else { out[n++] = (Line){ s, p, w }; s = p; }
    }
    return n;
}
// Text in a box, centred from top to bottom as iOS labels are. Returns its height (draw = false: only that).
static float text(Clip c, float l, float t, float w, float h, const char *s, float size, int align, int lines, uint32_t argb, uint32_t alpha, bool draw) {
    if (!s || !*s || !font_ready() || size < 4) return 0;
    letter_size(size);
    FT_Set_Pixel_Sizes(g_face, 0, (FT_UInt)g_size);
    float step = (float)g_face->size->metrics.height / 64, up = (float)g_face->size->metrics.ascender / 64;
    Line ln[MAX_LINES];
    int n = break_lines(s, w, lines > 0 && lines < MAX_LINES ? lines : MAX_LINES, ln);
    float total = step * (float)n, y = t + (h - total) / 2;
    if (!draw) return total;
    uint32_t color = premul(argb);
    for (int i = 0; i < n; i++, y += step) {
        float x = l + (align == 1 ? (w - ln[i].w) / 2 : align == 2 ? w - ln[i].w : 0);
        for (const char *p = ln[i].from; p < ln[i].to;) {
            uint32_t ch = next_char(&p);
            float g = glyph_width(ch);
            glyph(c, x, y + up, ch, color, alpha);
            x += g;
        }
    }
    return total;
}

static void paint(const View *v, float px, float py, Clip c, float alpha) {
    alpha *= v->alpha;
    if (v->hidden || alpha <= 0.004f) return;
    float l = px + v->l, t = py + v->t;
    uint32_t al = (uint32_t)(alpha * 255 + 0.5f);
    if (v->clip || v->kind == V_SCROLL) c = meet(c, l, t, v->w, v->h);
    // The view the game draws in is a view as well, with an opaque background behind the game: leave it out.
    bool behind = v->parent && v->parent->kind == V_WINDOW && (v->bg >> 24) == 255 && v->w * v->h > W * H * 0.9f;
    if (v->kind != V_WINDOW && !behind) fill(c, l, t, v->w, v->h, v->bg, al);
    const Picture *p = v->highlighted && v->pic[1] ? v->pic[1] : v->pic[0];
    (v->kind == V_BUTTON ? button : picture)(c, l, t, v->w, v->h, p, v->disabled ? al / 2 : al);
    if (v->many) {
        const float w = v->w - 16;
        float size = v->size, tall = text(c, 0, 0, w, 0, v->text, size, 0, 0, 0, 0, false);
        // A message with more to say than there is room for: a finger could move it on a phone, but nothing tells that there is more. Smaller letters show all of it.
        while (v->fixed && tall > v->h - 12 && size > v->size * 0.6f) tall = text(c, 0, 0, w, 0, v->text, size -= 1, 0, 0, 0, 0, false);
        text(meet(c, l, t, v->w, v->h), l + 8, t + 6, w, tall, v->text, size, v->align, 0, v->color, al, true);
    } else if (v->kind == V_LABEL || v->kind == V_FIELD) text(meet(c, l - 4, t - 4, v->w + 8, v->h + 8), l, t, v->w, v->h, v->text, v->size, v->align, v->lines, v->color, al, true);
    for (int i = 0; i < v->n; i++) paint(v->child[i], l - v->ox, t - v->oy, c, alpha);
}

// ---- system alerts ---------------------------------------------------------------------------------------------
static void alert_unref(Alert *x) {
    if (--x->refs > 0) return;
    free(x->title); free(x->message); free(x->cancel_title);
    view_unref(x->field);
    for (int i = 0; i < x->nb; i++) free(x->b[i].t);
    free(x);
}
static void on_free_alert(void *p) { pthread_mutex_lock(&g_m); alert_unref(p); pthread_mutex_unlock(&g_m); }
static Alert *alert_of(jobject o) { return o && o->payload_free == on_free_alert ? o->payload : NULL; }
static jvalue a_create(ARGS) {
    Alert *x = calloc(1, sizeof *x);
    if (!x) return V(0);
    x->refs = 1; x->object = a[1].i; x->cancel = -1;
    jobject o = jni_new_object("com/apportable/ui/AlertView");
    jni_obj_set_payload(o, x, on_free_alert);
    return (jvalue){ .l = o };
}
#define ON_ALERT(x, code) do { Alert *x = alert_of(self); if (x) { pthread_mutex_lock(&g_m); code; g_dirty = true; pthread_mutex_unlock(&g_m); } return V(0); } while (0)
static jvalue a_title(ARGS) { char *t = copy_text(a[0].l); ON_ALERT(x, free(x->title); x->title = t); }
static jvalue a_message(ARGS) { char *t = strdup(photo_words(jni_string_utf(a[0].l) ? jni_string_utf(a[0].l) : "")); ON_ALERT(x, free(x->message); x->message = t); }
static jvalue a_cancel_index(ARGS) { ON_ALERT(x, x->cancel = a[0].i); }
static jvalue a_cancel_title(ARGS) { char *t = copy_text(a[0].l); ON_ALERT(x, free(x->cancel_title); x->cancel_title = t); }
static jvalue a_button(ARGS) { char *t = copy_text(a[0].l); ON_ALERT(x, if (x->nb < 4) { x->b[x->nb].t = t; x->b[x->nb++].index = a[1].i; } else free(t)); }
static int g_stay[2];                            // random play on the bench stays in the game: "Exit?" is always answered with no
static void alert_in(Alert *x) {                 // with g_m held
    if (plat_is_bench() && getenv("BH_STAY") && x->title && !strcmp(x->title, "Exit?")) { g_stay[0] = x->object; g_stay[1] = x->cancel; }
    x->shown = true; x->next = NULL;
    Alert **p = &g_alert;
    while (*p) p = &(*p)->next;
    *p = x;
    LOGI("ui", "alert: %s: %s", x->title ? x->title : "", x->message ? x->message : "");
}
static jvalue a_show(ARGS) { ON_ALERT(x, if (!x->shown) { x->refs++; alert_in(x); }); }
void ui_notice(const char *title, const char *message) {
    Alert *x = calloc(1, sizeof *x);
    if (!x) return;
    x->refs = 1; x->cancel = -1;
    x->title = strdup(title); x->message = strdup(message); x->cancel_title = strdup("OK");
    pthread_mutex_lock(&g_m);
    alert_in(x);
    g_dirty = true;
    pthread_mutex_unlock(&g_m);
}
static bool alert_out(Alert *x) {                // with g_m held
    for (Alert **p = &g_alert; *p; p = &(*p)->next) if (*p == x) { *p = x->next; x->shown = false; alert_unref(x); g_dirty = true; return true; }
    return false;
}
static jvalue a_dismiss(ARGS) { ON_ALERT(x, alert_out(x)); }

typedef struct { const char *t; int index; float x, y, w, h; } Choice;
#define FIELD 52                                 // the height of the text in a pop-up that asks for one
static int alert_layout(const Alert *x, float *bx, float *by, float *bh, float *mh, Choice *ch) {
    static const char ok[] = "OK";
    int n = 0;
    if (x->cancel_title && *x->cancel_title) ch[n++] = (Choice){ .t = x->cancel_title, .index = x->cancel >= 0 ? x->cancel : 0 };
    for (int i = 0; i < x->nb && n < 5; i++) if (x->b[i].t && !(x->cancel_title && x->b[i].index == x->cancel)) ch[n++] = (Choice){ .t = x->b[i].t, .index = x->b[i].index };
    if (!n) ch[n++] = (Choice){ .t = ok, .index = 0 };
    const float w = 560;
    *mh = text((Clip){ 0, 0, 0, 0 }, 0, 0, w - 48, 0, x->message, 22, 1, 0, 0, 0, false);
    bool side = n <= 2;
    float top = 64 + *mh + 24 + (x->field ? FIELD : 0);
    *bh = top + (side ? 60 : 60 * (float)n) + 16;
    *bx = (W - w) / 2;
    *by = (H - *bh) / 2;
    for (int i = 0; i < n; i++) {
        float bw = side ? (w - 48 - 16 * (float)(n - 1)) / (float)n : w - 48;
        ch[i].x = *bx + 24 + (side ? (bw + 16) * (float)i : 0);
        ch[i].y = *by + top + (side ? 0 : 60 * (float)i);
        ch[i].w = bw;
        ch[i].h = 52;
    }
    return n;
}
static void paint_alert(const Alert *x) {
    Clip all = { 0, 0, W, H };
    float bx, by, bh, mh;
    Choice ch[6];
    int n = alert_layout(x, &bx, &by, &bh, &mh, ch);
    if (skin_open()) {                           // as the game's own windows look
        const float size = 20;
        int lines = x->message ? skin_lines(0, 0, 508, x->message, size, 0, 1, 0, false) : 0;
        const float step = lines ? fminf(27, mh / (float)lines) : 0;
        skin_box(0, 0, W, H, 0xa0060a22u);
        skin_window(bx, by, 560, bh, NULL);
        skin_fit(480, by + 36, x->title ? x->title : "", SKIN_SIZE, 1, SKIN_WHITE, 520);
        if (lines) skin_lines(480, by + 64 + mh / 2 - (float)(lines - 1) * step / 2, 508, x->message, size, step, 1, SKIN_WHITE, true);
        if (x->field) {
            skin_window(bx + 24, by + 66 + mh, 512, FIELD - 6, NULL);
            skin_fit(480, by + 66 + mh + (FIELD - 6) / 2.0f, x->field->text ? x->field->text : "", SKIN_SIZE, 1, SKIN_WHITE, 490);
        }
        for (int i = 0; i < n; i++) { skin_button(ch[i].x, ch[i].y, ch[i].w, ch[i].h, SKIN_BLUE, false, false); skin_fit(ch[i].x + ch[i].w / 2, ch[i].y + ch[i].h / 2 - 1, ch[i].t, 24, 1, SKIN_WHITE, ch[i].w - 16); }
        return;
    }
    fill(all, 0, 0, W, H, 0x90000000u, 255);
    fill(all, bx - 3, by - 3, 566, bh + 6, 0xffb8c8e8u, 255);
    fill(all, bx, by, 560, bh, 0xff14204cu, 255);
    text(all, bx + 24, by + 12, 512, 44, x->title, 28, 1, 1, 0xffffffffu, 255, true);
    text(all, bx + 24, by + 64, 512, mh, x->message, 22, 1, 0, 0xffffffffu, 255, true);
    if (x->field) {
        fill(all, bx + 24, by + 66 + mh, 512, FIELD - 6, 0xffb8c8e8u, 255);
        fill(all, bx + 26, by + 68 + mh, 508, FIELD - 10, 0xff0a1230u, 255);
        text(all, bx + 36, by + 68 + mh, 488, FIELD - 10, x->field->text, 26, 1, 1, 0xffffffffu, 255, true);
    }
    for (int i = 0; i < n; i++) {
        fill(all, ch[i].x, ch[i].y, ch[i].w, ch[i].h, 0xff2c56a8u, 255);
        text(all, ch[i].x, ch[i].y, ch[i].w, ch[i].h, ch[i].t, 24, 1, 1, 0xffffffffu, 255, true);
    }
}
void ui_changed(void) { __atomic_store_n(&g_new_skin, true, __ATOMIC_RELEASE); }
void ui_paint_on(uint32_t *px, int w, int h) { g_to.own = !px; g_to.px = px ? px : g_px; g_to.w = px ? w : W; g_to.h = px ? h : H; }
static Clip whole(void) { return (Clip){ 0, 0, g_to.w, g_to.h }; }
uint32_t *ui_canvas(int *w, int *h) { *w = g_to.w; *h = g_to.h; if (g_to.own) g_visible = true; return g_to.px; }
void ui_box(float x, float y, float w, float h, uint32_t argb) { fill(whole(), x, y, w, h, argb, 255); }
void ui_text(float x, float y, float w, float h, const char *s, float size, int align, uint32_t argb) { text(whole(), x, y, w, h, s, size, align, 0, argb, 255, true); }
float ui_text_width(const char *s, float size) {
    float w = 0;
    if (!s || !font_ready()) return 0;
    letter_size(size);
    while (*s) w += glyph_width(next_char(&s));
    return w;
}

// ---- the signs of the Vita's buttons ---------------------------------------------------------------------------
static void dot(int x, int y, uint32_t argb, float cover) {
    if (cover > 0 && x >= 0 && y >= 0 && x < g_to.w && y < g_to.h) over(&g_to.px[y * g_to.w + x], scale_px(premul(argb), (uint32_t)(fminf(cover, 1) * 255 + 0.5f)));
}
static void sign(int which, float x, float y, float size, uint32_t argb) {                                                    // sharp at 28 pixels, smooth at other sizes
    x = roundf(x); y = roundf(y);
    for (int py = 0; py < (int)ceilf(size); py++) for (int px = 0; px < (int)ceilf(size); px++) {
        int n = 0;
        for (int k = 0; k < 16; k++) {
            const int sx = (int)(((float)px + ((float)(k & 3) + 0.5f) / 4) * SIGN_SIZE / size), sy = (int)(((float)py + ((float)(k >> 2) + 0.5f) / 4) * SIGN_SIZE / size);
            if (sx < SIGN_SIZE && sy < SIGN_SIZE) n += g_signs[which][sy] >> sx & 1;
        }
        dot((int)x + px, (int)y + py, argb, (float)n / 16);
    }
}
static int sign_of_button(int button) { return button >= 0 && button < 4 ? button : button == PAD_L ? 4 : button == PAD_R ? 5 : button == UI_LSTICK ? 6 : button == UI_RSTICK ? 7 : -1; }
static const char *button_word(int button) { return button == PAD_START ? "START" : button == PAD_SELECT ? "SELECT" : NULL; }
float ui_button_width(int button, float size) {
    const char *word = button_word(button);
    return word ? fmaxf(size, ui_text_width(word, size * 0.62f) + size * 0.5f) : size;
}
void ui_ring(float x, float y, float r, float width, float part, uint32_t argb) {
    for (int py = (int)(y - r - 2); py <= (int)(y + r + 2); py++) for (int px = (int)(x - r - 2); px <= (int)(x + r + 2); px++) {
        float dx = (float)px + 0.5f - x, dy = (float)py + 0.5f - y, d = hypotf(dx, dy), at = atan2f(dx, -dy) / 6.2831853f;
        if (at < 0) at += 1;
        if (at <= part) dot(px, py, argb, width / 2 + 0.5f - fabsf(d - r + width / 2));
    }
}
void ui_button(int button, float x, float y, float size) {
    if (sign_of_button(button) >= 0) { sign(sign_of_button(button), x, y, size, 0xffffffffu); return; }
    const char *word = button_word(button);
    float w = ui_button_width(button, size), half = size / 2, cx = x + w / 2, cy = y + half;
    for (int py = (int)y - 1; py <= (int)(y + size) + 1; py++) for (int px = (int)x - 1; px <= (int)(x + w) + 1; px++) {
        float dx = (float)px + 0.5f - cx, dy = (float)py + 0.5f - cy;
        if (word) {
            float ex = fmaxf(fabsf(dx) - (w / 2 - size * 0.25f), 0), ey = fmaxf(fabsf(dy) - (half * 0.86f - size * 0.25f), 0), d = hypotf(ex, ey) - size * 0.25f;
            dot(px, py, 0xffffffffu, 0.5f - d);
        } else if (button == UI_DPAD) {
            float a = fabsf(dx) / half, b = fabsf(dy) / half, d = fminf(fmaxf(a - 0.36f, b - 0.95f), fmaxf(a - 0.95f, b - 0.36f)) * half;
            dot(px, py, 0xffffffffu, 0.5f - d);
        }
    }
    if (word) ui_text(x, y, w, size, word, size * 0.62f, 1, 0xff141c30u);
}

static int find_buttons(View *v, float px, float py, UiPlace *to, int n, int most);
static void press_alert(int object, int index) {                           // without g_m
    if (g_stay[0] && g_stay[0] == object) index = g_stay[1];
    jni_call_static("com/apportable/ui/AlertView", "nativeOnClick", "(II)V", NULL, object, index);
    jni_call_static("com/apportable/ui/AlertView", "nativeOnDismiss", "(I)V", NULL, object);
}

// ---- typing ----------------------------------------------------------------------------------------------------------
// Where the game wants a name or the text of a sign, the console's keyboard comes up instead of Android's: by itself when the
// pop-up appears, and again when its text is pressed. What was typed goes through the game's own rules for that text (how long,
// capitals only), letter by letter as on Android.
static struct { View *field, *seen; int alert; bool on, wanted, typed; char again[512]; int tries; } g_type;             // again: a text for a sign that was too long, to be made shorter
static View *text_in(View *v) {                  // the text of a sign that is on the screen
    if (v->hidden || v->alpha < 0.05f) return NULL;
    if (v->many && !v->fixed && v->w > 8) return v;
    for (int i = v->n - 1; i >= 0; i--) { View *f = text_in(v->child[i]); if (f) return f; }
    return NULL;
}
static bool allowed(const View *f, int at, int gone, const char *letters) {
    jvalue r = { .i = 1 };
    jni_call_static("com/apportable/ui/TextField", "shouldChangeCharactersInRange", "(IIILjava/lang/String;)Z", &r, f->object, at, gone, jni_new_string(letters));
    return (r.i & 0xff) != 0;
}
static int letters_in(const char *s) { int n = 0; for (; *s; n++) next_char(&s); return n; }
static void now_text(View *f, const char *s) { char *t = strdup(s); pthread_mutex_lock(&g_m); free(f->text); f->text = t; g_dirty = true; pthread_mutex_unlock(&g_m); }
static int room_for(const View *f) {             // how many letters this name may have
    char many[65];
    int n = 1, were = letters_in(f->text ? f->text : "");
    memset(many, 'A', sizeof many);
    for (; n < 64; n++) { many[n + 1] = 0; if (!allowed(f, 0, were, many)) break; many[n + 1] = 'A'; }
    return n;
}
static void name_is(View *f, const char *s) {     // the game keeps a copy: it is told of every step
    static const char tf[] = "com/apportable/ui/TextField";
    jni_call_static(tf, "textWillChange", "(I)V", NULL, f->object);
    now_text(f, s);
    jni_call_static(tf, "textDidChange", "(I)V", NULL, f->object);
}
static void put_text(View *f, const char *s) {
    if (f->many) {
        now_text(f, s);
        jni_call_static("com/apportable/ui/TextView", "textDidChange", "(ILjava/lang/String;)V", NULL, f->object, jni_new_string(s));
        return;
    }
    if (allowed(f, 0, letters_in(f->text ? f->text : ""), "")) name_is(f, "");
    while (*s) {
        const char *from = s;
        char one[8] = "", all[300];
        next_char(&s);
        if (s - from >= (int)sizeof one) continue;
        memcpy(one, from, (size_t)(s - from));
        snprintf(all, sizeof all, "%s%s", f->text ? f->text : "", one);
        if (allowed(f, letters_in(f->text ? f->text : ""), 0, one)) name_is(f, all);                                  // if not, the game may have put another letter there itself
    }
}
void ui_typing(void) {
    pthread_mutex_lock(&g_m);
    View *f = g_alert ? g_alert->field : g_window ? text_in(g_window) : NULL;
    int alert = g_alert && f ? g_alert->object : 0, done = -1;
    if (!f) g_type.seen = NULL;
    bool open = f && !g_type.on && (g_type.wanted || f != g_type.seen);
    if (open) { g_type.seen = f; f->refs++; }
    else if (g_type.on && f == g_type.field && alert) {                    // which button says that the name is right
        float bx, by, bh, mh;
        Choice ch[6];
        for (int n = alert_layout(g_alert, &bx, &by, &bh, &mh, ch), i = 0; i < n && done < 0; i++) if (!g_alert->cancel_title || ch[i].t != g_alert->cancel_title) done = ch[i].index;
    }
    g_type.wanted = false;
    pthread_mutex_unlock(&g_m);
    jni_push_frame();
    if (open) {
        char title[64];
        const char *text = f->many && g_type.again[0] ? g_type.again : f->text;
        const int were = letters_in(text ? text : "");
        if (!g_type.again[0]) g_type.tries = 0;
        snprintf(title, sizeof title, "%s", alert && g_alert->title ? g_alert->title : g_type.again[0] ? "TOO LONG: 3 lines of 12 letters" : "Sign: 3 lines of 12 letters. Close when done");
        const bool there = plat_keyboard_open(title, text, f->many ? were > SIGN_MOST ? were : SIGN_MOST : room_for(f), f->many);
        g_type.again[0] = 0;
        if (there) { g_type.field = f; g_type.alert = alert; g_type.on = true; }
        else { pthread_mutex_lock(&g_m); view_unref(f); pthread_mutex_unlock(&g_m); }
    } else if (g_type.on) {
        char s[1024] = "";
        int r = plat_keyboard_done(s, sizeof s);
        if (r) {
            g_type.on = false;
            char fits[sizeof s];
            if (r > 0 && f == g_type.field && f->many) {
                if (sign_text(s, fits, sizeof fits) || ++g_type.tries > 2) snprintf(s, sizeof s, "%s", fits);                        // the third time as much of it as there is room for
                else { snprintf(g_type.again, sizeof g_type.again, "%.500s", s); g_type.wanted = true; r = 0; }                       // the keyboard comes back with it
            }
            if (r > 0 && f == g_type.field) {
                put_text(f, s);
                g_type.typed = true;
                pthread_mutex_lock(&g_m);
                bool press = alert && done >= 0 && g_alert && g_alert->object == alert && f->text && f->text[0] && alert_out(g_alert);
                pthread_mutex_unlock(&g_m);
                if (press) press_alert(alert, done);
            }
            pthread_mutex_lock(&g_m);
            view_unref(g_type.field);
            g_type.field = NULL;
            pthread_mutex_unlock(&g_m);
        }
    }
    jni_pop_frame();
}
bool ui_typed(void) { bool t = g_type.typed; g_type.typed = false; return t; }

bool ui_in_front(void) { return controls_screen_open() || __atomic_load_n(&g_alert, __ATOMIC_ACQUIRE); }
bool ui_touch(int kind, float x, float y) {
    if (controls_screen_open()) { controls_screen_touch(kind, x, y); return true; }
    pthread_mutex_lock(&g_m);
    Alert *al = g_alert;
    int hit = -1, object = 0;
    if (kind == TOUCH_UP && !al && g_window) {
        UiPlace b[16];
        for (int i = 0, n = find_buttons(g_window, 0, 0, b, 0, 16); i < n; i++) if (b[i].field && x >= b[i].x && x < b[i].x + b[i].w && y >= b[i].y && y < b[i].y + b[i].h) g_type.wanted = true;
    }
    if (al && kind == TOUCH_UP) {
        float bx, by, bh, mh;
        Choice ch[6];
        int n = alert_layout(al, &bx, &by, &bh, &mh, ch);
        if (al->field && x >= bx + 24 && x < bx + 536 && y >= by + 66 + mh && y < by + 60 + mh + FIELD) g_type.wanted = true;
        for (int i = 0; i < n; i++) if (x >= ch[i].x && x < ch[i].x + ch[i].w && y >= ch[i].y && y < ch[i].y + ch[i].h) hit = ch[i].index;
        object = al->object;
        if (hit >= 0) alert_out(al);
    }
    pthread_mutex_unlock(&g_m);
    if (hit >= 0 && object) press_alert(object, hit);                       // 0: a notice of ours
    return al != NULL;
}

static const char *label_in(const View *v) {     // the words on a button
    if (v->text && v->text[0]) return v->text;
    for (int i = 0; i < v->n; i++) { const char *t = label_in(v->child[i]); if (t) return t; }
    return NULL;
}
static int find_buttons(View *v, float px, float py, UiPlace *to, int n, int most) {
    if (v->hidden || v->alpha < 0.05f) return n;
    float l = px + v->l, t = py + v->t;
    if (v->kind == V_BUTTON && !v->disabled && v->w > 8 && v->h > 8 && n < most) {
        const char *words = label_in(v);
        to[n] = (UiPlace){ .id = v, .x = l, .y = t, .w = v->w, .h = v->h };
        if (words) strncpy(to[n].text, words, sizeof to[n].text - 1);
        n++;
    }
    if (v->many && !v->fixed && v->w > 8 && n < most) to[n++] = (UiPlace){ .id = v, .x = l, .y = t, .w = v->w, .h = v->h, .field = true };
    for (int i = 0; i < v->n; i++) n = find_buttons(v->child[i], l - v->ox, t - v->oy, to, n, most);
    return n;
}
int ui_buttons(UiPlace *to, int most) {
    int n = 0;
    pthread_mutex_lock(&g_m);
    if (g_alert) {
        float bx, by, bh, mh;
        Choice ch[6];
        for (int c = alert_layout(g_alert, &bx, &by, &bh, &mh, ch); n < c && n < most; n++) {
            to[n] = (UiPlace){ .id = g_alert->b + n, .x = ch[n].x, .y = ch[n].y, .w = ch[n].w, .h = ch[n].h };
            strncpy(to[n].text, ch[n].t, sizeof to[n].text - 1);
        }
        if (g_alert->field && n < most) to[n++] = (UiPlace){ .id = g_alert->field, .x = bx + 24, .y = by + 66 + mh, .w = 512, .h = FIELD - 6, .field = true };
    } else if (g_window) n = find_buttons(g_window, 0, 0, to, 0, most);
    pthread_mutex_unlock(&g_m);
    return n;
}

// A pop-up can go away under a finger: pressing its button twice does that. Letting go would then press the button for somebody
// who no longer exists, and the game crashes (on Android as well). So the button under each finger is remembered.
static View *g_under[8];
void ui_finger_down(int id, float x, float y) {
    UiPlace b[16];
    if (id < 0 || id >= 8) return;
    pthread_mutex_lock(&g_m);
    view_unref(g_under[id]);
    g_under[id] = NULL;
    for (int n = g_window && !g_alert ? find_buttons(g_window, 0, 0, b, 0, 16) : 0, i = 0; i < n; i++)
        if (!b[i].field && x >= b[i].x && x < b[i].x + b[i].w && y >= b[i].y && y < b[i].y + b[i].h) g_under[id] = b[i].id;
    if (g_under[id]) g_under[id]->refs++;
    pthread_mutex_unlock(&g_m);
}
bool ui_finger_lost(int id) {
    if (id < 0 || id >= 8) return false;
    pthread_mutex_lock(&g_m);
    View *top = g_under[id];
    while (top && top->parent) top = top->parent;
    bool lost = top && top != g_window;
    view_unref(g_under[id]);
    g_under[id] = NULL;
    pthread_mutex_unlock(&g_m);
    return lost;
}

// Study aid: the visible part of the tree in the debug log.
static void show_tree(const View *v, int depth) {
    static const char *const k[] = { "view", "window", "label", "button", "image", "scroll", "field" };
    LOGD("ui", "%*s%s [%g %g %gx%g]%s alpha %.2f bg %08x %s%s%s", depth * 2, "", k[v->kind], v->l, v->t, v->w, v->h, v->hidden ? " hidden" : "", v->alpha, v->bg, v->pic[0] ? "picture " : "", v->text ? "text: " : "", v->text ? v->text : "");
    if (!v->hidden) for (int i = 0; i < v->n; i++) show_tree(v->child[i], depth + 1);
}

void ui_draw(void) {
    overlay_uncover();
    pthread_mutex_lock(&g_m);
    bool changed = g_dirty;
    if (changed) {
        g_dirty = false;
        if (!g_px) g_px = malloc(W * H * 4);
        g_visible = false;
        if (g_px) {
            memset(g_px, 0, W * H * 4);
            ui_paint_on(NULL, 0, 0);
            if (g_window && log_debug()) show_tree(g_window, 0);
            if (g_window) paint(g_window, 0, 0, (Clip){ 0, 0, W, H }, 1);
            if (g_alert && !skin_open()) paint_alert(g_alert);             // without the game's pictures: plain
        }
        if (!g_visible) { free(g_px); g_px = NULL; overlay_free(OVERLAY_POPUPS); }
    }
    if (g_visible) overlay_picture(OVERLAY_POPUPS, g_px, W, H, 0, 0, 1, changed);
    const bool ours = controls_screen_open();
    if (__atomic_exchange_n(&g_new_skin, false, __ATOMIC_ACQ_REL) || changed || (ours && menu_moving())) {
        for (int i = 0; i < 2; i++) {
            skin_begin();
            if (g_alert && skin_open()) paint_alert(g_alert);
            if (ours) controls_screen_paint();
            if (skin_end()) break;
        }
        g_skin = skin_count() > 0;
    }
    if (g_skin) { skin_show(); if (ours) menu_glow(); }
    pthread_mutex_unlock(&g_m);
}
// Behind a large menu nobody sees the world. Before the world is drawn, the place of the menu gets a depth in front of everything, and the graphics
// chip leaves out what lies behind it. (The world behind the wide menus cost a third of a picture's time: 53 pictures a second instead of 60.)
void ui_before_world(void) { float r[4]; if (g_skin && skin_cover(r)) overlay_cover(r[0], r[1], r[2], r[3]); }
bool ui_visible(void) { return g_visible || g_skin; }

#define UI "com/apportable/ui/"
#define BMP "android/graphics/Bitmap"
const JavaMethodDef g_java_ui[] = {
    {UI "AlertView", "create", NULL, a_create}, {UI "AlertView", "setTitle", NULL, a_title}, {UI "AlertView", "setMessage", NULL, a_message},
    {UI "AlertView", "setCancelButtonIndex", NULL, a_cancel_index}, {UI "AlertView", "setCancelButtonTitle", NULL, a_cancel_title},
    {UI "AlertView", "addButtonWithTitle", NULL, a_button}, {UI "AlertView", "show", NULL, a_show}, {UI "AlertView", "dismiss", NULL, a_dismiss}, {UI "AlertView", "setStyle", NULL, nothing},
    {UI "View", "create", NULL, v_create}, {UI "Window", "create", NULL, v_create}, {UI "Label", "create", NULL, v_create}, {UI "Button", "create", NULL, v_create}, {UI "Control", "create", NULL, v_create},
    {UI "ImageView", "create", NULL, v_create}, {UI "ScrollView", "create", NULL, v_create}, {UI "TextField", "create", NULL, v_create}, {UI "TextView", "create", NULL, v_create},
    {UI "Slider", "create", NULL, v_create}, {UI "Switch", "create", NULL, v_create}, {UI "ActivityIndicatorView", "create", NULL, v_create}, {UI "WebView", "create", NULL, v_create},
    {UI "View", "addSubview", NULL, v_add}, {UI "View", "insertSubview", NULL, v_insert}, {UI "View", "removeSubview", NULL, v_remove}, {UI "View", "moveSubview", NULL, v_move},
    {UI "View", "setFrame", "(Landroid/graphics/RectF;)V", v_frame}, {UI "ScrollView", "setFrame", "(Landroid/graphics/RectF;)V", v_frame}, {UI "View", "setHidden", NULL, v_hidden}, {UI "View", "_setAlpha", NULL, v_alpha},
    {UI "View", "_setBackgroundColor", NULL, v_bg}, {UI "TextField", "_setBackgroundColor", NULL, v_bg}, {UI "TextView", "_setBackgroundColor", NULL, v_bg},
    {UI "View", "setClipsToBounds", NULL, v_clip}, {UI "ScrollView", "setContentOffset", NULL, v_scroll},
    {UI "Label", "setText", NULL, l_text}, {UI "Label", "setFont", NULL, l_font}, {UI "Label", "setTextAlignment", NULL, l_align}, {UI "Label", "setNumberOfLines", NULL, l_lines}, {UI "Label", "setTextColor", NULL, l_color},
    {UI "TextField", "setText", NULL, l_text}, {UI "TextField", "getText", NULL, l_get_text}, {UI "TextField", "setFont", NULL, l_font}, {UI "TextField", "setTextAlignment", NULL, l_align}, {UI "TextField", "setTextColor", NULL, l_color},
    {UI "TextView", "setText", NULL, l_text}, {UI "TextView", "getText", NULL, l_get_text}, {UI "TextView", "setEditable", NULL, t_editable}, {UI "TextView", "setFont", NULL, l_font}, {UI "TextView", "setTextColor", NULL, l_color},
    {UI "Button", "setHighlighted", NULL, b_highlight}, {UI "Button", "setEnabled", NULL, b_enabled}, {UI "Button", "setBackgroundDrawable", "(Landroid/graphics/Bitmap;I)V", b_picture},
    {UI "ImageView", "setImage", "(Landroid/graphics/Bitmap;II)V", i_image}, {UI "ImageView", "removeImage", NULL, i_remove},
    {BMP, "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;", bm_create}, {BMP, "copyPixelsFromBuffer", NULL, bm_copy}, {BMP, "getWidth", NULL, bm_w}, {BMP, "getHeight", NULL, bm_h},
    {NULL, NULL, NULL, NULL}
};
