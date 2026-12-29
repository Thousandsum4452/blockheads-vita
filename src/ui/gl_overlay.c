// Everything of ours that lies over the game's picture. The game keeps its OpenGL state in its head and does not expect anybody else to
// draw, so the few settings used here are followed as the game makes them (g_gl_state_syms) and put back afterwards.
#include "ui.h"
#include "skin.h"
#include "../core/log.h"
#include "../gfx/pairs.h"
#include "../gfx/still.h"
#include "../loader/symbols.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

void glActiveTexture(unsigned); void glAttachShader(unsigned, unsigned); void glBindAttribLocation(unsigned, unsigned, const char *);
void glBindBuffer(unsigned, unsigned); void glBindTexture(unsigned, unsigned); void glBlendFunc(unsigned, unsigned);
void glBlendFuncSeparate(int, int, int, int); void glColorMask(int, int, int, int); void glCompileShader(unsigned);
unsigned glCreateProgram(void); unsigned glCreateShader(unsigned); void glDeleteTextures(int, const unsigned *); void glDeleteBuffers(int, const unsigned *); void glDeleteProgram(unsigned);
void glDisable(unsigned); void glDisableVertexAttribArray(unsigned); void glDrawArrays(unsigned, int, int);
void glEnable(unsigned); void glEnableVertexAttribArray(unsigned); void glGenTextures(int, unsigned *); int glGetUniformLocation(unsigned, const char *);
void glLinkProgram(unsigned); void glScissor(int, int, int, int); void glClear(unsigned); void glBindFramebuffer(int, int); void glShaderSource(unsigned, int, const char *const *, const int *); void glTexParameteri(unsigned, unsigned, int);
void glTexImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *); void glTexSubImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
void glUniform1i(int, int); void glUseProgram(unsigned); void glVertexAttribPointer(unsigned, int, unsigned, unsigned char, int, const void *); void glViewport(int, int, int, int);

static unsigned g_prog;
static void make_program(void *unused) {         // on the thread that draws: the real calls, before the names change below
    (void)unused;
    static const char *const vs = "attribute vec2 pos;\nattribute vec2 uv;\nattribute vec4 tint;\nvarying vec2 at;\nvarying vec4 color;\nvoid main() { at = uv; color = tint; gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *const fs = "precision mediump float;\nvarying vec2 at;\nvarying vec4 color;\nuniform sampler2D pic;\nvoid main() { gl_FragColor = texture2D(pic, at) * color; }\n";
    unsigned v = glCreateShader(0x8B31), f = glCreateShader(0x8B30);
    glShaderSource(v, 1, &vs, NULL);
    glCompileShader(v);
    glShaderSource(f, 1, &fs, NULL);
    glCompileShader(f);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, v);
    glAttachShader(g_prog, f);
    glBindAttribLocation(g_prog, 0, "pos");
    glBindAttribLocation(g_prog, 1, "uv");
    glBindAttribLocation(g_prog, 2, "tint");
    glLinkProgram(g_prog);
    glUseProgram(g_prog);
    glUniform1i(glGetUniformLocation(g_prog, "pic"), 0);
}

void glDepthRangef(float, float); void glDepthFunc(int); void glDepthMask(int);
extern int g_depth_func, g_depth_mask;
static void in_front(unsigned what) {            // on the thread that draws. 1: written, whatever is there, at the nearest depth there is; 2: seen where that is not; 0, 3: as the game has it
    if (what == 1) { glDepthRangef(0, 0); glDepthFunc(0x0207 /* always */); glDepthMask(1); }
    else if (what == 2) { glEnable(0x0B71); glDepthRangef(0, 0); glDepthFunc(0x0205 /* not equal */); glDepthMask(0); }
    else { if (what == 3) glDisable(0x0B71); glDepthRangef(0, 1); glDepthFunc(g_depth_func); glDepthMask(g_depth_mask); }
}

#define GQ_NAMES
#include "../gfx/queue.h"                        // from here on these names write the calls down
#define SCREEN_W 960
#define SCREEN_H 544
enum { TEXTURE_2D = 0x0DE1, TEXTURE0 = 0x84C0, ARRAY_BUFFER = 0x8892, ELEMENT_BUFFER = 0x8893, BLEND = 0x0BE2, DEPTH_TEST = 0x0B71, CULL_FACE = 0x0B44, SCISSOR_TEST = 0x0C11, STENCIL_TEST = 0x0B90 };

static struct {
    unsigned program, array, element, unit, tex[8];
    int blend[4], mask[4], view[4];
    bool on[5];                                  // in the order of g_caps
    bool attr_on[3];
    int cut[4], buffer;                          // the game's own scissor; what is drawn into (0: the screen)
    bool cutting;                                // our scissor is on
} g_s = { .blend = { 1, 0, 1, 0 }, .mask = { 1, 1, 1, 1 }, .view = { 0, 0, 960, 544 }, .cut = { 0, 0, 960, 544 } };
static const unsigned g_caps[5] = { BLEND, DEPTH_TEST, CULL_FACE, SCISSOR_TEST, STENCIL_TEST };

#define PROGRAMS 4096
static uint16_t g_arrays_of[PROGRAMS];                // for each program the arrays its shader reads, as the game named them; 0: it did not say
static void s_name_array(unsigned p, unsigned i, const char *name) { if (p < PROGRAMS && i < 16) g_arrays_of[p] |= (uint16_t)(1u << i); glBindAttribLocation(p, i, name); }
// The number is given to another program later, which may read fewer: arrays left over from before may not be memory any more.
static void s_del_program(unsigned p) { if (p < PROGRAMS) g_arrays_of[p] = 0; pair_gone(p); glDeleteProgram(p); }
static void s_program(unsigned p) { g_s.program = p; still_reads(p < PROGRAMS && g_arrays_of[p] ? g_arrays_of[p] : 0xffff); gq_post((void *)pair_use, 1, (const GqWord[]){ p }); }
static void s_buffer(unsigned t, unsigned b) { if (t == ARRAY_BUFFER) g_s.array = b; else if (t == ELEMENT_BUFFER) g_s.element = b; glBindBuffer(t, b); still_bound(g_s.array, g_s.element); }
static void s_del_buffers(int n, const unsigned *b) {
    for (int i = 0; i < n; i++) { still_buffer_gone(b[i]); if (g_s.array == b[i]) g_s.array = 0; if (g_s.element == b[i]) g_s.element = 0; }
    glDeleteBuffers(n, b);
}
static void s_active(unsigned t) { g_s.unit = t - TEXTURE0; glActiveTexture(t); }
static void s_texture(unsigned t, unsigned x) { if (t == TEXTURE_2D && g_s.unit < 8) g_s.tex[g_s.unit] = x; glBindTexture(t, x); }
static void s_del_textures(int n, const unsigned *x) { for (int i = 0; i < n; i++) for (int k = 0; k < 8; k++) if (g_s.tex[k] == x[i]) g_s.tex[k] = 0; glDeleteTextures(n, x); }
// A list in a window (what a workbench can make) is drawn through a small glViewport, and OpenGL draws nothing outside of that. The Vita's
// graphics chip does: the pictures at both ends of the list lay over the edges of the window. So a scissor of the same size goes with it.
enum { SCISSOR = 3 };                            // in g_caps
static void cut_to_view(void) {
    int x0 = g_s.view[0] > 0 ? g_s.view[0] : 0, y0 = g_s.view[1] > 0 ? g_s.view[1] : 0, x1 = g_s.view[0] + g_s.view[2], y1 = g_s.view[1] + g_s.view[3];
    if (x1 > SCREEN_W) x1 = SCREEN_W;
    if (y1 > SCREEN_H) y1 = SCREEN_H;
    const bool need = !g_s.on[SCISSOR] && !g_s.buffer && x1 > x0 && y1 > y0 && (x0 > 0 || y0 > 0 || x1 < SCREEN_W || y1 < SCREEN_H);       // one of the game's own is left as it is
    static int said;
    if (need && !g_s.cutting && said < 4) { said++; LOGD("gl", "a list is cut to %d,%d %dx%d", x0, y0, x1 - x0, y1 - y0); }
    if (need) { glScissor(x0, y0, x1 - x0, y1 - y0); if (!g_s.cutting) glEnable(SCISSOR_TEST); }
    else if (g_s.cutting) { if (!g_s.on[SCISSOR]) glDisable(SCISSOR_TEST); glScissor(g_s.cut[0], g_s.cut[1], g_s.cut[2], g_s.cut[3]); }
    g_s.cutting = need;
}
static void s_scissor(int x, int y, int w, int h) { g_s.cut[0] = x; g_s.cut[1] = y; g_s.cut[2] = w; g_s.cut[3] = h; if (!g_s.cutting) glScissor(x, y, w, h); }
static void s_into(int t, int b) { glBindFramebuffer(t, b); g_s.buffer = b; cut_to_view(); }
static bool g_covered;
static void cover_again(void);
static void s_clear(unsigned what) {
    if (g_s.cutting) glDisable(SCISSOR_TEST);
    glClear(what);                               // the size of the view does not count for this one
    if (g_s.cutting) glEnable(SCISSOR_TEST);
    if (what & 0x100) cover_again();             // the depths
}
static void cap(unsigned c, bool on) { for (int i = 0; i < 5; i++) if (g_caps[i] == c) g_s.on[i] = on; }
static void s_enable(unsigned c) { cap(c, true); if (c == SCISSOR_TEST) cut_to_view(); glEnable(c); }
static void s_disable(unsigned c) { cap(c, false); glDisable(c); if (c == SCISSOR_TEST) { g_s.cutting = false; cut_to_view(); } }
static void s_blend(unsigned a, unsigned b) { g_s.blend[0] = g_s.blend[2] = (int)a; g_s.blend[1] = g_s.blend[3] = (int)b; glBlendFunc(a, b); }
static void s_blend4(int a, int b, int c, int d) { g_s.blend[0] = a; g_s.blend[1] = b; g_s.blend[2] = c; g_s.blend[3] = d; glBlendFuncSeparate(a, b, c, d); }
static void s_mask(int a, int b, int c, int d) { g_s.mask[0] = a; g_s.mask[1] = b; g_s.mask[2] = c; g_s.mask[3] = d; glColorMask(a, b, c, d); }
static void s_view(int x, int y, int w, int h) { g_s.view[0] = x; g_s.view[1] = y; g_s.view[2] = w; g_s.view[3] = h; glViewport(x, y, w, h); cut_to_view(); }
static void s_attr_on(unsigned i) { if (i < 3) g_s.attr_on[i] = true; still_array(i, true); }
static void s_attr_off(unsigned i) { if (i < 3) g_s.attr_on[i] = false; still_array(i, false); }
static void s_attr(unsigned i, int n, unsigned t, unsigned char norm, int stride, const void *p) {
    still_pointer(i, n, t, norm, stride, p, g_s.array);
}
// While a large menu is open (overlay_cover): what the game draws without looking at depths, its own menu and the buttons, is left out behind it
// too. All of it is given the nearest depth and only counts where that is not there yet, so everywhere but on the cover.
static bool aside(void) { if (!g_covered || g_s.on[1] || g_s.buffer || gq_tape_runs()) return false; gq_post((void *)in_front, 1, (const GqWord[]){ 2 }); return true; }
static void aside_no_more(void) { gq_post((void *)in_front, 1, (const GqWord[]){ 3 }); }
static void s_draw_arrays(unsigned how, int from, int n) { if (gfx_left_out(g_s.program)) return; const bool a = aside(); still_draw_arrays(how, from, n); if (a) aside_no_more(); }
static void s_draw_elements(unsigned how, int n, unsigned type, const void *at) { if (gfx_left_out(g_s.program)) return; const bool a = aside(); still_draw_elements(how, n, type, at); if (a) aside_no_more(); }
void overlay_uncover(void) { g_covered = false; }
const SymEntry g_gl_state_syms[] = {
    SYM_AS("glUseProgram", s_program), SYM_AS("glDeleteProgram", s_del_program), SYM_AS("glBindAttribLocation", s_name_array), SYM_AS("glBindBuffer", s_buffer), SYM_AS("glDeleteBuffers", s_del_buffers), SYM_AS("glActiveTexture", s_active),
    SYM_AS("glBindTexture", s_texture), SYM_AS("glDeleteTextures", s_del_textures), SYM_AS("glEnable", s_enable), SYM_AS("glDisable", s_disable),
    SYM_AS("glBlendFunc", s_blend), SYM_AS("glBlendFuncSeparate", s_blend4), SYM_AS("glColorMask", s_mask), SYM_AS("glViewport", s_view),
    SYM_AS("glScissor", s_scissor), SYM_AS("glClear", s_clear), SYM_AS("glBindFramebuffer", s_into), SYM_AS("glBindFramebufferOES", s_into),
    SYM_AS("glEnableVertexAttribArray", s_attr_on), SYM_AS("glDisableVertexAttribArray", s_attr_off), SYM_AS("glVertexAttribPointer", s_attr),
    SYM_AS("glDrawArrays", s_draw_arrays), SYM_AS("glDrawElements", s_draw_elements), SYM_END
};

const int *overlay_view(void) { return g_s.view; }
_Static_assert(sizeof g_s <= sizeof(OverlayState), "OverlayState is too small");
void overlay_state(OverlayState *to) { memset(to, 0, sizeof *to); memcpy(to, &g_s, sizeof g_s); }
void overlay_state_is(const OverlayState *s) { memcpy(&g_s, s, sizeof g_s); }
void overlay_state_tell(void) {
    for (int i = 0; i < 5; i++) if (i == SCISSOR ? g_s.on[i] || g_s.cutting : g_s.on[i]) glEnable(g_caps[i]); else glDisable(g_caps[i]);
    glColorMask(g_s.mask[0], g_s.mask[1], g_s.mask[2], g_s.mask[3]);
    glBlendFuncSeparate(g_s.blend[0], g_s.blend[1], g_s.blend[2], g_s.blend[3]);
    glViewport(g_s.view[0], g_s.view[1], g_s.view[2], g_s.view[3]);
    gq_post((void *)pair_use, 1, (const GqWord[]){ g_s.program });
    for (unsigned i = 0; i < 3; i++) { glActiveTexture(TEXTURE0 + i); glBindTexture(TEXTURE_2D, g_s.tex[i]); }
    glActiveTexture(TEXTURE0 + g_s.unit);
    glBindBuffer(ARRAY_BUFFER, g_s.array);
    still_switches();
    still_forget();
}
void overlay_view_is(int x, int y, int w, int h) { g_s.view[0] = x; g_s.view[1] = y; g_s.view[2] = w; g_s.view[3] = h; }       // for the bench, which has a glViewport of its own
void overlay_game_ui(bool on) {
    for (unsigned i = 0; i < 2; i++) if (on) s_attr_on(i); else s_attr_off(i);
    if (on) { s_enable(BLEND); s_blend(1, 0x0303); } else s_disable(BLEND);
}

static bool program(void) {
    static bool tried;
    if (!tried) { tried = true; gq_call(make_program, NULL); }
    return g_prog != 0;
}

typedef struct { float x, y, u, v, r, g, b, a; } Point;                   // x, y: -1..1; colour premultiplied
static void ready(void) {
    glUseProgram(g_prog);
    glBindBuffer(ARRAY_BUFFER, 0);
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    for (int i = 1; i < 5; i++) if (g_s.on[i] || (i == SCISSOR && g_s.cutting)) glDisable(g_caps[i]);
    if (!g_s.on[0]) glEnable(BLEND);
    glBlendFunc(1, 0x0303);                      // premultiplied: ONE, ONE_MINUS_SRC_ALPHA
    glColorMask(1, 1, 1, 1);
    for (unsigned i = 0; i < 3; i++) glEnableVertexAttribArray(i);
}
static void begin(const Point *p, int n) {
    p = gq_keep(p, (size_t)n * sizeof *p);
    ready();
    glVertexAttribPointer(0, 2, 0x1406, 0, sizeof *p, &p->x);
    glVertexAttribPointer(1, 2, 0x1406, 0, sizeof *p, &p->u);
    glVertexAttribPointer(2, 4, 0x1406, 0, sizeof *p, &p->r);
}
static void end(void) {                          // back to how the game left it
    for (int i = 0; i < 3; i++) if (!g_s.attr_on[i]) glDisableVertexAttribArray((unsigned)i);
    still_forget();                              // the pointers are given again with the next draw
    glBindBuffer(ARRAY_BUFFER, g_s.array);
    glColorMask(g_s.mask[0], g_s.mask[1], g_s.mask[2], g_s.mask[3]);
    glBlendFuncSeparate(g_s.blend[0], g_s.blend[1], g_s.blend[2], g_s.blend[3]);
    if (!g_s.on[0]) glDisable(BLEND);
    for (int i = 1; i < 5; i++) if (g_s.on[i] || (i == SCISSOR && g_s.cutting)) glEnable(g_caps[i]);
    glViewport(g_s.view[0], g_s.view[1], g_s.view[2], g_s.view[3]);
    gq_post((void *)pair_use, 1, (const GqWord[]){ g_s.program });
    glBindTexture(TEXTURE_2D, g_s.tex[0]);
    glActiveTexture(TEXTURE0 + g_s.unit);
}
static unsigned new_texture(int w, int h, const uint32_t *px, bool smooth) {
    unsigned t = 0;
    int f = smooth ? 0x2601 : 0x2600;            // linear, or nearest: one to one
    glGenTextures(1, &t);
    glBindTexture(TEXTURE_2D, t);
    glTexParameteri(TEXTURE_2D, 0x2801, f); glTexParameteri(TEXTURE_2D, 0x2800, f);
    glTexParameteri(TEXTURE_2D, 0x2802, 0x812F); glTexParameteri(TEXTURE_2D, 0x2803, 0x812F);   // clamp
    glTexImage2D(TEXTURE_2D, 0, 0x1908, w, h, 0, 0x1908, 0x1401, px);
    return t;
}
unsigned overlay_new_picture(const void *px, int w, int h) {
    unsigned t;
    glActiveTexture(TEXTURE0);
    t = new_texture(w, h, px, true);
    glBindTexture(TEXTURE_2D, g_s.tex[0]);
    glActiveTexture(TEXTURE0 + g_s.unit);
    return t;
}
static Point *quad(Point *p, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const float c[4]) {     // screen pixels, y down
    const float cx[6] = { x0, x1, x0, x1, x1, x0 }, cy[6] = { y0, y0, y1, y0, y1, y1 }, cu[6] = { u0, u1, u0, u1, u1, u0 }, cv[6] = { v0, v0, v1, v0, v1, v1 };
    for (int i = 0; i < 6; i++) *p++ = (Point){ cx[i] / SCREEN_W * 2 - 1, 1 - cy[i] / SCREEN_H * 2, cu[i], cv[i], c[0], c[1], c[2], c[3] };
    return p;
}
static void color_of(uint32_t argb, float k, float c[4]) {
    float a = (float)(argb >> 24) / 255 * k;
    c[0] = (float)(argb >> 16 & 255) / 255 * a; c[1] = (float)(argb >> 8 & 255) / 255 * a; c[2] = (float)(argb & 255) / 255 * a; c[3] = a;
}

// ---- pictures: the pop-ups, and the small ones with text -----------------------------------------------------------------
static unsigned g_tex[OVERLAY_PICTURES];
static int g_tw[OVERLAY_PICTURES], g_th[OVERLAY_PICTURES];
void overlay_picture(int slot, const uint32_t *px, int w, int h, float x, float y, float alpha, bool changed) {
    if (!px || !program()) return;
    glActiveTexture(TEXTURE0);
    if (g_tex[slot] && (g_tw[slot] != w || g_th[slot] != h)) overlay_free(slot);
    if (!g_tex[slot]) { g_tex[slot] = new_texture(w, h, px, false); g_tw[slot] = w; g_th[slot] = h; }
    else {
        glBindTexture(TEXTURE_2D, g_tex[slot]);
        if (changed) glTexSubImage2D(TEXTURE_2D, 0, 0, 0, w, h, 0x1908, 0x1401, px);
    }
    static Point p[OVERLAY_PICTURES][6];
    const float c[4] = { alpha, alpha, alpha, alpha };
    quad(p[slot], x, y, x + (float)w, y + (float)h, 0, 0, 1, 1, c);
    begin(p[slot], 6);
    glDrawArrays(4, 0, 6);
    end();
}
void overlay_free(int slot) {
    if (g_tex[slot]) { glDeleteTextures(1, &g_tex[slot]); g_tex[slot] = 0; }
}

// ---- the menus --------------------------------------------------------------------------------------------------------------
static unsigned g_sheet;
void overlay_sheet(const uint32_t *px) {
    glActiveTexture(TEXTURE0);
    if (g_sheet) glDeleteTextures(1, &g_sheet);
    g_sheet = new_texture(SKIN_SHEET_W, SKIN_SHEET_H, px, true);
    glBindTexture(TEXTURE_2D, g_s.tex[0]);
    glActiveTexture(TEXTURE0 + g_s.unit);
}
void overlay_sheet_part(int x, int y, int w, int h, const uint32_t *px) {
    if (!g_sheet) return;
    glActiveTexture(TEXTURE0);
    glBindTexture(TEXTURE_2D, g_sheet);
    glTexSubImage2D(TEXTURE_2D, 0, x, y, w, h, 0x1908, 0x1401, px);
    glBindTexture(TEXTURE_2D, g_s.tex[0]);
    glActiveTexture(TEXTURE0 + g_s.unit);
}
typedef struct { float x, y, u, v; uint32_t c; } Small;                    // the colour in four bytes: a page of the help is 1500 letters
void overlay_skin(const SkinQuad *q, int n) {
    enum { MOST = 512 };                         // in one go: the queue copies them
    static Small p[MOST * 6];
    if (!g_sheet || !program()) return;
    for (int from = 0; from < n; from += MOST) {
        const int many = n - from < MOST ? n - from : MOST;
        for (int i = 0; i < many; i++) {
            const SkinQuad *s = &q[from + i];
            const float x0 = s->x0 / SCREEN_W * 2 - 1, x1 = s->x1 / SCREEN_W * 2 - 1, y0 = 1 - s->y0 / SCREEN_H * 2, y1 = 1 - s->y1 / SCREEN_H * 2;
            const Small a = { x0, y0, s->u0, s->v0, s->top }, b = { x1, y0, s->u1, s->v0, s->top }, c = { x0, y1, s->u0, s->v1, s->bottom }, d = { x1, y1, s->u1, s->v1, s->bottom };
            Small *t = &p[i * 6];
            t[0] = a; t[1] = b; t[2] = c; t[3] = b; t[4] = d; t[5] = c;
        }
        const Small *at = gq_keep(p, (size_t)many * 6 * sizeof *p);
        glActiveTexture(TEXTURE0);
        glBindTexture(TEXTURE_2D, g_sheet);
        ready();
        glVertexAttribPointer(0, 2, 0x1406, 0, sizeof *at, &at->x);
        glVertexAttribPointer(1, 2, 0x1406, 0, sizeof *at, &at->u);
        glVertexAttribPointer(2, 4, 0x1401, 1, sizeof *at, &at->c);
        glDrawArrays(4, 0, many * 6);
        end();
    }
}

static float g_cover[4];
void overlay_cover(float x, float y, float w, float h) {
    static unsigned white;
    static const uint32_t one = 0xffffffffu;
    static Point p[6];
    static const float c[4] = { 0.03f, 0.08f, 0.23f, 1 };                  // of a menu, should one ever go away in the middle of a picture
    if (!program() || g_s.buffer) return;
    g_cover[0] = x; g_cover[1] = y; g_cover[2] = w; g_cover[3] = h;
    glActiveTexture(TEXTURE0);
    if (!white) white = new_texture(1, 1, &one, false); else glBindTexture(TEXTURE_2D, white);
    quad(p, x, y, x + w, y + h, 0.5f, 0.5f, 0.5f, 0.5f, c);
    begin(p, 6);
    glDisable(BLEND);
    glEnable(DEPTH_TEST);
    gq_post((void *)in_front, 1, (const GqWord[]){ 1 });
    glDrawArrays(4, 0, 6);
    gq_post((void *)in_front, 1, (const GqWord[]){ 0 });
    if (g_s.on[0]) glEnable(BLEND);
    if (!g_s.on[1]) glDisable(DEPTH_TEST);
    end();
    g_covered = true;
}
static void cover_again(void) { if (g_covered && !g_s.buffer && !gq_tape_runs()) overlay_cover(g_cover[0], g_cover[1], g_cover[2], g_cover[3]); }

// ---- the glow: a bright line around something with a soft light on both sides ----------------------------------------------
#define GLOW_SIZE 64                             // the picture of it
#define GLOW_OUT 16                              // the line is this far inside the picture
#define GLOW_CUT 26                              // the corners are not stretched
static unsigned glow_picture(void) {
    static uint32_t px[GLOW_SIZE * GLOW_SIZE];
    const float half = GLOW_SIZE / 2.0f, side = half - GLOW_OUT, round = 7;
    for (int y = 0; y < GLOW_SIZE; y++) for (int x = 0; x < GLOW_SIZE; x++) {
        float dx = fabsf((float)x + 0.5f - half) - (side - round), dy = fabsf((float)y + 0.5f - half) - (side - round);
        float d = sqrtf(fmaxf(dx, 0) * fmaxf(dx, 0) + fmaxf(dy, 0) * fmaxf(dy, 0)) + fminf(fmaxf(dx, dy), 0) - round;          // from the line; outside is +
        float line = fmaxf(0, fminf(1, 2.4f - fabsf(d))), light = d > 0 ? fmaxf(0, 1 - d / (GLOW_OUT - 1)) : fmaxf(0, 1 + d / 9);
        float a = fmaxf(line, light * light * (d > 0 ? 0.75f : 0.45f));
        px[y * GLOW_SIZE + x] = (uint32_t)(a * 255 + 0.5f) * 0x01010101u;
    }
    return new_texture(GLOW_SIZE, GLOW_SIZE, px, true);
}
void overlay_glow(float x, float y, float w, float h, uint32_t argb, float strength) {
    static unsigned tex;
    static Point p[9 * 6];
    if (!program()) return;
    glActiveTexture(TEXTURE0);
    if (!tex) tex = glow_picture(); else glBindTexture(TEXTURE_2D, tex);
    float c[4], cut = fminf(GLOW_CUT, fminf(w, h) / 2 + GLOW_OUT);
    color_of(argb, strength, c);
    const float xs[4] = { x - GLOW_OUT, x - GLOW_OUT + cut, x + w + GLOW_OUT - cut, x + w + GLOW_OUT }, ys[4] = { y - GLOW_OUT, y - GLOW_OUT + cut, y + h + GLOW_OUT - cut, y + h + GLOW_OUT };
    const float t[4] = { 0, cut / GLOW_SIZE, 1 - cut / GLOW_SIZE, 1 };
    Point *q = p;
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) if (i != 1 || j != 1) q = quad(q, xs[i], ys[j], xs[i + 1], ys[j + 1], t[i], t[j], t[i + 1], t[j + 1], c);
    begin(p, (int)(q - p));
    glDrawArrays(4, 0, (int)(q - p));
    end();
}

// ---- the marker: a dark frame, a coloured frame inside it, and a light tint --------------------------------------------------
void overlay_marker(const float corner[4][2], int look) {
    static unsigned white;
    static const uint32_t one = 0xffffffffu, frame[3] = { 0xffffffffu, 0xffffd830u, 0xffff4040u }, tint[3] = { 0x20ffffffu, 0x30ffd828u, 0x30ff4040u };
    static Point p[2 * 4 * 6 + 6];
    if (!program()) return;
    glActiveTexture(TEXTURE0);
    if (!white) white = new_texture(1, 1, &one, false); else glBindTexture(TEXTURE_2D, white);
    float mx = 0, my = 0;
    for (int i = 0; i < 4; i++) { mx += corner[i][0] / 4; my += corner[i][1] / 4; }
    int n = 0;
    float c[4];
#define POINT(i, k) p[n++] = (Point){ mx + (corner[(i) & 3][0] - mx) * (k), my + (corner[(i) & 3][1] - my) * (k), 0.5f, 0.5f, c[0], c[1], c[2], c[3] }
    static const struct { float out, in; } ring[2] = { { 1.06f, 0.80f }, { 1.0f, 0.86f } };
    for (int r = 0; r < 2; r++) {
        color_of(r ? frame[look] : 0xc0000000u, 1, c);
        for (int i = 0; i < 4; i++) { POINT(i, ring[r].out); POINT(i + 1, ring[r].out); POINT(i, ring[r].in); POINT(i + 1, ring[r].out); POINT(i + 1, ring[r].in); POINT(i, ring[r].in); }
    }
    color_of(tint[look], 1, c);
    POINT(0, 0.8f); POINT(1, 0.8f); POINT(2, 0.8f); POINT(0, 0.8f); POINT(2, 0.8f); POINT(3, 0.8f);
    begin(p, n);
    glDrawArrays(4, 0, n);
    end();
}
