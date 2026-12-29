// The bench with real pictures: Mesa's software OpenGL ES 2 instead of fake_gl.c (tests/run_bench.sh with BH_GL=1).
// One context on the game's main thread, drawing into an off-screen buffer of the Vita's size. BH_SHOT="100,400" saves
// those pictures as /tmp/bh-gl/shot-N.ppm. GLES1 names exist only because the shared symbol table lists them.
#include "../../gfx/lean.h"
#include "../../gfx/pairs.h"
#include "../../gfx/measure.h"
#include "../../gfx/queue.h"
#include "../../gfx/turn.h"
#include "../../core/log.h"
#include "../../android/bionic.h"
#include "../platform.h"
#include "fake.h"
#include "../../ui/ui.h"
#include "../../game/camera.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

unsigned long g_drawn;                           // pictures that are ready; counted on the thread that draws (the game is a little further)
FakeGlStats g_fake_gl;
static int g_w = 960, g_h = 544;                 // the size it draws, see BH_SIZE below
#define NOTHING(n) void n(void) { LOGW("real-gl", #n " is not OpenGL ES 2"); }
NOTHING(glAlphaFunc) NOTHING(glClientActiveTexture) NOTHING(glColor4f) NOTHING(glColor4ub) NOTHING(glColorPointer) NOTHING(glDisableClientState)
NOTHING(glEnableClientState) NOTHING(glFogf) NOTHING(glFogfv) NOTHING(glFrustumf) NOTHING(glLightfv) NOTHING(glLoadIdentity) NOTHING(glLoadMatrixf)
NOTHING(glMaterialf) NOTHING(glMaterialfv) NOTHING(glMatrixMode) NOTHING(glMultMatrixf) NOTHING(glNormalPointer) NOTHING(glOrthof) NOTHING(glPointSize)
NOTHING(glPopMatrix) NOTHING(glPushMatrix) NOTHING(glRotatef) NOTHING(glScalef) NOTHING(glShadeModel) NOTHING(glTexCoordPointer) NOTHING(glTexEnvf)
NOTHING(glTexEnvfv) NOTHING(glTexEnvi) NOTHING(glTranslatef) NOTHING(glVertexPointer)

bool gq_wanted(void);
static void self_test(void);
static EGLDisplay g_display; static EGLSurface g_surface; static EGLContext g_context;
static void here(void) { if (!eglMakeCurrent(g_display, g_surface, g_surface, g_context)) { LOGE("real-gl", "no context on the drawing thread (%#x)", eglGetError()); exit(1); } }
void real_gl_start(void) {                       // on the game's main thread
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig c;
    EGLint n = 0;
    static const EGLint want[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_STENCIL_SIZE, 8, EGL_NONE };
    static const EGLint size[] = { EGL_WIDTH, 960, EGL_HEIGHT, 544, EGL_NONE }, es2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    if (!eglInitialize(d, NULL, NULL) || !eglChooseConfig(d, want, &c, 1, &n) || n < 1) { LOGE("real-gl", "no display (%#x)", eglGetError()); exit(1); }
    eglBindAPI(EGL_OPENGL_ES_API);
    g_display = d;
    EGLSurface s = eglCreatePbufferSurface(d, c, size);
    EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, es2);
    if (!eglMakeCurrent(d, s, s, x)) { LOGE("real-gl", "no context (%#x)", eglGetError()); exit(1); }
    int size_no = getenv("BH_SIZE") ? atoi(getenv("BH_SIZE")) : 0;
    if (size_no) { g_w = size_no == 1 ? 720 : 640; g_h = size_no == 1 ? 408 : 368; }
    camera_picture(g_w, g_h);
    LOGI("real-gl", "%s, picture %dx%d", (const char *)glGetString(GL_RENDERER), g_w, g_h);
    self_test();
    g_surface = s; g_context = x;
    if (gq_wanted()) { eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); gq_start(here); }
}

// Drawing in software is slow: the screen is only drawn for the pictures that will be saved (off-screen drawing always).
static bool g_draw = true;
static unsigned g_fbo, g_screen_fbo;
// BH_SIZE=1 or 2: the smaller pictures of gfx_picture() (720x408, 640x368), drawn in the lower left corner as in our vitaGL
static void small(int *x, int *y, int *w, int *h) {
    if (g_fbo != g_screen_fbo || g_w == 960) return;
    int x2 = (*x + *w) * g_w / 960, y2 = (*y + *h) * g_h / 544;
    *x = *x * g_w / 960; *y = *y * g_h / 544; *w = x2 - *x; *h = y2 - *y;
}
static bool g_square;                            // the picture of a world behind its portal is being made (320x320): always drawn
void __real_glViewport(int, int, int, int);
void __wrap_glViewport(int x, int y, int w, int h) { g_square = w == h; small(&x, &y, &w, &h); __real_glViewport(x, y, w, h); }
void __real_glScissor(int, int, int, int);
void __wrap_glScissor(int x, int y, int w, int h) { small(&x, &y, &w, &h); __real_glScissor(x, y, w, h); }
static bool asked(unsigned long n) {
    extern unsigned long g_shot_now __attribute__((weak));
    if (&g_shot_now && n == g_shot_now) return true;
    const char *p = getenv("BH_SHOT");
    while (p && *p) { if (strtoul(p, (char **)&p, 10) == n) return true; if (*p) p++; }
    return false;
}
static bool wanted(unsigned long n) {
    static unsigned long from, to;               // BH_SEE="FROM-TO": all of these are drawn, but not saved
    if (!to) { to = 1; if (getenv("BH_SEE")) sscanf(getenv("BH_SEE"), "%lu-%lu", &from, &to); }
    return (n >= from && n < to) || asked(n);
}
void real_gl_picture(void) {                     // one is ready
    const unsigned long n = ++g_drawn;
    GLenum e = glGetError();
    if (e) LOGW("real-gl", "picture %lu: OpenGL error %#x", n, e);
    g_screen_fbo = g_fbo;
    bool save = asked(n);
    g_draw = wanted(n + 1);
    if (!save) return;
    static unsigned char px[960 * 544 * 4];
    char name[64];
    snprintf(name, sizeof name, "/tmp/bh-gl/shot-%lu.ppm", n);
    uint64_t t0 = plat_ms();
    glFinish();
    uint64_t t1 = plat_ms();
    glReadPixels(0, 0, g_w, g_h, 0x80E1 /* BGRA: the buffer's own order */, GL_UNSIGNED_BYTE, px);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", g_w, g_h);
    for (int y = g_h - 1; y >= 0; y--) {
        unsigned char row[960 * 3];
        const unsigned char *q = px + y * g_w * 4;
        for (int i = 0; i < g_w; i++, q += 4) { row[i * 3] = q[2]; row[i * 3 + 1] = q[1]; row[i * 3 + 2] = q[0]; }
        fwrite(row, 1, (size_t)g_w * 3, f);
    }
    fclose(f);
    printf("saved picture %lu (finish %u ms, read %u ms)\n", n, (unsigned)(t1 - t0), (unsigned)(plat_ms() - t1));
}

// Counting and complaining versions of a few calls; everything else goes straight to Mesa.
// Finds the call behind an OpenGL error (first few only).
static void check(const char *what, unsigned a, int b) {
    static int told;
    GLenum e = glGetError();
    if (!e || told >= 25) return;
    told++;
    int prog = 0, ab = 0, eb = 0, tex = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &ab); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &eb); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    LOGW("real-gl", "error %#x at %s(%#x, %d): program %d, buffers %d %d, texture %d, framebuffer %u (status %#x)", e, what, a, b, prog, ab, eb, tex, g_fbo, glCheckFramebufferStatus(GL_FRAMEBUFFER));
}
static bool skip(void) { return !g_draw && !g_square && g_fbo == g_screen_fbo; }
void __real_glBindFramebuffer(unsigned, unsigned);
void __wrap_glBindFramebuffer(unsigned t, unsigned f) { if (t == GL_FRAMEBUFFER) g_fbo = f; __real_glBindFramebuffer(t, f); }
// (linked with --wrap, as src/gfx/still.c calls them, not the game)
void __real_glDrawArrays(unsigned, int, int); void __real_glDrawElements(unsigned, int, unsigned, const void *);
extern unsigned still_reading(void);
static void arrays_known(void) {                 // does the shader read an array the game didn't name (gl_overlay.c, s_name_array)?
    static unsigned char seen[512];
    GLint p = 0, n = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &p);
    if (gq_on()) {                               // the game's side knows the names by then, but may be further already. Instead: is everything the shader reads a copy or in a buffer?
        extern bool gq_inside(const void *);
        static int said;
        glGetProgramiv((GLuint)p, GL_ACTIVE_ATTRIBUTES, &n);
        for (int i = 0; i < n; i++) {
            char name[80]; GLint size, on = 0, buffer = 0; GLenum type; void *at_p = NULL;
            glGetActiveAttrib((GLuint)p, (GLuint)i, sizeof name, NULL, &size, &type, name);
            const int at = glGetAttribLocation((GLuint)p, name);
            if (at < 0) continue;
            glGetVertexAttribiv((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &on); glGetVertexAttribiv((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer); glGetVertexAttribPointerv((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_POINTER, &at_p);
            if (on && !buffer && !gq_inside(at_p) && said++ < 20) printf("QUEUE: program %d, array %s is read from the game's own memory (%p)\n", p, name, at_p);
        }
        return;
    }
    if (p <= 0 || p >= 512 || seen[p]) return;
    seen[p] = 1;
    glGetProgramiv((GLuint)p, GL_ACTIVE_ATTRIBUTES, &n);
    for (int i = 0; i < n; i++) {
        char name[80]; GLint size; GLenum type;
        glGetActiveAttrib((GLuint)p, (GLuint)i, sizeof name, NULL, &size, &type, name);
        int at = glGetAttribLocation((GLuint)p, name);
        if (at >= 0 && !(still_reading() >> at & 1)) LOGE("real-gl", "program %d reads array %d (%s), which is left out", p, at, name);
    }
    LOGI("real-gl", "program %d: %d arrays, told %#x", p, n, still_reading());
}
// BH_TIE=UNITS: whatever is drawn from the game's own memory (doors, flames, people; not the ground, which has buffers) lies that much further
// back (or nearer, below 0). Units are the smallest steps of the depth buffer: only what shares a plane with the ground changes.
static void tie(bool on) {
    static int units = 1 << 20;
    if (units == 1 << 20) units = getenv("BH_TIE") ? atoi(getenv("BH_TIE")) : 0;
    if (!units) return;
    static int flip = -1;                        // BH_TIE_FLIP=1: every other picture the other way, so that two in a row show who shares a plane
    extern unsigned long g_drawn;
    if (flip < 0) flip = getenv("BH_TIE_FLIP") != NULL;
    if (on) { glEnable(0x8037); glPolygonOffset(0, (float)(flip && (g_drawn & 1) ? -units : units)); } else glDisable(0x8037);
}
// BH_PIXEL="PICTURE:X,Y": which draws of that picture change that pixel, and how depth is compared then.
extern const char *still_last(void);
extern bool still_from_memory(void);
static void pixel(int n) {
    extern unsigned long g_drawn;
    static unsigned long at = ~0ul;
    static int x, y;
    static unsigned was, count;
    if (at == ~0ul) { at = 0; if (getenv("BH_PIXEL")) sscanf(getenv("BH_PIXEL"), "%lu:%d,%d", &at, &x, &y); }
    if (!at || g_drawn != at) return;
    unsigned now = 0;
    int func = 0, prog = 0, offset = glIsEnabled(0x8037), test = glIsEnabled(0x0B71);
    glReadPixels(x, 543 - y, 1, 1, 0x1908, 0x1401, &now);
    glGetIntegerv(0x0B74, &func); glGetIntegerv(0x8B8D, &prog);
    count++;
    if (now != was) {
        extern const char *still_who(void);
        float v[16];
        char src[6000]; int len = 0; unsigned sh[2] = { 0, 0 };
        glGetAttachedShaders((unsigned)prog, 2, &len, sh);
        (void)sh; (void)len; (void)src;
        printf("WHO: %s\n", still_who());
        (void)v;
        extern void still_corners(void); still_corners();
    }
    if (now != was) printf("PIXEL: draw %u (%d corners) makes it %08x; program %d, depth %s func %#x, offset %d; %s\n", count, n, now, prog, test ? "on" : "off", func, offset, still_last());
    was = now;
}
// BH_COST=PICTURE: every draw of that picture: how long Mesa takes for it (a measure for pixels times work for each), its shader, how it is blended
// and what it does with the depth. tools/cost.py adds them up.
static uint64_t g_cost_t;
static bool costing(void) {
    extern unsigned long g_drawn;
    static unsigned long at = ~0ul;
    if (at == ~0ul) at = getenv("BH_COST") ? strtoul(getenv("BH_COST"), NULL, 10) : 0;
    return at && g_drawn == at - 1;
}
static void cost_begin(void) { if (costing()) { glFinish(); g_cost_t = plat_us(); } }
static void cost_end(int n) {
    if (!costing()) return;
    glFinish();
    const unsigned us = (unsigned)(plat_us() - g_cost_t);
    int prog = 0, src = 0, dst = 0, func = 0; unsigned char mask = 0, cm[4]; int len = 0; unsigned sh[2] = { 0, 0 };
    static char text[8000];
    glGetIntegerv(0x8B8D, &prog); glGetIntegerv(0x80C9, &src); glGetIntegerv(0x80C8, &dst); glGetIntegerv(0x0B74, &func); glGetBooleanv(0x0B72, &mask); glGetBooleanv(0x0C23, cm);
    glGetAttachedShaders((unsigned)prog, 2, &len, sh);
    unsigned h = 0;
    for (int i = 0; i < len; i++) { int kind = 0; glGetShaderiv(sh[i], 0x8B4F, &kind); if (kind != 0x8B30) continue; text[0] = 0; glGetShaderSource(sh[i], sizeof text, NULL, text); for (const char *p = text; *p; p++) h = h * 31 + (unsigned char)*p; }
    printf("COST %u us, %d corners, program %d %08x, blend %d %#x %#x, depth %d %#x write %d, fbo %u, %s\n", us, n, prog, h, glIsEnabled(0x0BE2), src, dst, glIsEnabled(0x0B71), func, mask, g_fbo, still_from_memory() ? "memory" : "buffer");
}
// BH_BEHIND=1 (src/game/behind.c): the same picture made twice
void bench_same_picture(int which);
extern const char *bench_same_name;
const char *bench_same_name;                     // BH_KEPT=2 (src/game/kept.c): a button, once from its tape and once new
void bench_same_picture(int which) {
    extern unsigned long g_drawn;
    extern void __real_glClear(unsigned);
    static uint8_t *one, *two;
    static unsigned long pictures, bad;
    if (skip()) return;
    if (!one) { one = malloc((size_t)(g_w * g_h * 4)); two = malloc((size_t)(g_w * g_h * 4)); }
    if (!which) { glDepthMask(1); glClearColor(1, 0, 1, 1); __real_glClear(0x4100); return; }
    glReadPixels(0, 0, g_w, g_h, 0x1908, 0x1401, which == 1 ? one : two);
    if (which == 1) return;
    if (getenv("BH_BEHIND") && !asked(g_drawn + 1)) g_draw = false;        // the rest of this picture is not looked at
    unsigned long d = 0; int most = 0, x = 0, y = 0;
    for (int i = 0; i < g_w * g_h * 4; i++) if (i % 4 != 3 && one[i] != two[i]) { d++; if (abs(one[i] - two[i]) > most) { most = abs(one[i] - two[i]); x = i / 4 % g_w; y = g_h - 1 - i / 4 / g_w; } }
    pictures++; bad += d > 0;
    if (d) for (int k = 0; k < 2; k++) { FILE *f = fopen(k ? "/tmp/bh-two.ppm" : "/tmp/bh-one.ppm", "wb"); fprintf(f, "P6 %d %d 255\n", g_w, g_h); for (int r = g_h - 1; r >= 0; r--) for (int c = 0; c < g_w; c++) fwrite((k ? two : one) + (r * g_w + c) * 4, 1, 3, f); fclose(f); }
    unsigned long sky = 0; for (int i = 0; i < g_w * g_h; i++) sky += two[i * 4] != 255 || two[i * 4 + 1] || two[i * 4 + 2] != 255;
    static unsigned long holes; holes += (unsigned long)(g_w * g_h) - sky;
    if (bench_same_name) {
        static unsigned long n[2], b[2], at_most[2];
        const int k = !strcmp(bench_same_name, "a slot");
        n[k]++; b[k] += d > 0; if (d > at_most[k]) at_most[k] = d;
        if (k && d) printf("BH_KEPT: picture %lu: a slot differs: %lu values, at most by %d (at %d,%d)\n", g_drawn, d, most, x, y);
        if ((n[0] + n[1]) % 200 == 0) printf("BH_KEPT: %lu of %lu slots differed; %lu of %lu portraits, at most %lu values\n", b[1], n[1], b[0], n[0], at_most[0]);
        return;
    }
    if (sky < (unsigned long)(g_w * g_h)) { int v[4]; glGetIntegerv(0x0BA2, v); printf("BH_BEHIND: picture %lu has %lu pixels nobody painted; framebuffer %u (the screen is %u), view %d,%d %dx%d\n", g_drawn, (unsigned long)(g_w * g_h) - sky, g_fbo, g_screen_fbo, v[0], v[1], v[2], v[3]); }
    if (d || pictures % 25 == 0 || !getenv("BH_SEE")) printf("BH_BEHIND: picture %lu: %lu values different, at most by %d (at %d,%d); so far %lu of %lu pictures; %lu pixels not painted (so far %lu)\n", g_drawn, d, most, x, y, bad, pictures, (unsigned long)(g_w * g_h) - sky, holes);
}
static void twins(unsigned m, int n, unsigned t, const void *at, bool elements);
void __wrap_glDrawElements(unsigned m, int n, unsigned t, const void *i) {
    const bool buffer = !still_from_memory();
    g_fake_gl.draws++; check("before draw", m, n); arrays_known();
    if (!buffer) tie(true);
    cost_begin();
    if (!skip()) { twins(m, n, t, i, true); __real_glDrawElements(m, n, t, i); }
    cost_end(n);
    pixel(n);
    if (!buffer) tie(false);
    check("glDrawElements", m, n);
}
// BH_GLOW=EVERY: in so many pictures the glows of lamps are drawn twice onto the same picture: as glow.c has cut them, and whole. Then every pixel is compared.
typedef struct { const float *at; float *was; int n; } Whole;
static Whole g_whole[64];
void bench_glow_whole(const float *corners, int squares) {
    static unsigned next;
    if (!corners || !getenv("BH_GLOW")) return;
    Whole *w = NULL;
    for (int i = 0; i < 64; i++) if (g_whole[i].at == corners) w = &g_whole[i];
    if (!w) w = &g_whole[next++ % 64];
    free(w->was);
    w->at = corners; w->n = squares * 6; w->was = malloc((size_t)squares * 6 * 64);
    memcpy(w->was, corners, (size_t)squares * 6 * 64);
}
static void glow_twice(int n) {
    extern unsigned long g_drawn;
    extern bool still_given(unsigned, void *);
    static unsigned long every, pictures, bad, pixels; static unsigned fbo, rb; static uint8_t *one, *two;
    if (!every) every = getenv("BH_GLOW") ? strtoul(getenv("BH_GLOW"), NULL, 10) : ~0ul;
    if (every == ~0ul || !wanted(g_drawn + 1)) return;
    struct { int n, stride, step; unsigned type, norm, buffer; const char *p; } v;
    if (!still_given(0, &v) || v.step != 64) return;
    const Whole *w = NULL;
    for (int i = 0; i < 64; i++) if (g_whole[i].at == (const float *)(const void *)v.p && g_whole[i].n == n) w = &g_whole[i];
    if (!w) return;
    if (!fbo) { glGenFramebuffers(1, &fbo); glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, 0x8058, g_w, g_h); one = malloc((size_t)(g_w * g_h * 4)); two = malloc((size_t)(g_w * g_h * 4)); }
    int here = 0, array = 0;
    glGetIntegerv(0x8CA6, &here); glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array);
    void (*blit)(int, int, int, int, int, int, int, int, unsigned, unsigned) = (void *)eglGetProcAddress("glBlitFramebuffer");
    #define FROM_TO(a, b) glBindFramebuffer(0x8CA8, (unsigned)(a)); glBindFramebuffer(0x8CA9, (unsigned)(b));
    FROM_TO(here, fbo) glFramebufferRenderbuffer(0x8CA9, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb); blit(0, 0, g_w, g_h, 0, 0, g_w, g_h, 0x4000, 0x2600);
    glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)here);
    __real_glDrawArrays(4, 0, n); glReadPixels(0, 0, g_w, g_h, 0x1908, 0x1401, one);
    FROM_TO(fbo, here) blit(0, 0, g_w, g_h, 0, 0, g_w, g_h, 0x4000, 0x2600); glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)here);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    int size[3], stride[3], buf[3]; unsigned type[3]; void *at[3]; (void)size; (void)stride; (void)buf; (void)type; (void)at;
    static const int off[3] = { 0, 4, 12 };
    for (unsigned i = 0; i < 3; i++) glVertexAttribPointer(i, 4, GL_FLOAT, 0, 64, w->was + off[i]);
    __real_glDrawArrays(4, 0, n); glReadPixels(0, 0, g_w, g_h, 0x1908, 0x1401, two);
    FROM_TO(fbo, here) blit(0, 0, g_w, g_h, 0, 0, g_w, g_h, 0x4000, 0x2600); glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)here);
    extern void still_forget(void);
    unsigned long d = 0; int most = 0;
    for (int i = 0; i < g_w * g_h * 4; i++) if (one[i] != two[i]) { d++; if (abs(one[i] - two[i]) > most) most = abs(one[i] - two[i]); }
    for (unsigned i = 0; i < 3; i++) glVertexAttribPointer(i, 4, GL_FLOAT, 0, 64, w->at + off[i]);          // as it would be from memory; the array is still there
    glBindBuffer(GL_ARRAY_BUFFER, (unsigned)array);
    still_forget();
    pictures++; bad += d > 0; pixels += d;
    printf("BH_GLOW: picture %lu, %d glows: %lu bytes different, at most by %d; so far %lu of %lu pictures\n", g_drawn, n / 6, d, most, bad, pictures);
}
void __wrap_glDrawArrays(unsigned m, int f, int n) {
    const bool buffer = !still_from_memory();
    g_fake_gl.draws++; check("before draw", m, n); arrays_known();
    if (!buffer) tie(true);
    cost_begin();
    if (!skip()) { if (!f) twins(m, n, 0, NULL, false); glow_twice(n); __real_glDrawArrays(m, f, n); }
    cost_end(n);
    pixel(-n);
    if (!buffer) tie(false);
    check("glDrawArrays", m, n);
}
void __real_glClear(unsigned);
void __wrap_glClear(unsigned m) { g_fake_gl.clears++; check("before clear", m, 0); if (!skip() || getenv("BH_MEASURE")) __real_glClear(m); check("glClear", m, 0); }
// BH_PICK=1: the smaller copies of the largest textures as vitaGL made them until 0.5.0: every second pixel, instead of the average of four
static const uint32_t *g_px;
static int g_pw, g_ph;
static void tex_image(unsigned t, int l, int f, int w, int h, int b, unsigned fm, unsigned ty, const void *p) { g_px = p; g_pw = w; g_ph = h; glTexImage2D(t, l, f, w, h, b, fm, ty, p); if (!l && ((w & (w - 1)) || (h & (h - 1)))) { glTexParameteri(t, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); } }
static void generate_mipmap(unsigned t) {
    glGenerateMipmap(t);
    if (!getenv("BH_PICK") || !g_px || (g_pw <= 1024 && g_ph <= 1024)) return;
    int w = g_pw / 2, h = g_ph / 2;
    uint32_t *a = malloc((size_t)w * (size_t)h * 4);
    for (int y = 0; a && y < h; y++) for (int x = 0; x < w; x++) a[y * w + x] = g_px[y * 2 * g_pw + x * 2];
    for (int l = 1; a && w >= 1 && h >= 1; l++, w /= 2, h /= 2) {
        glTexImage2D(t, l, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, a);
        uint8_t *q = (uint8_t *)a;
        for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) for (int c = 0; c < 4; c++)
            q[(y * (w / 2) + x) * 4 + c] = (uint8_t)((q[(y * 2 * w + x * 2) * 4 + c] + q[(y * 2 * w + x * 2 + 1) * 4 + c] + q[((y * 2 + 1) * w + x * 2) * 4 + c] + q[((y * 2 + 1) * w + x * 2 + 1) * 4 + c]) / 4);
    }
    free(a);
}
static void gen_textures(int n, unsigned *t) { g_fake_gl.textures += (unsigned)n; glGenTextures(n, t); }
static void compile(unsigned s) {
    int ok = 0;
    char text[600] = "";
    g_fake_gl.shaders++;
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, sizeof text, NULL, text); LOGE("real-gl", "shader: %s", text); }
}
#define PRELUDE "precision highp float;\n#define half float\n#define half3 vec3\n#define half4 vec4\n#define float2 vec2\n#define float4 vec4\n#define float3 vec3\n#define lerp mix\n"
// BH_MEASURE=1: the self-test for the Vita's chip (src/gfx/measure.c), with this computer's times. 2: the turned pictures come out wrong, does it see that?
static unsigned link_texts(const char *vertex, const char *fragment) {
    const char *part[2][3] = { { PRELUDE, "", vertex }, { PRELUDE, lean_sums, fragment } };
    const unsigned sh[2] = { glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER) }, p = glCreateProgram();
    int ok = 0;
    for (int i = 0; i < 2; i++) { glShaderSource(sh[i], 3, part[i], NULL); glCompileShader(sh[i]); glAttachShader(p, sh[i]); }
    glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char e[600] = ""; glGetProgramInfoLog(p, sizeof e, NULL, e); LOGE("real-gl", "test program: %s", e); }
    return ok ? p : 0;
}
static bool turned(const uint32_t *px, int w, int h) {
    uint32_t *mix = NULL;
    if (atoi(getenv("BH_MEASURE")) == 2) { mix = malloc((size_t)w * (size_t)h * 4); turn_rgba(mix, px, w, h); }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, mix ? mix : px); glGenerateMipmap(GL_TEXTURE_2D);
    free(mix);
    return true;
}
static bool as_always(const uint32_t *px, int w, int h) { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px); glGenerateMipmap(GL_TEXTURE_2D); return true; }
static void self_test(void) { if (getenv("BH_MEASURE")) lean_allow_simple(lean_find("Block")); if (getenv("BH_MEASURE")) printf("BH_MEASURE: sky %d\n", gfx_measure_sky(&(Measure){ link_texts, as_always, NULL })); if (getenv("BH_MEASURE")) printf("BH_MEASURE: %s\n", gfx_measure("/tmp/bh-gl", &(Measure){ link_texts, as_always, turned }) ? "turned" : "as they are"); }
// The quicker effects (src/gfx/lean.c), explained to this computer. BH_PLAIN=1: the game's own.
void glShaderSource(unsigned, int, const char *const *, const int *);
static char *g_plain_text[512];                  // BH_TWIN=1: what the game wanted, for those that are ours
static unsigned g_twin[512];
static void make_twin(unsigned p) {
    unsigned part[4]; int n = 0, ok = 0, many = 0, any = 0;
    glGetAttachedShaders(p, 4, &n, part);
    for (int i = 0; i < n; i++) any += part[i] < 512 && g_plain_text[part[i]];
    if (!any || p >= 512) return;
    unsigned q = glCreateProgram();
    for (int i = 0; i < n; i++) {
        int kind; glGetShaderiv(part[i], GL_SHADER_TYPE, &kind);
        unsigned sh = glCreateShader((unsigned)kind);
        const char *t = g_plain_text[part[i]]; static char own[20000];
        if (!t) { glGetShaderSource(part[i], sizeof own, NULL, own); t = own; }
        glShaderSource(sh, 1, &t, NULL); glCompileShader(sh); glAttachShader(q, sh);
    }
    glGetProgramiv(p, GL_ACTIVE_ATTRIBUTES, &many);
    for (int i = 0; i < many; i++) { char name[80]; int size; unsigned type; glGetActiveAttrib(p, (unsigned)i, 80, NULL, &size, &type, name); glBindAttribLocation(q, (unsigned)glGetAttribLocation(p, name), name); }
    glLinkProgram(q); glGetProgramiv(q, GL_LINK_STATUS, &ok);
    if (ok) g_twin[p] = q; else printf("BH_TWIN: the game's own cannot be made\n");
}
// BH_TWIN=1: in the pictures that are saved, each draw with one of the quicker effects is also done with the game's own, and every pixel compared.
static void twins(unsigned m, int n, unsigned t, const void *at, bool elements) {
    extern unsigned long g_drawn;
    static int on = -1; static uint8_t *one, *two; static unsigned fbo, rb;
    if (on < 0) on = getenv("BH_TWIN") != NULL;
    if (!on || !wanted(g_drawn + 1)) return;
    int p = 0, here = 0, was_rb = 0, many = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &p);
    if (p <= 0 || p >= 512 || !g_twin[p]) return;
    const unsigned q = g_twin[p];
    #define DRAW() do { if (elements) __real_glDrawElements(m, n, t, at); else __real_glDrawArrays(m, 0, n); } while (0)
    glGetIntegerv(0x8CA6, &here); glGetIntegerv(GL_RENDERBUFFER_BINDING, &was_rb);
    if (!fbo) { glGenFramebuffers(1, &fbo); glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, 0x8058, g_w, g_h); one = malloc((size_t)(g_w * g_h * 4)); two = malloc((size_t)(g_w * g_h * 4)); glBindRenderbuffer(GL_RENDERBUFFER, (unsigned)was_rb); }
    void (*blit)(int, int, int, int, int, int, int, int, unsigned, unsigned) = (void *)eglGetProcAddress("glBlitFramebuffer");
    #define COPY(a, b) do { glBindFramebuffer(0x8CA8, (unsigned)(a)); glBindFramebuffer(0x8CA9, (unsigned)(b)); if ((unsigned)(b) == fbo) glFramebufferRenderbuffer(0x8CA9, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb); \
        blit(0, 0, g_w, g_h, 0, 0, g_w, g_h, 0x4000, 0x2600); glBindFramebuffer(GL_FRAMEBUFFER, (unsigned)here); } while (0)
    unsigned char cut = glIsEnabled(GL_SCISSOR_TEST);
    #define FREE(x) do { if (cut) glDisable(GL_SCISSOR_TEST); x; if (cut) glEnable(GL_SCISSOR_TEST); } while (0)
    FREE(COPY(here, fbo));
    int depth = 0; glGetIntegerv(GL_DEPTH_FUNC, &depth); if (depth == GL_LESS) glDepthFunc(GL_LEQUAL);
    DRAW(); FREE(COPY(fbo, here));               // the first time only for the depth
    DRAW(); glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, one); FREE(COPY(fbo, here));
    glUseProgram(q);
    glGetProgramiv(q, GL_ACTIVE_UNIFORMS, &many);
    for (int i = 0; i < many; i++) {
        char name[80]; int size; unsigned type; float f[16]; int v[4];
        glGetActiveUniform(q, (unsigned)i, 80, NULL, &size, &type, name);
        const int to = glGetUniformLocation(q, name), from = glGetUniformLocation((unsigned)p, name);
        if (from < 0) { printf("BH_TWIN: %s is missing in ours\n", name); continue; }
        if (type == GL_SAMPLER_2D) { glGetUniformiv((unsigned)p, from, v); glUniform1i(to, v[0]); continue; }
        glGetUniformfv((unsigned)p, from, f);
        if (type == GL_FLOAT_MAT4) glUniformMatrix4fv(to, 1, 0, f); else if (type == GL_FLOAT_VEC4) glUniform4fv(to, 1, f); else if (type == GL_FLOAT_VEC3) glUniform3fv(to, 1, f); else if (type == GL_FLOAT_VEC2) glUniform2fv(to, 1, f); else glUniform1f(to, f[0]);
    }
    DRAW(); glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, two); FREE(COPY(fbo, here));
    glUseProgram((unsigned)p); glDepthFunc((unsigned)depth);
    { unsigned e = glGetError(); if (e) printf("BH_TWIN: error %x\n", e); }
    unsigned long d = 0, more = 0, large = 0; int most = 0;
    for (int i = 0; i < g_w * g_h * 4; i++) { const int e = abs(one[i] - two[i]); d += e > 0; more += e > 1; large += e > 8; if (e > most) most = e; }
    const uint8_t *none = (glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, two), two); unsigned long drew = 0;
    for (int i = 0; i < g_w * g_h * 4; i++) drew += one[i] != none[i];
    printf("BH_TWIN: painted %lu: picture %lu, effect %d, %d corners: %lu differ, %lu by more than 1, %lu by more than 8, at most %d\n", drew, g_drawn + 1, p, n, d, more, large, most);
}
static void shader_source(unsigned sh, int n, const char *const *src, const int *len) {
    static int plain = -1;
    if (plain < 0) { plain = getenv("BH_PLAIN") != NULL; for (int i = 0; i < LEAN; i++) lean_allow(i); }
    char *s = NULL, *ours = NULL;
    size_t have = 0;
    for (int i = 0; i < n; i++) { size_t l = len && len[i] >= 0 ? (size_t)len[i] : strlen(src[i]); s = realloc(s, have + l + 1); memcpy(s + have, src[i], l); s[have += l] = 0; }
    if (s) { for (int i = 0; i < 3; i++) lean_allow_simple(i); pair_shader(sh, s); }
    if (!plain && s) ours = lean_for(s);
    if (ours && getenv("BH_TWIN") && sh < 512) { g_plain_text[sh] = s; s = NULL; }
    if (ours && getenv("BH_TWIN_BAD") && strstr(ours, "bh_ground(")) { char *bad = strstr(ours, "outTexCoord.z"); if (bad) memcpy(bad, "outTexCoord.x", 13); }      // does the comparison see a mistake?
    if (ours) {
        const char *part[] = { PRELUDE,
                               strstr(ours, "gl_FragColor") ? lean_sums : "", ours };
        printf("BH_LEAN: ours in place of %08zx bytes\n", have);
        glShaderSource(sh, 3, part, NULL);
    } else glShaderSource(sh, n, src, len);
    free(s); free(ours);
}
static unsigned simple_program(unsigned like, const char *vertex, const char *fragment) {
    static const char *const arrays[] = { "position", "texCoord", "other", "paintColor", "normal" };
    const char *const text[2] = { vertex, fragment };
    unsigned q = glCreateProgram();
    int ok = 0;
    for (int i = 0; i < 2; i++) {
        unsigned sh = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        const char *part[] = { PRELUDE, i ? lean_sums : "", text[i] };
        glShaderSource(sh, 3, part, NULL); glCompileShader(sh); glAttachShader(q, sh);
    }
    for (size_t i = 0; i < sizeof arrays / sizeof *arrays; i++) { const int at = glGetAttribLocation(like, arrays[i]); if (at >= 0) glBindAttribLocation(q, (unsigned)at, arrays[i]); }
    glLinkProgram(q);
    glGetProgramiv(q, GL_LINK_STATUS, &ok);
    if (!ok) { char say[600] = ""; glGetProgramInfoLog(q, sizeof say, NULL, say); LOGE("real-gl", "simple: %s", say); }
    return ok ? q : 0;
}
static void link_program(unsigned p) {
    int ok = 0;
    char text[600] = "";
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glGetProgramInfoLog(p, sizeof text, NULL, text); LOGE("real-gl", "program: %s", text); }
    if (ok) pair_linked(p, simple_program);
    if (ok && getenv("BH_TWIN")) make_twin(p);
}
void glDrawRangeElements(unsigned m, unsigned a, unsigned b, int n, unsigned t, const void *i) { (void)a; (void)b; glDrawElements(m, n, t, i); }
const SymEntry g_gl_bench_syms[] = {
    SYM_AS("glGenTextures", gen_textures),
    SYM_AS("glTexImage2D", tex_image), SYM_AS("glGenerateMipmap", generate_mipmap), SYM_AS("glGenerateMipmapOES", generate_mipmap),
    SYM_AS("glShaderSource", shader_source), SYM_AS("glCompileShader", compile), SYM_AS("glLinkProgram", link_program), SYM_END
};
